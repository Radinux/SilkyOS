package com.silkyos.compagnon

import android.Manifest
import android.app.Notification
import android.content.ComponentName
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import java.nio.ByteBuffer
import java.nio.ByteOrder
import android.media.AudioManager
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import androidx.core.app.NotificationManagerCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

/**
 * Lancé par Android dès que l'accès aux notifications est accordé. Deux rôles :
 *  - garder la liaison permanente avec SilkyOS (voir demarrerLien) ;
 *  - lui recopier les notifications, la musique (morceau, pochette) et exécuter ses commandes.
 */
class EcouteNotifs : NotificationListenerService() {
    private val portee = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val attente = ArrayDeque<List<String>>()  // Arrivées pendant une connexion : même envoi
                                                      // (chaque notif : les lignes de son icône, puis elle)
    private var derniere = ""                         // Anti-doublon (une appli republie souvent)

    private val principal = Handler(Looper.getMainLooper())
    private var sessions: MediaSessionManager? = null
    @Volatile private var controleur: MediaController? = null
    @Volatile private var pauseDepuis = 0L            // 0 : en lecture
    @Volatile private var lien: LienBle? = null       // La connexion longue, quand elle est établie
    private var tacheLien: Job? = null
    @Volatile private var dernierEtat = ""
    @Volatile private var posEnvoyee = 0L             // Position envoyée à Silky (ms), et quand
    @Volatile private var posEnvoyeeA = 0L
    @Volatile private var clePochette = ""

    // ---------------------------------------------------------------- Notifications

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        val ctx = applicationContext
        if (!Stockage.notifs(ctx) || Stockage.adresse(ctx) == null) return
        val n = sbn.notification
        if (sbn.packageName == packageName || sbn.isOngoing ||
            n.flags and Notification.FLAG_GROUP_SUMMARY != 0) return

        val e = n.extras
        val titre = e.getCharSequence(Notification.EXTRA_TITLE)?.toString().orEmpty()
        val texte = (e.getCharSequence(Notification.EXTRA_BIG_TEXT) ?: e.getCharSequence(Notification.EXTRA_TEXT))
            ?.toString().orEmpty()
        if (titre.isBlank() && texte.isBlank()) return
        val appli = nomAppli(sbn.packageName)

        val cle = "$appli|$titre|$texte"
        if (cle == derniere) return
        derniere = cle

        val icone = runCatching { iconeRgb565(sbn.packageName) }.onFailure { Log.w(TAG, "icone", it) }.getOrNull()
        val lignes = (icone?.let { Protocole.icone(appli, it) } ?: emptyList()) + Protocole.notif(appli, titre, texte)
        synchronized(attente) {
            attente.addLast(lignes)
            while (attente.size > 5) attente.removeFirst()
        }
        portee.launch { envoyerNotifs(ctx) }
    }

    /** L'icône de l'app, 32 x 32, en RGB565 brut (ordre de l'ESP32 : petit-boutiste), sur fond noir.
     *  Zoomée pour remplir tout le carré : les bords transparents sont rognés, Silky la découpe en rond. */
    private fun iconeRgb565(paquet: String): ByteArray {
        val c = Protocole.ICONE_COTE
        // Dessinée en grand, puis on garde le cadre de ses pixels visibles
        val g = 128
        val grande = Bitmap.createBitmap(g, g, Bitmap.Config.ARGB_8888)
        val d = packageManager.getApplicationIcon(paquet)
        d.setBounds(0, 0, g, g)
        d.draw(Canvas(grande))
        var x0 = g; var y0 = g; var x1 = -1; var y1 = -1
        for (y in 0 until g) for (x in 0 until g) if (Color.alpha(grande.getPixel(x, y)) > 128) {
            if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y
        }
        val bmp = Bitmap.createBitmap(c, c, Bitmap.Config.ARGB_8888)
        val toile = Canvas(bmp)
        toile.drawColor(Color.BLACK)
        if (x1 >= x0) {
            // Carré centré sur le cadre, côté = le plus petit : l'icône remplit tout le rond
            val cote = minOf(x1 - x0, y1 - y0) + 1
            val cx = (x0 + x1 + 1) / 2; val cy = (y0 + y1 + 1) / 2
            val src = android.graphics.Rect(cx - cote / 2, cy - cote / 2, cx - cote / 2 + cote, cy - cote / 2 + cote)
            toile.drawBitmap(grande, src, android.graphics.Rect(0, 0, c, c),
                android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG))
        }
        val px = IntArray(c * c)
        bmp.getPixels(px, 0, c, 0, 0, c, c)
        val sortie = ByteBuffer.allocate(c * c * 2).order(ByteOrder.LITTLE_ENDIAN)
        px.forEach { p ->
            val r = (p shr 16) and 0xFF; val v = (p shr 8) and 0xFF; val b = p and 0xFF
            sortie.putShort((((r shr 3) shl 11) or ((v shr 2) shl 5) or (b shr 3)).toShort())
        }
        return sortie.array()
    }

    private fun nomAppli(paquet: String) = runCatching {
        packageManager.getApplicationLabel(packageManager.getApplicationInfo(paquet, 0)).toString()
    }.getOrDefault(paquet)

    private fun permis(ctx: Context) =
        ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

    private suspend fun envoyerNotifs(ctx: Context) = gatt.withLock {
        val actif = lien?.takeIf { it.connecte }
        // Silky hors de portée : la liaison permanente les enverra en revenant (les 5 dernières)
        if (actif == null && boucleActive) return@withLock
        val lot = synchronized(attente) { attente.flatten().also { attente.clear() } }
        if (lot.isEmpty() || !permis(ctx)) return@withLock
        if (actif != null) {                                      // La liaison est là : on s'en sert
            runCatching { lot.forEach { actif.envoyer(it) } }
            return@withLock
        }
        val l = LienBle(ctx)
        runCatching {
            l.connecter(Stockage.adresse(ctx) ?: return@runCatching)
            lot.forEach { l.envoyer(it) }
        }
        runCatching { l.desabonner() }
        l.fermer()
    }

    // ---------------------------------------------------------------- Musique

    override fun onListenerConnected() {
        branchee = true
        demarrerLien()
        val msm = getSystemService(MediaSessionManager::class.java) ?: return
        sessions = msm
        val moi = ComponentName(this, EcouteNotifs::class.java)
        runCatching {
            msm.addOnActiveSessionsChangedListener(changementSessions, moi, principal)
            choisir(msm.getActiveSessions(moi))
        }
    }

    override fun onListenerDisconnected() {
        branchee = false
        runCatching { sessions?.removeOnActiveSessionsChangedListener(changementSessions) }
        controleur?.unregisterCallback(rappelControleur)
        controleur = null
        majMusique()
    }

    private val changementSessions = MediaSessionManager.OnActiveSessionsChangedListener { liste ->
        choisir(liste.orEmpty())
    }

    /** La session qui joue, sinon la première (la plus récente). */
    private fun choisir(liste: List<MediaController>) {
        val c = liste.firstOrNull { it.playbackState?.state == PlaybackState.STATE_PLAYING } ?: liste.firstOrNull()
        Log.d(TAG, "sessions: ${liste.map { it.packageName }} -> ${c?.packageName}")
        if (c?.sessionToken != controleur?.sessionToken) {
            controleur?.unregisterCallback(rappelControleur)
            controleur = c
            c?.registerCallback(rappelControleur, principal)
        }
        majMusique()
    }

    private val rappelControleur = object : MediaController.Callback() {
        override fun onPlaybackStateChanged(state: PlaybackState?) = majMusique()
        override fun onMetadataChanged(metadata: MediaMetadata?) = majMusique()
        override fun onAudioInfoChanged(info: MediaController.PlaybackInfo) = majMusique()
        override fun onSessionDestroyed() {
            controleur = null
            sessions?.let { msm ->
                runCatching { choisir(msm.getActiveSessions(ComponentName(this@EcouteNotifs, EcouteNotifs::class.java))) }
            } ?: majMusique()
        }
    }

    private fun enLecture() = controleur?.playbackState?.state.let {
        it == PlaybackState.STATE_PLAYING || it == PlaybackState.STATE_BUFFERING
    }

    /** Position actuelle du morceau (ms) : la dernière connue, avancée du temps écoulé en lecture. */
    private fun position(): Long {
        val s = controleur?.playbackState ?: return 0
        if (s.state != PlaybackState.STATE_PLAYING || s.lastPositionUpdateTime <= 0) return s.position.coerceAtLeast(0)
        return (s.position + (SystemClock.elapsedRealtime() - s.lastPositionUpdateTime) * s.playbackSpeed).toLong().coerceAtLeast(0)
    }

    private fun etatMusique(pos: Long = 0): String {
        val c = controleur ?: return Protocole.musique(null)
        val m = c.metadata
        val info = c.playbackInfo
        val vol = if (info.maxVolume > 0) info.currentVolume * 100 / info.maxVolume else 0
        return Protocole.musique(
            lecture = enLecture(),
            app = nomAppli(c.packageName),
            titre = m?.getString(MediaMetadata.METADATA_KEY_TITLE).orEmpty(),
            artiste = (m?.getString(MediaMetadata.METADATA_KEY_ARTIST)
                ?: m?.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)).orEmpty(),
            vol = vol,
            pos = pos,
            duree = m?.getLong(MediaMetadata.METADATA_KEY_DURATION)?.coerceAtLeast(0) ?: 0,
        )
    }

    private fun majMusique() {
        pauseDepuis = if (enLecture()) 0L else (pauseDepuis.takeIf { it != 0L } ?: SystemClock.elapsedRealtime())
        demarrerLien()
        envoyerEtat()
        envoyerPochette()
    }

    private fun envoyerEtat(force: Boolean = false) {
        val l = lien ?: return
        // Comparé sans la position (elle change tout le temps) ; renvoyé aussi si elle saute
        // (avance rapide, retour) : Silky la fait avancer tout seul pendant la lecture
        val cle = etatMusique()
        val pos = position()
        val attendue = posEnvoyee + (if (enLecture()) SystemClock.elapsedRealtime() - posEnvoyeeA else 0)
        if (!force && cle == dernierEtat && kotlin.math.abs(pos - attendue) < 2_000) return
        dernierEtat = cle
        posEnvoyee = pos
        posEnvoyeeA = SystemClock.elapsedRealtime()
        val etat = etatMusique(pos)
        Log.d(TAG, "etat -> $etat")
        portee.launch { gatt.withLock { runCatching { if (l.connecte) l.envoyer(etat) }.onFailure { Log.w(TAG, "envoi etat", it) } } }
    }

    /** La pochette du morceau, si l'app en donne une : carrée, 88 px, en JPEG. */
    private fun envoyerPochette(force: Boolean = false) {
        val l = lien ?: return
        val m = controleur?.metadata
        val image = m?.let {
            it.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART)
                ?: it.getBitmap(MediaMetadata.METADATA_KEY_ART)
                ?: it.getBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON)
        }
        val cle = if (image == null) "-"
        // Pas l'identité du Bitmap : Android en donne une nouvelle copie à chaque mise à jour
        else "${m.getString(MediaMetadata.METADATA_KEY_TITLE)}|${m.getString(MediaMetadata.METADATA_KEY_ARTIST)}|" +
            "${m.getString(MediaMetadata.METADATA_KEY_ALBUM)}|${image.width}x${image.height}"
        if (!force && cle == clePochette) return
        clePochette = cle
        portee.launch {
            val jpeg = image?.let { runCatching { enJpeg(it) }.onFailure { e -> Log.w(TAG, "pochette", e) }.getOrNull() }
            val lignes = Protocole.pochette(jpeg)
            Log.d(TAG, "pochette -> ${jpeg?.size ?: 0} octets, ${lignes.size} morceaux")
            gatt.withLock { runCatching { if (l.connecte) lignes.forEach { l.envoyer(it) } } }
        }
    }

    private fun enJpeg(source: Bitmap): ByteArray {
        val b = if (source.config == Bitmap.Config.HARDWARE) source.copy(Bitmap.Config.ARGB_8888, false) else source
        val cote = minOf(b.width, b.height)
        val carre = Bitmap.createBitmap(b, (b.width - cote) / 2, (b.height - cote) / 2, cote, cote)
        val petit = Bitmap.createScaledBitmap(carre, Protocole.POCHETTE_COTE, Protocole.POCHETTE_COTE, true)
        return java.io.ByteArrayOutputStream().also { petit.compress(Bitmap.CompressFormat.JPEG, 85, it) }.toByteArray()
    }

    /** La connexion longue : se reconnecte si SilkyOS s'éloigne, s'arrête quand la musique s'arrête. */
    /** Faut-il une liaison ? Dès qu'un Silky est associé et que le Bluetooth est permis. */
    private fun liaisonVoulue() = !enPause && Stockage.adresse(applicationContext) != null && permis(applicationContext)

    /**
     * La liaison permanente, comme des écouteurs : établie dès que Silky est à portée,
     * refaite toute seule s'il s'éloigne (5 s, puis de plus en plus espacé, 1 min au plus).
     * Elle sert à tout : notifications, musique, commandes de Silky, synchro (heure, météo).
     */
    private fun demarrerLien() {
        if (tacheLien?.isActive == true) return
        tacheLien = portee.launch {
            boucleActive = true
            var pause = 5_000L
            try {
                while (isActive) {
                    if (!liaisonVoulue()) { attendreSecousse(30_000); continue }
                    val l = LienBle(applicationContext)
                    try {
                        tentative = true
                        gatt.withLock {
                            l.connecter(Stockage.adresse(applicationContext)!!)
                            l.envoyer(Protocole.heure())               // À chaque retour : l'heure exacte
                            Protocole.graineFond(applicationContext)?.let { l.envoyer(Protocole.theme(it)) }
                        }
                        lien = l
                        lienActif = l
                        tentative = false
                        pause = 5_000L
                        Log.d(TAG, "liaison etablie")
                        envoyerEtat(force = true)
                        envoyerPochette(force = true)
                        portee.launch { envoyerNotifs(applicationContext) }   // Celles reçues hors de portée
                        while (isActive && l.connecte && liaisonVoulue()) {
                            l.reposSiInactif()
                            if (gatt.isLocked) { delay(150); continue }      // Un envoi en cours lit lui-même
                            val o = gatt.withLock { l.prochain(500) } ?: continue
                            Log.d(TAG, "recu $o")
                            if (o.optString("t") == "cmd") principal.post { executer(o.optString("c")) }
                        }
                    } catch (e: Exception) {
                        Log.w(TAG, "liaison", e)
                    } finally {
                        tentative = false
                        lien = null
                        lienActif = null
                        gatt.withLock {
                            runCatching { l.desabonner() }
                            l.fermer()
                        }
                    }
                    attendreSecousse(pause)
                    pause = minOf(pause * 2, 60_000L)
                }
            } finally {
                boucleActive = false
            }
        }
    }

    /** Attend ms, ou moins si quelqu'un a besoin de la liaison (synchro demandée…). */
    private suspend fun attendreSecousse(ms: Long) {
        withTimeoutOrNull(ms) { secousse.receive() }
    }

    private fun executer(commande: String) {
        // Silky demande l'heure et la météo (bouton Actualiser, ou météo trop vieille) :
        // on synchronise tout de suite, sans attendre la tâche de fond qu'Android retarde
        if (commande == "synchro") {
            portee.launch {
                Synchro.lancer(applicationContext, premierPlan = false)
                    .onFailure { Log.w(TAG, "synchro demandee", it) }
            }
            return
        }
        val c = controleur
        Log.d(TAG, "executer $commande sur ${c?.packageName} (etat ${c?.playbackState?.state})")
        if (c == null) return
        val audio = getSystemService(AudioManager::class.java)
        // Touches média envoyées par Android, comme celles d'un casque : certaines apps
        // (MikeTune...) refusent les commandes directes d'une autre app (transportControls)
        fun touche(code: Int) {
            audio.dispatchMediaKeyEvent(android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, code))
            audio.dispatchMediaKeyEvent(android.view.KeyEvent(android.view.KeyEvent.ACTION_UP, code))
        }
        // Volume : celui de l'appareil qui joue (téléphone, ou Chromecast / Spotify Connect)
        fun volume(sens: Int) {
            if (c.playbackInfo.playbackType == MediaController.PlaybackInfo.PLAYBACK_TYPE_REMOTE) c.adjustVolume(sens, 0)
            else audio.adjustStreamVolume(AudioManager.STREAM_MUSIC, sens, 0)
        }
        when (commande) {
            "lecture"   -> touche(android.view.KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE)
            "suivant"   -> touche(android.view.KeyEvent.KEYCODE_MEDIA_NEXT)
            "precedent" -> touche(android.view.KeyEvent.KEYCODE_MEDIA_PREVIOUS)
            "vol+"      -> volume(AudioManager.ADJUST_RAISE)
            "vol-"      -> volume(AudioManager.ADJUST_LOWER)
        }
        // Le volume ne déclenche pas toujours de rappel : on renvoie l'état un peu après
        principal.postDelayed({ envoyerEtat() }, 300)
    }

    override fun onDestroy() {
        portee.cancel()
        super.onDestroy()
    }

    companion object {
        /** La liaison permanente tourne (Synchro ne doit pas se désabonner, ni se connecter à côté). */
        @Volatile var boucleActive = false
        /** Android a bien branché l'écoute (notifications, musique) : faux après certaines mises à jour. */
        @Volatile var branchee = false
        @Volatile var lienActif: LienBle? = null
        /** Liaison coupée exprès : Silky connecté ne s'annonce plus, et Android doit le voir pour l'associer. */
        @Volatile var enPause = false
        @Volatile private var tentative = false     // Connexion (ou association) en cours
        /** Une seule suite d'opérations Bluetooth à la fois, synchro comprise. */
        val gatt = Mutex()
        private val secousse = kotlinx.coroutines.channels.Channel<Unit>(kotlinx.coroutines.channels.Channel.CONFLATED)

        /** Réveille la liaison permanente (Silky vient d'être choisi…) sans attendre la fin de sa pause. */
        fun reveiller() { secousse.trySend(Unit) }

        /** La liaison permanente, une fois établie (association comprise : 2 min max) ;
         *  null si elle ne tourne pas, ou si sa tentative échoue (Silky loin ou éteint). */
        suspend fun attendreLien(): LienBle? {
            if (!boucleActive) return null
            reveiller()
            return withTimeoutOrNull(120_000) {
                var attente = 0
                while (lienActif?.connecte != true) {
                    if (!tentative && attente > 3_000) return@withTimeoutOrNull null
                    delay(200); attente += 200
                }
                lienActif
            }
        }
        private const val TAG = "SilkyMusique"

        /** Force Android à rebrancher l'écoute : désactiver puis réactiver le service (le Honor
         *  ignore requestRebind après une mise à jour de l'app). */
        fun rebrancher(ctx: Context) {
            if (!accesAccorde(ctx)) return
            val composant = ComponentName(ctx, EcouteNotifs::class.java)
            requestRebind(composant)
            val pm = ctx.packageManager
            pm.setComponentEnabledSetting(composant, PackageManager.COMPONENT_ENABLED_STATE_DISABLED, PackageManager.DONT_KILL_APP)
            pm.setComponentEnabledSetting(composant, PackageManager.COMPONENT_ENABLED_STATE_ENABLED, PackageManager.DONT_KILL_APP)
        }

        fun accesAccorde(ctx: Context) =
            NotificationManagerCompat.getEnabledListenerPackages(ctx).contains(ctx.packageName)
    }
}

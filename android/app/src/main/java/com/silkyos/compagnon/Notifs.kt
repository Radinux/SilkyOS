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

/**
 * Lancé par Android dès que l'accès aux notifications est accordé. Deux rôles :
 *  - recopier les notifications sur SilkyOS (connexion le temps de l'envoi) ;
 *  - la musique : tant qu'elle joue (ou est en pause depuis moins de 10 min), on garde
 *    la liaison avec SilkyOS, on lui envoie le morceau et on exécute ses commandes.
 */
class EcouteNotifs : NotificationListenerService() {
    private val portee = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val gatt = Mutex()                        // Une seule suite d'opérations Bluetooth à la fois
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
        val lot = synchronized(attente) { attente.flatten().also { attente.clear() } }
        if (lot.isEmpty() || !permis(ctx)) return@withLock
        lien?.takeIf { it.connecte }?.let { l ->              // La connexion longue est là : on s'en sert
            runCatching { lot.forEach { l.envoyer(it) } }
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
        val msm = getSystemService(MediaSessionManager::class.java) ?: return
        sessions = msm
        val moi = ComponentName(this, EcouteNotifs::class.java)
        runCatching {
            msm.addOnActiveSessionsChangedListener(changementSessions, moi, principal)
            choisir(msm.getActiveSessions(moi))
        }
    }

    override fun onListenerDisconnected() {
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

    /** Faut-il garder la liaison ? Une musique, en lecture ou en pause depuis moins de 10 min. */
    private fun musiqueActive(): Boolean {
        val ctx = applicationContext
        if (controleur == null || !Stockage.notifs(ctx) || Stockage.adresse(ctx) == null || !permis(ctx)) return false
        return pauseDepuis == 0L || SystemClock.elapsedRealtime() - pauseDepuis < 10 * 60_000
    }

    private fun etatMusique(): String {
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
        )
    }

    private fun majMusique() {
        pauseDepuis = if (enLecture()) 0L else (pauseDepuis.takeIf { it != 0L } ?: SystemClock.elapsedRealtime())
        if (musiqueActive() && enLecture()) demarrerLien()
        envoyerEtat()
        envoyerPochette()
    }

    private fun envoyerEtat(force: Boolean = false) {
        val l = lien ?: return
        val etat = etatMusique()
        if (!force && etat == dernierEtat) return
        dernierEtat = etat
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
    private fun demarrerLien() {
        if (tacheLien?.isActive == true) return
        tacheLien = portee.launch {
            while (isActive && musiqueActive()) {
                val l = LienBle(applicationContext)
                try {
                    gatt.withLock { l.connecter(Stockage.adresse(applicationContext)!!) }
                    lien = l
                    lienMusique = true
                    Log.d(TAG, "lien musique etabli")
                    envoyerEtat(force = true)
                    envoyerPochette(force = true)
                    while (isActive && l.connecte && musiqueActive()) {
                        val o = l.prochain(1_000) ?: continue
                        Log.d(TAG, "recu $o")
                        if (o.optString("t") == "cmd") principal.post { executer(o.optString("c")) }
                    }
                } catch (e: Exception) {
                    Log.w(TAG, "lien musique", e)
                } finally {
                    lien = null
                    lienMusique = false
                    gatt.withLock {
                        if (l.connecte) runCatching { l.envoyer(Protocole.musique(null)) }
                        runCatching { l.desabonner() }
                        l.fermer()
                    }
                }
                if (musiqueActive()) delay(20_000)              // SilkyOS loin ou éteint : on réessaie
            }
        }
    }

    private fun executer(commande: String) {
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
        /** Une connexion longue est en place (Synchro ne doit pas se désabonner). */
        @Volatile var lienMusique = false
        private const val TAG = "SilkyMusique"

        fun accesAccorde(ctx: Context) =
            NotificationManagerCompat.getEnabledListenerPackages(ctx).contains(ctx.packageName)
    }
}

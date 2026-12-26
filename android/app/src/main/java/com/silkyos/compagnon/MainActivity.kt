package com.silkyos.compagnon

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.pm.PackageManager
import android.os.Bundle
import android.os.ParcelUuid
import android.text.format.DateUtils
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.animateContentSize
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshots.SnapshotStateList
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private val PERMISSIONS = arrayOf(
    Manifest.permission.BLUETOOTH_SCAN,
    Manifest.permission.BLUETOOTH_CONNECT,
    Manifest.permission.ACCESS_COARSE_LOCATION,
)

class MainActivity : ComponentActivity() {
    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        lireFirmwareDemande(intent)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        lireFirmwareDemande(intent)
        // Une fois : demander à échapper à l'économie d'énergie (sinon Android coupe le service)
        if (Stockage.adresse(this) != null && !Batterie.libre(this) && !Stockage.batterieDemandee(this)) {
            Stockage.marquerBatterieDemandee(this)
            Batterie.demander(this)
        }
        // Après une mise à jour de l'app, Android oublie parfois de relancer l'écoute des notifications
        // (le Honor ignore même requestRebind) : si elle n'est toujours pas branchée 3 s plus tard,
        // on désactive puis réactive le service, ce qui force Android à le rebrancher
        if (EcouteNotifs.accesAccorde(this)) {
            val composant = android.content.ComponentName(this, EcouteNotifs::class.java)
            android.service.notification.NotificationListenerService.requestRebind(composant)
            android.os.Handler(mainLooper).postDelayed({
                if (!EcouteNotifs.branchee) EcouteNotifs.rebrancher(this)
            }, 3_000)
        }
        Gardien.demarrer(this)              // L'app reste active, même fermée
        Compagnon.assurer(this)             // Et Android la relance quand Silky apparaît
        // Material You calculé ici à partir du fond d'écran (certains Android, dont MagicOS,
        // ne donnent aux apps que la palette bleue par défaut), en noir OLED
        val graine = (getSystemService(WALLPAPER_SERVICE) as android.app.WallpaperManager)
            .getWallpaperColors(android.app.WallpaperManager.FLAG_SYSTEM)?.primaryColor?.toArgb()
        val couleurs = (if (graine != null)
            com.materialkolor.dynamicColorScheme(
                seedColor = Color(graine), isDark = true, isAmoled = true,
                style = com.materialkolor.PaletteStyle.Vibrant,
            )
        else dynamicDarkColorScheme(this)).let {
            it.copy(
                background = Color.Black, surface = Color.Black,
                surfaceContainerLowest = Color.Black,
                surfaceContainerLow = it.surfaceContainerLowest,
                surfaceContainer = it.surfaceContainerLow,
                surfaceContainerHigh = it.surfaceContainer,
            )
        }
        Coul.appliquer(couleurs)
        setContent {
            MaterialTheme(colorScheme = couleurs) { Ecran() }
        }
    }
}

/** adb : firmware déposé dans Android/data/com.silkyos.compagnon/files, nommé en extra "firmware". */
private fun android.app.Activity.lireFirmwareDemande(i: android.content.Intent?) {
    val nom = i?.getStringExtra("firmware") ?: return
    val f = java.io.File(getExternalFilesDir(null), java.io.File(nom).name)
    if (f.isFile) MajSilky.fichierDemande = f
}

@Composable
private fun Ecran() {
    val ctx = LocalContext.current
    val portee = rememberCoroutineScope()

    var adresse by remember { mutableStateOf(Stockage.adresse(ctx)) }
    var auto by remember { mutableStateOf(Stockage.synchroAuto(ctx)) }
    var etape by remember { mutableStateOf<String?>(null) }     // Non nul pendant une synchro
    var rafraichir by remember { mutableIntStateOf(0) }          // Relit l'état stocké
    var recherche by remember { mutableStateOf(false) }
    val trouves = remember { mutableStateListOf<Pair<String, String>>() }   // (nom, adresse)

    fun permissionsOk() = PERMISSIONS.take(2).all { ctx.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }
    var autorise by remember { mutableStateOf(permissionsOk()) }
    val demande = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        autorise = permissionsOk()
    }
    LaunchedEffect(Unit) { if (!autorise) demande.launch(PERMISSIONS) }

    fun synchroniser(commande: String? = null) {
        if (etape != null) return
        etape = "Connexion à SilkyOS…"
        portee.launch {
            val r = Synchro.lancer(ctx, premierPlan = true, commande = commande) { etape = it }
            etape = null
            rafraichir++
        }
    }

    // Associé et autorisé : une synchro dès l'ouverture, l'app est faite pour ça
    LaunchedEffect(adresse, autorise) {
        if (adresse != null && autorise) {
            if (auto) Synchro.planifier(ctx)
            synchroniser()
        } else if (adresse == null && autorise) {
            recherche = true
        }
    }

    val etat = remember(rafraichir, adresse) { Stockage.info(ctx) }
    val synchro = remember(rafraichir, adresse) { Stockage.derniereSynchro(ctx) }
    val meteo = remember(rafraichir, adresse) { Stockage.meteo(ctx) }

    Column(
        Modifier
            .fillMaxSize()
            .background(Coul.boitier)
            .safeDrawingPadding()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 20.dp, vertical = 16.dp),
    ) {
        EnTete(
            etat = if (adresse != null) etat else null,
            occupe = etape != null,
        )
        Spacer(Modifier.height(24.dp))

        when {
            !autorise -> Permissions { demande.launch(PERMISSIONS) }

            adresse == null -> Association(
                recherche = recherche,
                trouves = trouves,
                relancer = { trouves.clear(); recherche = true },
                arreter = { recherche = false },
                choisir = { adr ->
                    recherche = false
                    Stockage.associer(ctx, adr)
                    Gardien.demarrer(ctx)
                    (ctx as? android.app.Activity)?.let { Compagnon.assurer(it) }
                    adresse = adr
                    EcouteNotifs.reveiller()          // La liaison permanente s'y connecte
                },
            )

            else -> {
                BoutonSynchro(etape) { synchroniser() }
                if (etape == null && synchro != null) {
                    Spacer(Modifier.height(12.dp))
                    EtatSynchro(synchro)
                }
                MiseAJour(buildSilky = etat?.build ?: 0, occupe = etape != null)

                Spacer(Modifier.height(32.dp))
                Villes(
                    // Liste de SilkyOS ; avant la 1re synchro complète, celle de la météo envoyée
                    villes = etat?.villes?.ifEmpty { null } ?: meteo.map { it.lieu },
                    meteo = meteo,
                    quandMs = Stockage.meteoQuand(ctx),
                    occupe = etape != null,
                    commande = { synchroniser(it) },
                )

                Spacer(Modifier.height(32.dp))
                EcranSilky(occupe = etape != null)

                Spacer(Modifier.height(32.dp))
                Reglages(
                    auto = auto,
                    adresse = adresse!!,
                    changerAuto = {
                        auto = it
                        Stockage.definirSynchroAuto(ctx, it)
                        if (it) Synchro.planifier(ctx) else Synchro.annuler(ctx)
                    },
                    oublier = {
                        Synchro.annuler(ctx)
                        Gardien.arreter(ctx)
                        Compagnon.oublier(ctx)
                        Stockage.oublier(ctx)
                        auto = true
                        trouves.clear()
                        adresse = null
                    },
                )
            }
        }
    }
}

// ================================================================ Avant l'association

@Composable
private fun Permissions(autoriser: () -> Unit) {
    Titre("Autorise le Bluetooth")
    Spacer(Modifier.height(6.dp))
    Texte2("L'app parle à SilkyOS en Bluetooth : sans cette permission, elle ne peut ni le trouver ni lui envoyer l'heure et la météo.")
    Spacer(Modifier.height(20.dp))
    GrosBouton(onClick = autoriser) { Text("Autoriser le Bluetooth", fontSize = 16.sp, fontWeight = FontWeight.SemiBold) }
}

/** Cherche les SilkyOS à portée (filtrés sur l'identifiant de notre service), 15 s. */
@SuppressLint("MissingPermission")
@Composable
private fun Association(
    recherche: Boolean,
    trouves: SnapshotStateList<Pair<String, String>>,
    relancer: () -> Unit,
    arreter: () -> Unit,
    choisir: (String) -> Unit,
) {
    val ctx = LocalContext.current

    DisposableEffect(recherche) {
        val scanner = ctx.getSystemService(BluetoothManager::class.java).adapter?.bluetoothLeScanner
        val rappel = object : ScanCallback() {
            override fun onScanResult(type: Int, r: ScanResult) {
                val adr = r.device.address
                if (trouves.none { it.second == adr }) {
                    trouves += (r.scanRecord?.deviceName ?: r.device.name ?: "SilkyOS") to adr
                }
            }
        }
        if (recherche && scanner != null) {
            val filtre = ScanFilter.Builder().setServiceUuid(ParcelUuid(Protocole.SERVICE)).build()
            val reglages = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
            scanner.startScan(listOf(filtre), reglages, rappel)
        } else if (recherche) {
            arreter()                                         // Bluetooth éteint
        }
        onDispose { if (scanner != null) runCatching { scanner.stopScan(rappel) } }
    }
    LaunchedEffect(recherche) {
        if (recherche) {
            delay(15_000)
            arreter()
        }
    }

    Titre("Associer SilkyOS")
    Spacer(Modifier.height(6.dp))
    Texte2(
        when {
            recherche && trouves.isEmpty() -> "Allume SilkyOS et garde-le près du téléphone."
            trouves.isNotEmpty() -> "Touche ton SilkyOS pour l'associer."
            else -> "Aucun SilkyOS à portée. Vérifie qu'il est allumé avec un firmware 0.4 ou plus récent, puis relance la recherche."
        }
    )
    Spacer(Modifier.height(16.dp))

    if (trouves.isNotEmpty()) {
        Groupe {
            trouves.forEachIndexed { i, (nom, adr) ->
                if (i > 0) Trait()
                Row(
                    Modifier
                        .fillMaxWidth()
                        .clickable { choisir(adr) }
                        .padding(horizontal = 16.dp, vertical = 14.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Icone(Ico.BT, 22.sp, Coul.accent)
                    Spacer(Modifier.width(14.dp))
                    Column(Modifier.weight(1f)) {
                        Text(nom, color = Coul.texte, fontSize = 16.sp, fontWeight = FontWeight.Medium)
                        Text(adr, color = Coul.texte2, fontSize = 13.sp)
                    }
                    Text("Associer", color = Coul.accent, fontSize = 15.sp, fontWeight = FontWeight.SemiBold)
                }
            }
        }
        Spacer(Modifier.height(16.dp))
    }

    if (!recherche) {
        GrosBouton(onClick = relancer) { Text("Relancer la recherche", fontSize = 16.sp, fontWeight = FontWeight.SemiBold) }
    }
}

// ================================================================ Associé

@Composable
private fun BoutonSynchro(etape: String?, synchroniser: () -> Unit) {
    GrosBouton(onClick = synchroniser, actif = etape == null) {
        if (etape != null) {
            CircularProgressIndicator(Modifier.size(18.dp), color = Coul.surAccent, strokeWidth = 2.dp)
            Spacer(Modifier.width(12.dp))
            Text(etape, fontSize = 16.sp, fontWeight = FontWeight.Medium, color = Coul.surAccent)
        } else {
            Icone(Ico.SYNC, 20.sp, Coul.surAccent)
            Spacer(Modifier.width(10.dp))
            Text("Synchroniser", fontSize = 16.sp, fontWeight = FontWeight.SemiBold)
        }
    }
}

@Composable
private fun EtatSynchro(s: Stockage.Synchro) {
    Row(Modifier.padding(horizontal = 4.dp), verticalAlignment = Alignment.Top) {
        Icone(if (s.ok) Ico.OK else Ico.ERREUR, 18.sp, if (s.ok) Coul.vert else Coul.rouge,
            Modifier.padding(top = 1.dp))
        Spacer(Modifier.width(10.dp))
        Column {
            Text(
                (if (s.ok) "Synchronisé " else "Échec ") + quand(s.quand),
                color = Coul.texte, fontSize = 15.sp, fontWeight = FontWeight.Medium,
            )
            Text(s.message, color = Coul.texte2, fontSize = 14.sp, lineHeight = 19.sp)
        }
    }
}

@Composable
private fun Reglages(auto: Boolean, adresse: String, changerAuto: (Boolean) -> Unit, oublier: () -> Unit) {
    var confirmer by remember { mutableStateOf(false) }

    Groupe {
        Row(
            Modifier
                .fillMaxWidth()
                .clickable { changerAuto(!auto) }
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Text("Synchro automatique", color = Coul.texte, fontSize = 16.sp)
                Text("Toutes les 30 min, quand SilkyOS est à portée", color = Coul.texte2, fontSize = 13.sp)
            }
            Spacer(Modifier.width(12.dp))
            Switch(
                checked = auto,
                onCheckedChange = changerAuto,
                colors = SwitchDefaults.colors(
                    checkedTrackColor = Coul.accent, checkedThumbColor = Coul.surAccent,
                    uncheckedTrackColor = Coul.surfaceHaute, uncheckedThumbColor = Coul.texte2,
                    uncheckedBorderColor = Coul.texte2,
                ),
            )
        }
        Trait()
        Notifications()
        Trait()
        Batterie()
        Trait()
        Column(
            Modifier
                .fillMaxWidth()
                .clickable { confirmer = true }
                .padding(horizontal = 16.dp, vertical = 14.dp),
        ) {
            Text("Oublier ce SilkyOS", color = Coul.rouge, fontSize = 16.sp)
            Text(adresse, color = Coul.texte2, fontSize = 13.sp)
        }
    }

    if (confirmer) {
        AlertDialog(
            onDismissRequest = { confirmer = false },
            containerColor = Coul.surfaceHaute,
            title = { Text("Oublier ce SilkyOS ?", color = Coul.texte) },
            text = {
                Text(
                    "La synchro s'arrête. Pour la reprendre, il faudra associer SilkyOS à nouveau.",
                    color = Coul.texte2,
                )
            },
            confirmButton = {
                TextButton(onClick = { confirmer = false; oublier() }) { Text("Oublier", color = Coul.rouge) }
            },
            dismissButton = {
                TextButton(onClick = { confirmer = false }) { Text("Annuler", color = Coul.texte) }
            },
        )
    }
}

/** Échapper à l'économie d'énergie d'Android : sans ça, il endort le service en arrière-plan. */
object Batterie {
    fun libre(ctx: android.content.Context) =
        ctx.getSystemService(android.os.PowerManager::class.java).isIgnoringBatteryOptimizations(ctx.packageName)

    @android.annotation.SuppressLint("BatteryLife")
    fun demander(ctx: android.content.Context) {
        val i = if (libre(ctx)) android.content.Intent(android.provider.Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)
        else android.content.Intent(
            android.provider.Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
            android.net.Uri.parse("package:${ctx.packageName}"),
        )
        runCatching { ctx.startActivity(i) }
    }
}

@Composable
private fun Batterie() {
    val ctx = LocalContext.current
    var libre by remember { mutableStateOf(Batterie.libre(ctx)) }
    val cycle = androidx.compose.ui.platform.LocalLifecycleOwner.current.lifecycle
    DisposableEffect(cycle) {
        val obs = androidx.lifecycle.LifecycleEventObserver { _, ev ->
            if (ev == androidx.lifecycle.Lifecycle.Event.ON_RESUME) libre = Batterie.libre(ctx)
        }
        cycle.addObserver(obs)
        onDispose { cycle.removeObserver(obs) }
    }
    Column(
        Modifier
            .fillMaxWidth()
            .clickable { Batterie.demander(ctx) }
            .padding(horizontal = 16.dp, vertical = 14.dp),
    ) {
        Text("Fonctionner en arrière-plan", color = Coul.texte, fontSize = 16.sp)
        Text(
            if (libre) "Autorisé : notifications et musique restent actives"
            else "Touche pour retirer l'app de l'économie d'énergie",
            color = if (libre) Coul.texte2 else Coul.rouge, fontSize = 13.sp,
        )
    }
}

/** Notifications du téléphone sur SilkyOS : il faut d'abord l'accès d'Android. */
@Composable
private fun Notifications() {
    val ctx = LocalContext.current
    var acces by remember { mutableStateOf(EcouteNotifs.accesAccorde(ctx)) }
    var actif by remember { mutableStateOf(Stockage.notifs(ctx)) }
    // Retour des réglages d'Android : l'accès a peut-être changé
    val cycle = androidx.compose.ui.platform.LocalLifecycleOwner.current.lifecycle
    DisposableEffect(cycle) {
        val obs = androidx.lifecycle.LifecycleEventObserver { _, ev ->
            if (ev == androidx.lifecycle.Lifecycle.Event.ON_RESUME) acces = EcouteNotifs.accesAccorde(ctx)
        }
        cycle.addObserver(obs)
        onDispose { cycle.removeObserver(obs) }
    }
    Row(
        Modifier
            .fillMaxWidth()
            .clickable {
                if (!acces) ctx.startActivity(
                    android.content.Intent(android.provider.Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)
                ) else { actif = !actif; Stockage.definirNotifs(ctx, actif) }
            }
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text("Notifications et musique", color = Coul.texte, fontSize = 16.sp)
            Text(
                if (acces) "Notifications sur SilkyOS, et télécommande de la musique"
                else "Touche pour autoriser l'accès aux notifications",
                color = Coul.texte2, fontSize = 13.sp,
            )
        }
        Spacer(Modifier.width(12.dp))
        Switch(
            checked = acces && actif,
            onCheckedChange = null,
            colors = SwitchDefaults.colors(
                checkedTrackColor = Coul.accent, checkedThumbColor = Coul.surAccent,
                uncheckedTrackColor = Coul.surfaceHaute, uncheckedThumbColor = Coul.texte2,
                uncheckedBorderColor = Coul.texte2,
            ),
        )
    }
}

// ================================================================ Petits éléments

@Composable
internal fun Titre(texte: String, modifier: Modifier = Modifier) {
    Text(texte, modifier = modifier, color = Coul.texte, fontSize = 22.sp, fontWeight = FontWeight.Normal)
}

@Composable
internal fun Texte2(texte: String) {
    Text(texte, color = Coul.texte2, fontSize = 15.sp, lineHeight = 21.sp)
}

@Composable
internal fun Groupe(contenu: @Composable ColumnScope.() -> Unit) {
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(24.dp))
            .background(Coul.surface)
            .animateContentSize(),
        content = contenu,
    )
}

@Composable
internal fun Trait() {
    Box(Modifier.fillMaxWidth().padding(start = 16.dp).height(1.dp).background(Coul.trait))
}

@Composable
private fun GrosBouton(onClick: () -> Unit, actif: Boolean = true, contenu: @Composable () -> Unit) {
    Button(
        onClick = onClick,
        enabled = actif,
        modifier = Modifier.fillMaxWidth().heightIn(min = 56.dp),
        shape = CircleShape,                                     // Bouton Material : une pilule
        colors = ButtonDefaults.buttonColors(
            containerColor = Coul.accent, contentColor = Coul.surAccent,
            disabledContainerColor = Coul.accent.copy(alpha = 0.55f), disabledContentColor = Coul.surAccent,
        ),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) { contenu() }
    }
}

/** "à 20:39" aujourd'hui, sinon "il y a 2 jours"… */
internal fun quand(ms: Long): String =
    if (DateUtils.isToday(ms)) "à " + SimpleDateFormat("HH:mm", Locale.FRANCE).format(Date(ms))
    else DateUtils.getRelativeTimeSpanString(ms).toString().replaceFirstChar { it.lowercase() }


/** En-tête : le nom, et l'essentiel de Silky en pastilles (batterie, version). */
@Composable
private fun EnTete(etat: Stockage.Etat?, occupe: Boolean) {
    Column(Modifier.padding(start = 4.dp, top = 8.dp)) {
        Text("Silky", color = Coul.texte, fontSize = 40.sp, fontWeight = FontWeight.Normal)
        if (etat != null) {
            Spacer(Modifier.height(12.dp))
            Row(horizontalArrangement = androidx.compose.foundation.layout.Arrangement.spacedBy(8.dp)) {
                Pastille(
                    when {
                        etat.enCharge -> "En charge"
                        etat.batterie >= 0 -> "Batterie ${etat.batterie} %"
                        else -> "Batterie ?"
                    },
                    accent = etat.enCharge,
                )
                Pastille(if (occupe) "Synchro…" else "SilkyOS ${etat.version}", accent = false)
            }
        }
    }
}

@Composable
private fun Pastille(texte: String, accent: Boolean) {
    Text(
        texte,
        color = if (accent) Coul.surAccent else Coul.texte,
        fontSize = 14.sp,
        fontWeight = FontWeight.Medium,
        modifier = Modifier
            .background(if (accent) Coul.accent else Coul.surfaceHaute, CircleShape)
            .padding(horizontal = 14.dp, vertical = 8.dp),
    )
}

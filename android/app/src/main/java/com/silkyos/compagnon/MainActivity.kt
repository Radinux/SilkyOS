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
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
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
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

// Les couleurs de la page web de SilkyOS
private val FOND   = Color(0xFF000000)
private val CARTE  = Color(0xFF1C1C1E)
private val CARTE2 = Color(0xFF2C2C2E)
private val TEXTE2 = Color(0xFF8E8E93)
private val ACCENT = Color(0xFF0A84FF)
private val ROUGE  = Color(0xFFFF453A)
private val VERT   = Color(0xFF30D158)

private val PERMISSIONS = arrayOf(
    Manifest.permission.BLUETOOTH_SCAN,
    Manifest.permission.BLUETOOTH_CONNECT,
    Manifest.permission.ACCESS_COARSE_LOCATION,
)

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme(colorScheme = darkColorScheme(primary = ACCENT, onPrimary = Color.White, background = FOND, surface = CARTE)) {
                Ecran()
            }
        }
    }
}

@Composable
private fun Ecran() {
    val ctx = LocalContext.current
    val portee = rememberCoroutineScope()

    var adresse by remember { mutableStateOf(Stockage.adresse(ctx)) }
    var auto by remember { mutableStateOf(Stockage.synchroAuto(ctx)) }
    var enCours by remember { mutableStateOf(false) }
    var rafraichir by remember { mutableIntStateOf(0) }     // Relit l'état stocké après une synchro

    fun permissionsOk() = PERMISSIONS.take(2).all { ctx.checkSelfPermission(it) == PackageManager.PERMISSION_GRANTED }
    var autorise by remember { mutableStateOf(permissionsOk()) }
    val demande = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        autorise = permissionsOk()
    }
    LaunchedEffect(Unit) { if (!autorise) demande.launch(PERMISSIONS) }

    fun synchroniser() {
        if (enCours) return
        enCours = true
        portee.launch {
            Synchro.lancer(ctx, premierPlan = true)
            enCours = false
            rafraichir++
        }
    }

    // À l'ouverture : une synchro tout de suite, l'app est faite pour ça
    LaunchedEffect(adresse, autorise) {
        if (adresse != null && autorise) {
            if (auto) Synchro.planifier(ctx)
            synchroniser()
        }
    }

    Column(
        Modifier
            .fillMaxSize()
            .background(FOND)
            .safeDrawingPadding()
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text(
            buildAnnotatedString {
                append("Silky")
                withStyle(SpanStyle(color = ACCENT)) { append("OS") }
            },
            fontSize = 30.sp, fontWeight = FontWeight.Bold, color = Color.White,
        )
        Text("Compagnon", color = TEXTE2)

        when {
            !autorise -> Carte("Permissions") {
                Text("L'app a besoin du Bluetooth pour parler à SilkyOS.", color = Color.White)
                Bouton("Autoriser") { demande.launch(PERMISSIONS) }
            }

            adresse == null -> Recherche { trouve ->
                Stockage.associer(ctx, trouve)
                adresse = trouve
            }

            else -> {
                val etat = remember(rafraichir) { Stockage.info(ctx) }
                val synchro = remember(rafraichir) { Stockage.derniereSynchro(ctx) }

                Carte("Montre") {
                    if (etat != null) {
                        Ligne("Version", "SilkyOS ${etat.version}")
                        Ligne("Batterie", if (etat.batterie < 0) "?" else
                            "${etat.batterie} %" + if (etat.enCharge) " (USB)" else "")
                        Ligne("Villes", etat.villes.ifBlank { "aucune : ta position" })
                    } else {
                        Text("Pas encore de nouvelles de SilkyOS", color = TEXTE2)
                    }
                    Ligne("Adresse", adresse!!)
                }

                Carte("Dernière synchro") {
                    if (synchro == null) {
                        Text("Jamais", color = TEXTE2)
                    } else {
                        Text(
                            if (System.currentTimeMillis() - synchro.quand < 60_000) "À l'instant"
                            else DateUtils.getRelativeTimeSpanString(synchro.quand).toString(),
                            color = if (synchro.ok) VERT else ROUGE, fontWeight = FontWeight.SemiBold,
                        )
                        Text(synchro.message, color = Color.White, fontSize = 14.sp)
                    }
                    Bouton(if (enCours) "Synchro..." else "Synchroniser maintenant", actif = !enCours) {
                        synchroniser()
                    }
                }

                Carte("Synchro automatique") {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text("Heure et météo toutes les 30 min", color = Color.White, modifier = Modifier.weight(1f))
                        Switch(
                            checked = auto,
                            onCheckedChange = {
                                auto = it
                                Stockage.definirSynchroAuto(ctx, it)
                                if (it) Synchro.planifier(ctx) else Synchro.annuler(ctx)
                            },
                            colors = SwitchDefaults.colors(checkedTrackColor = ACCENT, checkedThumbColor = Color.White),
                        )
                    }
                }

                TextButton(onClick = {
                    Synchro.annuler(ctx)
                    Stockage.oublier(ctx)
                    auto = true
                    adresse = null
                }) { Text("Oublier ce SilkyOS", color = ROUGE) }
            }
        }
    }
}

/** Cherche les SilkyOS à portée (filtrés sur l'identifiant de notre service). */
@SuppressLint("MissingPermission")
@Composable
private fun Recherche(choisir: (String) -> Unit) {
    val ctx = LocalContext.current
    val trouves = remember { mutableStateListOf<Pair<String, String>>() }   // (nom, adresse)
    var enCours by remember { mutableStateOf(true) }

    // La recherche tourne tant que enCours est vrai : passer à faux l'arrête (onDispose)
    DisposableEffect(enCours) {
        val scanner = ctx.getSystemService(BluetoothManager::class.java).adapter?.bluetoothLeScanner
        val rappel = object : ScanCallback() {
            override fun onScanResult(type: Int, r: ScanResult) {
                val adr = r.device.address
                if (trouves.none { it.second == adr }) {
                    trouves += (r.scanRecord?.deviceName ?: r.device.name ?: "SilkyOS") to adr
                }
            }
        }
        if (enCours && scanner != null) {
            val filtre = ScanFilter.Builder().setServiceUuid(ParcelUuid(Protocole.SERVICE)).build()
            val reglages = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
            scanner.startScan(listOf(filtre), reglages, rappel)
        } else if (enCours) {
            enCours = false                                   // Bluetooth éteint
        }
        onDispose { if (scanner != null) runCatching { scanner.stopScan(rappel) } }
    }
    LaunchedEffect(enCours) {
        if (enCours) {
            delay(15_000)
            enCours = false
        }
    }

    Carte("Associer un SilkyOS") {
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (enCours) {
                CircularProgressIndicator(Modifier.size(18.dp), color = ACCENT, strokeWidth = 2.dp)
                Spacer(Modifier.width(10.dp))
                Text("Recherche... (SilkyOS allumé, à côté du téléphone)", color = TEXTE2, fontSize = 14.sp)
            } else {
                Text(if (trouves.isEmpty()) "Aucun SilkyOS trouvé" else "Recherche terminée", color = TEXTE2)
            }
        }
        trouves.forEach { (nom, adr) ->
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(CARTE2)
                    .clickable { choisir(adr) }
                    .padding(12.dp)
            ) {
                Text(nom, color = Color.White, fontWeight = FontWeight.SemiBold)
                Text(adr, color = TEXTE2, fontSize = 13.sp)
            }
        }
        if (!enCours) Bouton("Chercher à nouveau") { trouves.clear(); enCours = true }
    }
}

// ---------------------------------------------------------------- Petits éléments

@Composable
private fun Carte(titre: String, contenu: @Composable () -> Unit) {
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .background(CARTE)
            .padding(14.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(titre.uppercase(), color = TEXTE2, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
        contenu()
    }
}

@Composable
private fun Ligne(nom: String, valeur: String) {
    Row {
        Text(nom, color = TEXTE2, modifier = Modifier.width(90.dp))
        Text(valeur, color = Color.White)
    }
}

@Composable
private fun Bouton(texte: String, actif: Boolean = true, clic: () -> Unit) {
    Button(
        onClick = clic,
        enabled = actif,
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(10.dp),
        colors = ButtonDefaults.buttonColors(containerColor = ACCENT, contentColor = Color.White),
    ) { Text(texte) }
}

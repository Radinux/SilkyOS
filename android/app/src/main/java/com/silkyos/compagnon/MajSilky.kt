package com.silkyos.compagnon

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest

/**
 * Mise à jour de Silky par Bluetooth : le téléphone télécharge le firmware publié (ou prend
 * un fichier local) et l'envoie. Silky vérifie le MD5 avant d'installer ; en cas d'échec,
 * l'ancien firmware reste en place.
 */
object MajSilky {
    private const val URL_VERSION = "https://raw.githubusercontent.com/Radinux/SilkyOS/master/version.json"
    private const val FENETRE = 32 * 1024            // Jamais plus d'avance que ça sur Silky (tampon de 64 Ko)

    data class Version(val build: Int, val nom: String, val url: String)

    /** Fichier local à installer, déposé par adb dans Android/data/…/files et passé en extra "firmware". */
    var fichierDemande by mutableStateOf<File?>(null)

    suspend fun derniere(): Version = withContext(Dispatchers.IO) {
        val o = JSONObject(lire("$URL_VERSION?x=${System.currentTimeMillis()}").decodeToString())
        Version(o.getInt("build"), o.getString("version"), o.getString("url"))
    }

    suspend fun telecharger(url: String): ByteArray = withContext(Dispatchers.IO) { lire(url) }

    private fun lire(url: String): ByteArray {
        val cnx = URL(url).openConnection() as HttpURLConnection
        cnx.connectTimeout = 15_000
        cnx.readTimeout = 30_000
        cnx.instanceFollowRedirects = true
        try {
            if (cnx.responseCode != 200) error("Téléchargement impossible (HTTP ${cnx.responseCode})")
            return cnx.inputStream.use { it.readBytes() }
        } finally {
            cnx.disconnect()
        }
    }

    suspend fun installer(ctx: Context, octets: ByteArray, progres: (Int) -> Unit) {
        require(octets.size > 100_000 && octets[0] == 0xE9.toByte()) { "Ce n'est pas un firmware SilkyOS" }
        val adresse = Stockage.adresse(ctx) ?: error("Aucun SilkyOS associé")
        if (ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            error("Permission Bluetooth refusée")
        }
        EcouteNotifs.attendreLien()?.let { l ->
            return EcouteNotifs.gatt.withLock { envoyer(l, octets, progres) }
        }
        val lien = LienBle(ctx)
        try {
            EcouteNotifs.gatt.withLock { lien.connecter(adresse) }
            EcouteNotifs.gatt.withLock { envoyer(lien, octets, progres) }
        } finally {
            lien.fermer()
        }
    }

    private suspend fun envoyer(lien: LienBle, octets: ByteArray, progres: (Int) -> Unit) {
        val md5 = MessageDigest.getInstance("MD5").digest(octets).joinToString("") { "%02x".format(it) }
        while (lien.essayerRecevoir("ota") != null) { /* Restes d'un essai précédent */ }
        lien.envoyer(Protocole.ota(octets.size, md5))
        val r = lien.recevoir("ota", 10_000)
            ?: error("Silky ne répond pas : mets-le à jour une fois en WiFi pour la mise à jour Bluetooth")
        if (r.has("err")) error(r.getString("err"))

        var envoye = 0
        var acquitte = 0
        fun lire(o: JSONObject) {
            if (o.has("err")) error("Silky : " + o.getString("err"))
            if (o.has("recu")) {
                acquitte = o.getInt("recu")
                progres((acquitte.toLong() * 100 / octets.size).toInt())
            }
        }
        progres(0)
        while (envoye < octets.size) {
            while (true) lire(lien.essayerRecevoir("ota") ?: break)
            while (envoye - acquitte >= FENETRE) lire(lien.recevoir("ota", 15_000) ?: error("Silky ne suit plus"))
            val n = minOf(lien.morceau, octets.size - envoye)
            lien.envoyerOta(octets, envoye, n)
            envoye += n
        }
        while (true) {
            val o = lien.recevoir("ota", 30_000) ?: error("Pas de confirmation de Silky")
            lire(o)
            if (o.has("fin")) break
        }
        progres(100)
    }
}

/** Carte « Mise à jour » : visible quand une version plus récente est publiée, ou pendant un envoi. */
@Composable
internal fun MiseAJour(buildSilky: Int, occupe: Boolean) {
    val ctx = LocalContext.current
    val portee = rememberCoroutineScope()
    var dispo by remember { mutableStateOf<MajSilky.Version?>(null) }
    var etape by remember { mutableStateOf<String?>(null) }
    var pourcent by remember { mutableStateOf(-1) }
    var resultat by remember { mutableStateOf<String?>(null) }
    var ok by remember { mutableStateOf(false) }

    LaunchedEffect(buildSilky) { dispo = runCatching { MajSilky.derniere() }.getOrNull() }

    fun lancer(nom: String, source: suspend () -> ByteArray) {
        if (etape != null) return
        resultat = null
        pourcent = -1
        etape = "Téléchargement de $nom…"
        portee.launch {
            val r = runCatching {
                val octets = source()
                etape = "Envoi de $nom à Silky…"
                MajSilky.installer(ctx, octets) { pourcent = it }
            }
            ok = r.isSuccess
            resultat = r.fold({ "$nom installé : Silky redémarre" }, { it.message ?: it.javaClass.simpleName })
            etape = null
        }
    }

    val local = MajSilky.fichierDemande
    LaunchedEffect(local) {
        if (local != null) {
            MajSilky.fichierDemande = null
            lancer(local.name) { withContext(Dispatchers.IO) { local.readBytes() } }
        }
    }

    val v = dispo
    val nouvelle = v != null && buildSilky in 1 until v.build
    if (!nouvelle && etape == null && resultat == null) return

    Spacer(Modifier.height(16.dp))
    Groupe {
        Column(Modifier.padding(20.dp)) {
            Text(
                when {
                    etape != null -> etape!!
                    resultat != null -> if (ok) "Mise à jour envoyée" else "Mise à jour échouée"
                    else -> "SilkyOS ${v!!.nom} disponible"
                },
                color = Coul.texte, fontSize = 17.sp, fontWeight = FontWeight.Medium,
            )
            Spacer(Modifier.height(10.dp))
            when {
                etape != null -> {
                    if (pourcent < 0) LinearProgressIndicator(Modifier.fillMaxWidth().clip(CircleShape), color = Coul.accent, trackColor = Coul.surfaceHaute)
                    else LinearProgressIndicator({ pourcent / 100f }, Modifier.fillMaxWidth().clip(CircleShape), color = Coul.accent, trackColor = Coul.surfaceHaute)
                    Spacer(Modifier.height(8.dp))
                    Texte2(if (pourcent < 0) "Garde l'app ouverte" else "$pourcent % — garde Silky près du téléphone")
                }
                else -> {
                    resultat?.let { Texte2(it); Spacer(Modifier.height(12.dp)) }
                    if (nouvelle && !ok) FilledTonalButton(
                        onClick = { lancer("SilkyOS ${v!!.nom}") { MajSilky.telecharger(v.url) } },
                        enabled = !occupe,
                        shape = CircleShape,
                        colors = ButtonDefaults.filledTonalButtonColors(containerColor = Coul.surfaceHaute, contentColor = Coul.texte),
                    ) { Text("Installer par Bluetooth", fontSize = 15.sp, fontWeight = FontWeight.Medium) }
                }
            }
        }
    }
}

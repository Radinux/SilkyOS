package com.silkyos.compagnon

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import kotlinx.coroutines.delay
import android.os.SystemClock
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.Context
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import java.io.IOException

/**
 * Connexion Bluetooth à SilkyOS, en coroutines : chaque étape attend la réponse de la précédente
 * (Android n'accepte qu'une opération GATT à la fois).
 */
@SuppressLint("MissingPermission")   // Les permissions sont vérifiées avant toute connexion
class LienBle(private val ctx: Context) {

    private sealed interface Evt {
        data class Connexion(val connecte: Boolean, val statut: Int) : Evt
        data class Services(val statut: Int) : Evt
        data class Mtu(val mtu: Int) : Evt
        data class Ecriture(val statut: Int) : Evt
        data class Abonnement(val statut: Int) : Evt
    }

    private val evenements = Channel<Evt>(Channel.UNLIMITED)
    private val lignes = Channel<String>(Channel.UNLIMITED)
    private val tampon = StringBuilder()            // Les messages arrivent en morceaux : on les recolle

    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var ota: BluetoothGattCharacteristic? = null
    private var tailleMorceau = 20
    @Volatile private var rapide = true                // Priorité de connexion haute (débit) ou économe
    @Volatile private var dernierEnvoi = 0L

    /** Liaison toujours en place (pour la connexion longue de la musique) */
    @Volatile var connecte = false
        private set

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, statut: Int, etat: Int) {
            connecte = etat == BluetoothProfile.STATE_CONNECTED
            evenements.trySend(Evt.Connexion(connecte, statut))
        }
        override fun onServicesDiscovered(g: BluetoothGatt, statut: Int) {
            evenements.trySend(Evt.Services(statut))
        }
        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, statut: Int) {
            evenements.trySend(Evt.Mtu(if (statut == BluetoothGatt.GATT_SUCCESS) mtu else 23))
        }
        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, statut: Int) {
            evenements.trySend(Evt.Ecriture(statut))
        }
        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, statut: Int) {
            evenements.trySend(Evt.Abonnement(statut))
        }
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, valeur: ByteArray) {
            synchronized(tampon) {
                tampon.append(valeur.decodeToString())
                var fin = tampon.indexOf("\n")
                while (fin >= 0) {
                    val ligne = tampon.substring(0, fin).trim()
                    tampon.delete(0, fin + 1)
                    if (ligne.isNotEmpty()) lignes.trySend(ligne)
                    fin = tampon.indexOf("\n")
                }
            }
        }
    }

    /** Attend un événement d'un type donné. Une déconnexion en route fait échouer l'attente. */
    private suspend inline fun <reified T : Evt> attendre(ms: Long, etape: String): T =
        withTimeoutOrNull(ms) {
            var trouve: T? = null
            while (trouve == null) {
                val e = evenements.receive()
                if (e is T) trouve = e
                else if (e is Evt.Connexion && !e.connecte) throw IOException("Connexion perdue ($etape)")
            }
            trouve
        } ?: throw IOException("Pas de réponse de SilkyOS ($etape)")

    suspend fun connecter(adresse: String) {
        val adaptateur = ctx.getSystemService(BluetoothManager::class.java).adapter
            ?: throw IOException("Pas de Bluetooth sur ce téléphone")
        if (!adaptateur.isEnabled) throw IOException("Bluetooth désactivé")

        // Le fameux "statut 133" d'Android : une première tentative échoue parfois sans raison
        var essai = 0
        while (true) {
            essai++
            val appareil = adaptateur.getRemoteDevice(adresse)
            gatt = appareil.connectGatt(ctx, false, callback, BluetoothDevice.TRANSPORT_LE)
            val c = runCatching { attendre<Evt.Connexion>(15_000, "connexion") }.getOrNull()
            if (c?.connecte == true) break
            fermer()
            if (essai >= 2) throw IOException("SilkyOS introuvable (éteint ou trop loin ?)")
        }
        val g = gatt!!
        val appareil = g.device

        // Silky ne garde que les téléphones associés : un inconnu est déconnecté tout de suite
        try {
            g.requestMtu(247)                               // Gros paquets : moins de découpage
            tailleMorceau = attendre<Evt.Mtu>(5_000, "MTU").mtu - 3
        } catch (e: IOException) {
            if (appareil.bondState != BluetoothDevice.BOND_NONE) throw e
            throw IOException("Silky refuse la connexion : réessaie dans quelques secondes et accepte sur Silky")
        }

        g.discoverServices()
        attendre<Evt.Services>(10_000, "services")
        var service = g.getService(Protocole.SERVICE)
            ?: throw IOException("Cet appareil n'est pas un SilkyOS")
        // Silky mis à jour (nouvelle caractéristique) : Android garde l'ancienne liste en cache
        if (service.getCharacteristic(Protocole.OTA) == null &&
            runCatching { g.javaClass.getMethod("refresh").invoke(g) as Boolean }.getOrDefault(false)) {
            delay(600)
            g.discoverServices()
            attendre<Evt.Services>(10_000, "services")
            service = g.getService(Protocole.SERVICE) ?: throw IOException("Cet appareil n'est pas un SilkyOS")
        }
        ota = service.getCharacteristic(Protocole.OTA)
        rx = service.getCharacteristic(Protocole.RX)
        val tx = service.getCharacteristic(Protocole.TX)
        if (rx == null || tx == null) throw IOException("Firmware SilkyOS trop ancien")

        // S'abonner aux notifications : sans ça, SilkyOS ne peut pas nous répondre
        g.setCharacteristicNotification(tx, true)
        val cccd = tx.getDescriptor(Protocole.CCCD) ?: throw IOException("Firmware SilkyOS trop ancien")
        g.writeDescriptor(cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
        attendre<Evt.Abonnement>(5_000, "abonnement")

        // Première fois : on accepte sur Silky, puis Android demande le code qu'il affiche. On attend.
        val limite = SystemClock.elapsedRealtime() + 90_000
        while (appareil.bondState != BluetoothDevice.BOND_BONDED) {
            if (!connecte) throw IOException("Association refusée sur Silky, ou code faux")
            if (SystemClock.elapsedRealtime() > limite) throw IOException("Code non saisi à temps")
            delay(300)
        }
    }

    /** Envoie une ligne de JSON, découpée à la taille des paquets, chaque morceau confirmé. */
    suspend fun envoyer(json: String) {
        val g = gatt ?: throw IOException("Pas connecté")
        val c = rx ?: throw IOException("Pas connecté")
        dernierEnvoi = SystemClock.elapsedRealtime()
        if (!rapide) {                                     // Un transfert : on accélère le lien
            rapide = true
            runCatching { g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH) }
        }
        val octets = (json + "\n").encodeToByteArray()
        var i = 0
        while (i < octets.size) {
            val morceau = octets.copyOfRange(i, minOf(i + tailleMorceau, octets.size))
            // Liaison pas encore chiffrée (juste après la connexion) : on laisse le temps et on réessaie
            var essai = 0
            while (true) {
                val r = g.writeCharacteristic(c, morceau, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)
                if (r != BluetoothStatusCodes.SUCCESS) throw IOException("Envoi refusé ($r)")
                val e = attendre<Evt.Ecriture>(5_000, "envoi")
                if (e.statut == BluetoothGatt.GATT_SUCCESS) break
                val chiffrement = e.statut == BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION ||
                    e.statut == BluetoothGatt.GATT_INSUFFICIENT_ENCRYPTION || e.statut == 137
                if (!chiffrement || ++essai > 4) throw IOException("Envoi échoué (${e.statut})")
                delay(800)
            }
            i += morceau.size
        }
    }

    /** Taille utile d'un paquet (MTU - 3). */
    val morceau: Int get() = tailleMorceau

    /** Un paquet de firmware, sans réponse de Silky (Android confirme quand il est parti). */
    suspend fun envoyerOta(octets: ByteArray, debut: Int, n: Int) {
        val g = gatt ?: throw IOException("Pas connecté")
        val c = ota ?: throw IOException("Silky est trop ancien pour la mise à jour Bluetooth : mets-le à jour une fois en WiFi")
        dernierEnvoi = SystemClock.elapsedRealtime()
        if (!rapide) {
            rapide = true
            runCatching { g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH) }
        }
        val paquet = octets.copyOfRange(debut, debut + n)
        var essai = 0
        while (true) {
            val r = g.writeCharacteristic(c, paquet, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE)
            if (r == BluetoothStatusCodes.SUCCESS) break
            if (r != BluetoothStatusCodes.ERROR_GATT_WRITE_REQUEST_BUSY || ++essai > 300) throw IOException("Envoi refusé ($r)")
            delay(10)
        }
        val e = attendre<Evt.Ecriture>(5_000, "firmware")
        if (e.statut != BluetoothGatt.GATT_SUCCESS) throw IOException("Envoi échoué (${e.statut})")
    }

    /** Un message de ce type déjà arrivé, sans attendre (les autres sont jetés). */
    fun essayerRecevoir(type: String): JSONObject? {
        while (true) {
            val ligne = lignes.tryReceive().getOrNull() ?: return null
            val o = runCatching { JSONObject(ligne) }.getOrNull() ?: continue
            if (o.optString("t") == type) return o
        }
    }

    /** Plus rien n'est passé depuis 3 s : lien économe (connexion espacée), pour la batterie. */
    fun reposSiInactif() {
        val g = gatt ?: return
        if (rapide && SystemClock.elapsedRealtime() - dernierEnvoi > 3_000) {
            rapide = false
            runCatching { g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_LOW_POWER) }
        }
    }

    /** Attend un message d'un type donné ("info"...) envoyé par SilkyOS. */
    suspend fun recevoir(type: String, ms: Long): JSONObject? = withTimeoutOrNull(ms) {
        var trouve: JSONObject? = null
        while (trouve == null) {
            // receive() hors du runCatching : sinon il avale l'annulation du délai et boucle sans fin
            val ligne = lignes.receive()
            val o = runCatching { JSONObject(ligne) }.getOrNull() ?: continue
            if (o.optString("t") == type) trouve = o
        }
        trouve
    }

    /** Le prochain message de SilkyOS, quel qu'il soit (null si rien pendant ms). */
    suspend fun prochain(ms: Long): JSONObject? = withTimeoutOrNull(ms) {
        var o: JSONObject? = null
        while (o == null) {
            val ligne = lignes.receive()                 // Hors du runCatching (annulation du délai)
            o = runCatching { JSONObject(ligne) }.getOrNull()
        }
        o
    }

    /**
     * Se désabonne avant de partir : si une autre app garde la liaison avec SilkyOS
     * (Android la partage entre apps), il ne nous croit plus à l'écoute.
     */
    suspend fun desabonner() {
        val g = gatt ?: return
        val tx = g.getService(Protocole.SERVICE)?.getCharacteristic(Protocole.TX) ?: return
        val cccd = tx.getDescriptor(Protocole.CCCD) ?: return
        g.setCharacteristicNotification(tx, false)
        if (g.writeDescriptor(cccd, BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS) {
            withTimeoutOrNull(2_000) { attendre<Evt.Abonnement>(2_000, "désabonnement") }
        }
    }

    fun fermer() {
        gatt?.let {
            it.disconnect()
            it.close()
        }
        gatt = null
        rx = null
        ota = null
        connecte = false
    }
}

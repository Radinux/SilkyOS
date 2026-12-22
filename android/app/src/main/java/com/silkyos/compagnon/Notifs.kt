package com.silkyos.compagnon

import android.Manifest
import android.app.Notification
import android.content.Context
import android.content.pm.PackageManager
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import androidx.core.app.NotificationManagerCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

/**
 * Recopie les notifications du téléphone sur SilkyOS. Android lance ce service tout seul
 * dès que l'accès aux notifications est accordé ; on se connecte à SilkyOS le temps
 * d'envoyer, puis on se déconnecte (comme la synchro).
 */
class EcouteNotifs : NotificationListenerService() {
    private val portee = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val envoi = Mutex()
    private val attente = ArrayDeque<String>()        // Arrivées pendant une connexion : même envoi
    private var derniere = ""                         // Anti-doublon (une appli republie souvent)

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
        val appli = runCatching {
            packageManager.getApplicationLabel(packageManager.getApplicationInfo(sbn.packageName, 0)).toString()
        }.getOrDefault(sbn.packageName)

        val cle = "$appli|$titre|$texte"
        if (cle == derniere) return
        derniere = cle

        synchronized(attente) {
            attente.addLast(Protocole.notif(appli, titre, texte))
            while (attente.size > 5) attente.removeFirst()
        }
        portee.launch { envoyer(ctx) }
    }

    private suspend fun envoyer(ctx: Context) = envoi.withLock {
        val lot = synchronized(attente) { attente.toList().also { attente.clear() } }
        if (lot.isEmpty()) return@withLock
        if (ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) return@withLock
        val lien = LienBle(ctx)
        runCatching {
            lien.connecter(Stockage.adresse(ctx) ?: return@runCatching)
            lot.forEach { lien.envoyer(it) }
        }
        runCatching { lien.desabonner() }
        lien.fermer()
    }

    override fun onDestroy() {
        portee.cancel()
        super.onDestroy()
    }

    companion object {
        fun accesAccorde(ctx: Context) =
            NotificationManagerCompat.getEnabledListenerPackages(ctx).contains(ctx.packageName)
    }
}

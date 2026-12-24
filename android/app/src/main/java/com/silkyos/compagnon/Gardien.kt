package com.silkyos.compagnon

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Handler
import android.os.IBinder
import android.os.Looper

/**
 * Garde l'app en vie, même fermée : un service de premier plan (notification discrète
 * « Liée à Silky »), qu'Android ne tue pas. La liaison elle-même vit dans EcouteNotifs ;
 * le gardien vérifie chaque minute qu'Android l'a bien branchée, et la rebranche sinon.
 */
class Gardien : Service() {
    private val principal = Handler(Looper.getMainLooper())
    private val verifier = object : Runnable {
        override fun run() {
            if (!EcouteNotifs.branchee) EcouteNotifs.rebrancher(this@Gardien)
            principal.postDelayed(this, 60_000)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (Stockage.adresse(this) == null) { stopSelf(); return START_NOT_STICKY }
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(
            NotificationChannel(CANAL, "Liaison avec Silky", NotificationManager.IMPORTANCE_MIN).apply {
                description = "Garde l'app active pour les notifications, la musique et la météo"
                setShowBadge(false)
            }
        )
        val ouvrir = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE,
        )
        val notif = Notification.Builder(this, CANAL)
            .setSmallIcon(R.drawable.ic_logo)
            .setContentTitle("Liée à Silky")
            .setContentText("Notifications, musique et météo")
            .setContentIntent(ouvrir)
            .setOngoing(true)
            .build()
        runCatching {
            startForeground(1, notif, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        }.onFailure { stopSelf(); return START_NOT_STICKY }
        principal.removeCallbacks(verifier)
        principal.postDelayed(verifier, 5_000)
        return START_STICKY
    }

    override fun onDestroy() {
        principal.removeCallbacks(verifier)
        super.onDestroy()
    }

    /** Au démarrage du téléphone (et après une mise à jour de l'app) : on repart tout seul. */
    class AuDemarrage : BroadcastReceiver() {
        override fun onReceive(ctx: Context, intent: Intent) {
            if (intent.action == Intent.ACTION_BOOT_COMPLETED || intent.action == Intent.ACTION_MY_PACKAGE_REPLACED) {
                demarrer(ctx)
            }
        }
    }

    companion object {
        private const val CANAL = "liaison"
        fun demarrer(ctx: Context) {
            if (Stockage.adresse(ctx) == null) return
            runCatching { ctx.startForegroundService(Intent(ctx, Gardien::class.java)) }
        }
        fun arreter(ctx: Context) = ctx.stopService(Intent(ctx, Gardien::class.java))
    }
}

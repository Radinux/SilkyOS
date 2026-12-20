package com.silkyos.compagnon

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import androidx.work.Constraints
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.NetworkType
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.util.concurrent.TimeUnit

object Synchro {
    private const val TRAVAIL = "synchro-silky"
    private val verrou = Mutex()              // Jamais deux synchros en même temps (bouton + arrière-plan)

    /**
     * Une synchro complète : connexion, heure, état de SilkyOS, météo de ses villes
     * (ou de la position du téléphone s'il n'en a aucune), déconnexion.
     * @param premierPlan l'app est ouverte : on peut demander une position fraîche
     */
    suspend fun lancer(ctx: Context, premierPlan: Boolean): Result<String> = verrou.withLock {
        val resultat = runCatching { synchroniser(ctx, premierPlan) }
        Stockage.enregistrerSynchro(
            ctx, resultat.isSuccess,
            resultat.getOrElse { it.message ?: it.javaClass.simpleName },
        )
        resultat
    }

    private suspend fun synchroniser(ctx: Context, premierPlan: Boolean): String {
        val adresse = Stockage.adresse(ctx) ?: error("Aucun SilkyOS associé")
        if (ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            error("Permission Bluetooth refusée")
        }

        val lien = LienBle(ctx)
        try {
            lien.connecter(adresse)
            lien.envoyer(Protocole.heure())

            lien.envoyer(Protocole.bonjour())
            val info = lien.recevoir("info", 5_000)?.let(Protocole::lireInfo)
                ?: error("SilkyOS ne répond pas (firmware à jour ?)")
            Stockage.enregistrerInfo(ctx, info)

            // Les villes de SilkyOS en priorité ; sinon, là où est le téléphone
            val lieux = info.villes.ifEmpty { listOfNotNull(Meteo.position(ctx, premierPlan)) }
            if (lieux.isEmpty()) return "Heure envoyée (pas de ville ni de position pour la météo)"

            val meteo = try {
                Meteo.telecharger(lieux)
            } catch (e: Exception) {
                return "Heure envoyée, météo indisponible : ${e.message}"
            }
            meteo.forEach { lien.envoyer(Protocole.meteo(it)) }
            return "Heure et météo envoyées (${lieux.joinToString(", ") { it.nom }})"
        } finally {
            lien.fermer()
        }
    }

    // ---------------------------------------------------------------- Arrière-plan

    /** Toutes les 30 min, quand le téléphone a Internet (sinon pas de météo à envoyer). */
    fun planifier(ctx: Context) {
        val travail = PeriodicWorkRequestBuilder<Travailleur>(30, TimeUnit.MINUTES)
            .setInitialDelay(30, TimeUnit.MINUTES)     // L'app vient de synchroniser à l'ouverture
            .setConstraints(Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build())
            .build()
        WorkManager.getInstance(ctx).enqueueUniquePeriodicWork(TRAVAIL, ExistingPeriodicWorkPolicy.KEEP, travail)
    }

    fun annuler(ctx: Context) = WorkManager.getInstance(ctx).cancelUniqueWork(TRAVAIL)

    class Travailleur(ctx: Context, params: WorkerParameters) : CoroutineWorker(ctx, params) {
        override suspend fun doWork(): Result {
            if (Stockage.adresse(applicationContext) == null) return Result.success()
            lancer(applicationContext, premierPlan = false)
            // Échec ou non, on attend la prochaine période : inutile d'insister si SilkyOS est loin
            return Result.success()
        }
    }
}

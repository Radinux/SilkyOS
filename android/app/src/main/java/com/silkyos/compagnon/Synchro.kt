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
     * @param commande message à passer avant la synchro (ajout ou retrait d'une ville…) :
     *                 SilkyOS y répond par l'"info" à jour
     */
    suspend fun lancer(
        ctx: Context,
        premierPlan: Boolean,
        commande: String? = null,
        etape: (String) -> Unit = {},
    ): Result<String> = verrou.withLock {
        val resultat = runCatching { synchroniser(ctx, premierPlan, commande, etape) }
        Stockage.enregistrerSynchro(
            ctx, resultat.isSuccess,
            resultat.getOrElse { it.message ?: it.javaClass.simpleName },
        )
        resultat
    }

    private suspend fun synchroniser(ctx: Context, premierPlan: Boolean, commande: String?, etape: (String) -> Unit): String {
        val adresse = Stockage.adresse(ctx) ?: error("Aucun SilkyOS associé")
        if (ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            error("Permission Bluetooth refusée")
        }

        // La liaison permanente est là (ou revient vite) : on passe par elle
        EcouteNotifs.attendreLien()?.let { l ->
            return EcouteNotifs.gatt.withLock { echanger(ctx, l, premierPlan, commande, etape) }
        }
        val lien = LienBle(ctx)
        try {
            etape("Connexion à SilkyOS…")
            EcouteNotifs.gatt.withLock { lien.connecter(adresse) }
            return EcouteNotifs.gatt.withLock { echanger(ctx, lien, premierPlan, commande, etape) }
        } finally {
            // La liaison permanente partage le lien radio : ne pas la couper en sourdine
            if (!EcouteNotifs.boucleActive) runCatching { lien.desabonner() }
            lien.fermer()
        }
    }

    /** Heure, état de SilkyOS (ou commande), météo : sur une liaison déjà établie. */
    private suspend fun echanger(
        ctx: Context, lien: LienBle, premierPlan: Boolean, commande: String?, etape: (String) -> Unit,
    ): String {
        etape("Envoi de l'heure…")
        lien.envoyer(Protocole.heure())
        Protocole.graineFond(ctx)?.let { lien.envoyer(Protocole.theme(it)) }

        if (commande != null) {
            etape("Mise à jour des villes…")
            lien.envoyer(commande)
        } else {
            etape("Lecture de l'état…")
            lien.envoyer(Protocole.bonjour())
        }
        val info = lien.recevoir("info", 5_000)?.let(Protocole::lireInfo)
            ?: error("SilkyOS ne répond pas (firmware à jour ?)")
        Stockage.enregistrerInfo(ctx, info)

        // Les villes de SilkyOS en priorité ; sinon, là où est le téléphone
        val lieux = info.villes.ifEmpty { listOfNotNull(Meteo.position(ctx, premierPlan)) }
        if (lieux.isEmpty()) return "Heure envoyée (pas de ville ni de position pour la météo)"

        etape("Téléchargement de la météo…")
        val meteo = try {
            Meteo.telecharger(lieux)
        } catch (e: Exception) {
            return "Heure envoyée, météo indisponible : ${e.message}"
        }
        etape("Envoi de la météo…")
        meteo.forEach { lien.envoyer(Protocole.meteo(it)) }
        Stockage.enregistrerMeteo(ctx, meteo)
        return "Heure et météo envoyées"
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
            // Le Honor tue parfois l'écoute des notifications sans la relancer : on la réveille ici aussi
            if (EcouteNotifs.accesAccorde(applicationContext)) runCatching {
                android.service.notification.NotificationListenerService.requestRebind(
                    android.content.ComponentName(applicationContext, EcouteNotifs::class.java)
                )
            }
            lancer(applicationContext, premierPlan = false)
            // Échec ou non, on attend la prochaine période : inutile d'insister si SilkyOS est loin
            return Result.success()
        }
    }
}

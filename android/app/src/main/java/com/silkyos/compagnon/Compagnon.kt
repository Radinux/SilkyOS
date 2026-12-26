package com.silkyos.compagnon

import android.app.Activity
import android.bluetooth.le.ScanFilter
import android.companion.AssociationInfo
import android.companion.AssociationRequest
import android.companion.BluetoothLeDeviceFilter
import android.companion.CompanionDeviceManager
import android.companion.CompanionDeviceService
import android.content.Context
import android.content.IntentSender
import android.util.Log

/**
 * Silky déclaré à Android comme « appareil compagnon » (comme une montre) : Android relance
 * alors l'app quand Silky apparaît à portée, même après que MagicOS l'a tuée (SmartClean),
 * et la dispense des limites d'arrière-plan. Android demande une fois la permission.
 */
object Compagnon {
    private const val TAG = "SilkyCompagnon"

    private fun cdm(ctx: Context) = ctx.getSystemService(CompanionDeviceManager::class.java)

    private fun association(ctx: Context, adresse: String): AssociationInfo? =
        cdm(ctx)?.myAssociations?.firstOrNull { it.deviceMacAddress?.toString().equals(adresse, true) }

    /** À l'ouverture de l'app : associe Silky si ce n'est pas fait, puis surveille sa présence. */
    fun assurer(activite: Activity) {
        val adresse = Stockage.adresse(activite) ?: return
        val cdm = cdm(activite) ?: return
        if (association(activite, adresse) != null) { surveiller(activite, adresse); return }

        // Connecté, Silky ne s'annonce plus : on coupe la liaison le temps qu'Android le trouve
        EcouteNotifs.enPause = true
        val reprendre = Runnable { EcouteNotifs.enPause = false; EcouteNotifs.reveiller() }
        val principal = android.os.Handler(activite.mainLooper)
        principal.postDelayed(reprendre, 120_000)        // Au plus 2 min, quoi qu'il arrive
        val fin = { principal.removeCallbacks(reprendre); reprendre.run() }

        val filtre = BluetoothLeDeviceFilter.Builder()
            .setScanFilter(ScanFilter.Builder().setDeviceAddress(adresse.uppercase()).build())
            .build()
        val demande = AssociationRequest.Builder()
            .addDeviceFilter(filtre)
            .setSingleDevice(true)
            .build()
        cdm.associate(demande, activite.mainExecutor, object : CompanionDeviceManager.Callback() {
            override fun onAssociationPending(intentSender: IntentSender) {
                runCatching { activite.startIntentSenderForResult(intentSender, 42, null, 0, 0, 0) }
                    .onFailure { Log.w(TAG, "Dialogue d'association impossible", it) }
            }
            override fun onAssociationCreated(info: AssociationInfo) {
                Log.i(TAG, "Silky associé comme appareil compagnon")
                fin()
                surveiller(activite, adresse)
            }
            override fun onFailure(error: CharSequence?) {
                Log.w(TAG, "Association refusée : $error")
                fin()
            }
        })
    }

    @Suppress("DEPRECATION")   // Remplacé en API 36 par ObservingDevicePresenceRequest, même effet
    private fun surveiller(ctx: Context, adresse: String) {
        runCatching { cdm(ctx)?.startObservingDevicePresence(adresse.uppercase()) }
            .onSuccess { Log.i(TAG, "Présence de Silky surveillée") }
            .onFailure { Log.w(TAG, "Surveillance impossible", it) }
    }

    /** « Oublier » : Silky n'est plus un appareil compagnon. */
    fun oublier(ctx: Context) {
        val adresse = Stockage.adresse(ctx) ?: return
        val info = association(ctx, adresse) ?: return
        runCatching { cdm(ctx)?.disassociate(info.id) }
    }
}

/** Android nous réveille ici quand Silky apparaît : on relance le gardien et la liaison. */
class PresenceSilky : CompanionDeviceService() {
    override fun onDeviceAppeared(associationInfo: AssociationInfo) {
        Log.i("SilkyCompagnon", "Silky à portée : relance de la liaison")
        Gardien.demarrer(this)
        if (EcouteNotifs.accesAccorde(this) && !EcouteNotifs.branchee) EcouteNotifs.rebrancher(this)
    }

    override fun onDeviceDisappeared(associationInfo: AssociationInfo) {}
}

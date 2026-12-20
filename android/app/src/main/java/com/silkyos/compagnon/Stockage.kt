package com.silkyos.compagnon

import android.content.Context
import androidx.core.content.edit

/** Ce que l'app retient entre deux lancements (et entre deux synchros en arrière-plan). */
object Stockage {
    private fun prefs(ctx: Context) = ctx.getSharedPreferences("silky", Context.MODE_PRIVATE)

    // --- Le SilkyOS associé ---
    fun adresse(ctx: Context): String? = prefs(ctx).getString("adresse", null)
    fun associer(ctx: Context, adresse: String) = prefs(ctx).edit { putString("adresse", adresse) }
    fun oublier(ctx: Context) = prefs(ctx).edit { clear() }

    fun synchroAuto(ctx: Context) = prefs(ctx).getBoolean("auto", true)
    fun definirSynchroAuto(ctx: Context, actif: Boolean) = prefs(ctx).edit { putBoolean("auto", actif) }

    // --- Dernier état connu de SilkyOS ---
    fun enregistrerInfo(ctx: Context, info: InfoSilky) = prefs(ctx).edit {
        putString("fw", info.version)
        putInt("bat", info.batterie)
        putBoolean("chg", info.enCharge)
        putString("villes", info.villes.joinToString(", ") { it.nom })
    }

    fun info(ctx: Context): Etat? {
        val p = prefs(ctx)
        val fw = p.getString("fw", null) ?: return null
        return Etat(fw, p.getInt("bat", -1), p.getBoolean("chg", false), p.getString("villes", "") ?: "")
    }

    // --- Dernière synchro ---
    fun enregistrerSynchro(ctx: Context, ok: Boolean, message: String) = prefs(ctx).edit {
        putLong("synchro_quand", System.currentTimeMillis())
        putBoolean("synchro_ok", ok)
        putString("synchro_msg", message)
    }

    fun derniereSynchro(ctx: Context): Synchro? {
        val p = prefs(ctx)
        val quand = p.getLong("synchro_quand", 0)
        if (quand == 0L) return null
        return Synchro(quand, p.getBoolean("synchro_ok", false), p.getString("synchro_msg", "") ?: "")
    }

    // --- Dernière position connue (Android en donne rarement une en arrière-plan) ---
    fun enregistrerPosition(ctx: Context, lieu: Lieu) = prefs(ctx).edit {
        putString("pos_nom", lieu.nom)
        putString("pos_lat", lieu.lat.toString())
        putString("pos_lon", lieu.lon.toString())
    }

    fun positionEnregistree(ctx: Context): Lieu? {
        val p = prefs(ctx)
        val nom = p.getString("pos_nom", null) ?: return null
        val lat = p.getString("pos_lat", null)?.toDoubleOrNull() ?: return null
        val lon = p.getString("pos_lon", null)?.toDoubleOrNull() ?: return null
        return Lieu(nom, lat, lon)
    }

    data class Etat(val version: String, val batterie: Int, val enCharge: Boolean, val villes: String)
    data class Synchro(val quand: Long, val ok: Boolean, val message: String)
}

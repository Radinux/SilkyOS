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

    fun batterieDemandee(ctx: Context) = prefs(ctx).getBoolean("batterie_demandee", false)
    fun marquerBatterieDemandee(ctx: Context) = prefs(ctx).edit { putBoolean("batterie_demandee", true) }

    fun notifs(ctx: Context) = prefs(ctx).getBoolean("notifs", true)
    fun definirNotifs(ctx: Context, actif: Boolean) = prefs(ctx).edit { putBoolean("notifs", actif) }

    fun synchroAuto(ctx: Context) = prefs(ctx).getBoolean("auto", true)
    fun definirSynchroAuto(ctx: Context, actif: Boolean) = prefs(ctx).edit { putBoolean("auto", actif) }

    // --- Dernier état connu de SilkyOS ---
    fun enregistrerInfo(ctx: Context, info: InfoSilky) = prefs(ctx).edit {
        putString("fw", info.version)
        putInt("build", info.build)
        putInt("bat", info.batterie)
        putBoolean("chg", info.enCharge)
        putString("villes", org.json.JSONArray(info.villes.map {
            org.json.JSONArray().put(it.nom).put(it.lat).put(it.lon)
        }).toString())
    }

    private fun lireVilles(brut: String?): List<Lieu> = runCatching {
        val a = org.json.JSONArray(brut ?: "[]")
        List(a.length()) { a.getJSONArray(it).let { v -> Lieu(v.getString(0), v.getDouble(1), v.getDouble(2)) } }
    }.getOrDefault(emptyList())           // Ancien format ("Paris, Metz") : relu à la prochaine synchro

    fun info(ctx: Context): Etat? {
        val p = prefs(ctx)
        val fw = p.getString("fw", null) ?: return null
        return Etat(fw, p.getInt("build", 0), p.getInt("bat", -1), p.getBoolean("chg", false), lireVilles(p.getString("villes", null)))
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

    // --- Météo envoyée lors de la dernière synchro (ville principale en premier) ---
    fun enregistrerMeteo(ctx: Context, villes: List<MeteoVille>) = prefs(ctx).edit {
        putString("meteo", org.json.JSONArray(villes.map { Protocole.meteo(it) }).toString())
        putLong("meteo_quand", System.currentTimeMillis())
    }

    fun meteo(ctx: Context): List<MeteoVille> {
        val brut = prefs(ctx).getString("meteo", null) ?: return emptyList()
        return runCatching {
            val a = org.json.JSONArray(brut)
            List(a.length()) { Protocole.lireMeteo(org.json.JSONObject(a.getString(it))) }
        }.getOrDefault(emptyList())
    }

    fun meteoQuand(ctx: Context) = prefs(ctx).getLong("meteo_quand", 0)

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

    data class Etat(val version: String, val build: Int, val batterie: Int, val enCharge: Boolean, val villes: List<Lieu>)
    data class Synchro(val quand: Long, val ok: Boolean, val message: String)
}

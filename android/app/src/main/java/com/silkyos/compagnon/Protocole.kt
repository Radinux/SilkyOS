package com.silkyos.compagnon

import org.json.JSONArray
import org.json.JSONObject
import java.text.Normalizer
import java.util.UUID

/**
 * Le protocole SilkyOS <-> Compagnon : une ligne de JSON par message, terminée par '\n'.
 * Doit rester identique à celui décrit en tête de src/Bluetooth.cpp, côté firmware.
 */
object Protocole {
    val SERVICE: UUID = UUID.fromString("c376a333-7d4f-4a0b-b71c-5c2c3be779ad")
    val RX: UUID      = UUID.fromString("daa9c59c-9171-49a3-b25b-0aee044b351c")   // Téléphone → SilkyOS
    val TX: UUID      = UUID.fromString("fb68d424-9b93-434e-9331-c0d9072fe72f")   // SilkyOS → téléphone
    val CCCD: UUID    = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")   // Abonnement aux notifications

    fun bonjour() = JSONObject().put("t", "bonjour").toString()

    fun heure(epochSecondes: Long = System.currentTimeMillis() / 1000) =
        JSONObject().put("t", "heure").put("ts", epochSecondes).toString()

    fun meteo(m: MeteoVille): String {
        val jours = JSONArray()
        m.jours.forEach { j -> jours.put(JSONArray().put(j.min).put(j.max).put(j.code).put(j.pluie)) }
        return JSONObject()
            .put("t", "meteo")
            .put("ville", m.lieu.nom)
            .put("lat", m.lieu.lat)
            .put("lon", m.lieu.lon)
            .put("temp", m.temp)
            .put("hum", m.humidite)
            .put("vent", m.vent)
            .put("code", m.code)
            .put("uv", m.uv)
            .put("j", jours)
            .toString()
    }

    /** Réponse de SilkyOS à "bonjour" (ou envoyée toute seule toutes les 5 min). */
    fun lireInfo(o: JSONObject): InfoSilky {
        val villes = mutableListOf<Lieu>()
        val liste = o.optJSONArray("villes") ?: JSONArray()
        for (i in 0 until liste.length()) {
            val v = liste.getJSONArray(i)
            villes += Lieu(v.getString(0), v.getDouble(1), v.getDouble(2))
        }
        return InfoSilky(
            version  = o.optString("fw", "?"),
            build    = o.optInt("build", 0),
            batterie = o.optInt("bat", -1),
            enCharge = o.optInt("chg", 0) == 1,
            villes   = villes,
        )
    }

    /** Les polices de SilkyOS n'ont ni accents ni caractères spéciaux, et un nom fait 31 caractères max. */
    fun nomPourSilky(nom: String): String =
        Normalizer.normalize(nom, Normalizer.Form.NFD)
            .replace(Regex("\\p{M}"), "")
            .replace(Regex("[^\\x20-\\x7E]"), "")
            .take(31)
}

data class Lieu(val nom: String, val lat: Double, val lon: Double)

data class InfoSilky(
    val version: String,
    val build: Int,
    val batterie: Int,
    val enCharge: Boolean,
    val villes: List<Lieu>,
)

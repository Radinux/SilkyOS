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
    val OTA: UUID     = UUID.fromString("5b1f0a7e-3c2d-4e8b-9a61-7d0c2b4f8e13")   // Firmware, octets bruts

    /** Annonce une mise à jour : Silky répond {"t":"ota","pret":1}, puis le firmware part sur OTA. */
    fun ota(taille: Int, md5: String) = JSONObject().put("t", "ota").put("taille", taille).put("md5", md5).toString()

    fun bonjour() = JSONObject().put("t", "bonjour").toString()

    /** Couleur dominante du fond d'écran (0xRRGGBB) : Silky en tire son thème « Téléphone ». */
    fun theme(graine: Int) = JSONObject().put("t", "theme").put("graine", graine and 0xFFFFFF).toString()

    /** La couleur dominante du fond d'écran, ou null si Android ne la donne pas. */
    fun graineFond(ctx: android.content.Context): Int? = runCatching {
        ctx.getSystemService(android.app.WallpaperManager::class.java)
            .getWallpaperColors(android.app.WallpaperManager.FLAG_SYSTEM)?.primaryColor?.toArgb()
    }.getOrNull()

    fun heure(epochSecondes: Long = System.currentTimeMillis() / 1000) =
        JSONObject().put("t", "heure").put("ts", epochSecondes).toString()

    /** Gestion des villes de SilkyOS : il répond par un "info" avec la liste à jour. */
    fun ajouterVille(l: Lieu) =
        JSONObject().put("t", "ville+").put("ville", l.nom).put("lat", l.lat).put("lon", l.lon).toString()
    fun retirerVille(nom: String) = JSONObject().put("t", "ville-").put("ville", nom).toString()
    fun villePrincipale(nom: String) = JSONObject().put("t", "ville1").put("ville", nom).toString()

    const val VILLES_MAX = 6                  // METEO_MAX_VILLES côté firmware

    fun meteo(m: MeteoVille): String {
        val jours = JSONArray()
        m.jours.forEach { j -> jours.put(JSONArray().put(j.min).put(j.max).put(j.code).put(j.pluie)) }
        val heures = JSONArray()
        m.heures.forEach { h -> heures.put(JSONArray().put(h.temp).put(h.code).put(h.pluie)) }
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
            .put("h0", m.heure0)
            .put("h", heures)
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

    /** Relit un message "meteo" (l'app garde ceux qu'elle a envoyés, pour les afficher). */
    fun lireMeteo(o: JSONObject): MeteoVille {
        val j = o.getJSONArray("j")
        return MeteoVille(
            lieu     = Lieu(o.getString("ville"), o.getDouble("lat"), o.getDouble("lon")),
            temp     = o.getInt("temp"),
            humidite = o.optInt("hum"),
            vent     = o.optInt("vent"),
            code     = o.optInt("code"),
            uv       = o.optInt("uv"),
            jours    = List(j.length()) {
                val d = j.getJSONArray(it)
                Jour(d.getInt(0), d.getInt(1), d.getInt(2), d.getInt(3))
            },
            heure0   = o.optInt("h0"),
            heures   = o.optJSONArray("h")?.let { h ->
                List(h.length()) { val d = h.getJSONArray(it); Heure(d.getInt(0), d.getInt(1), d.getInt(2)) }
            } ?: emptyList(),
        )
    }

    /** Musique en cours sur le téléphone (null : plus rien). vol de 0 à 100 ; pos et duree en ms. */
    fun musique(lecture: Boolean?, app: String = "", titre: String = "", artiste: String = "", vol: Int = 0,
                pos: Long = 0, duree: Long = 0): String {
        val o = JSONObject().put("t", "musique")
        if (lecture == null) return o.put("present", 0).toString()
        return o.put("present", 1)
            .put("lecture", if (lecture) 1 else 0)
            .put("vol", vol)
            .put("pos", pos)
            .put("duree", duree)
            .put("app", octets(nomPourSilky(app), 23))
            .put("titre", octets(sansAccents(titre), 63))
            .put("artiste", octets(sansAccents(artiste), 47))
            .toString()
    }

    /** Pochette : JPEG en base64, découpé en lignes de taille raisonnable. Vide : "pas de pochette". */
    const val POCHETTE_COTE = 88                      // MUSIQUE_POCHETTE_COTE côté firmware
    fun pochette(jpeg: ByteArray?): List<String> {
        if (jpeg == null) return listOf(JSONObject().put("t", "pochette").put("n", 0).toString())
        val b64 = android.util.Base64.encodeToString(jpeg, android.util.Base64.NO_WRAP)
        val morceaux = b64.chunked(1200)
        return morceaux.mapIndexed { i, d ->
            JSONObject().put("t", "pochette").put("n", morceaux.size).put("i", i).put("d", d).toString()
        }
    }

    /** Icône d'une app (RGB565 brut, ICONE_COTE px), envoyée juste avant ses notifications.
     *  Le nom est celui de notif() : c'est lui qui relie l'icône aux notifs côté Silky. */
    const val ICONE_COTE = 32                         // ICONE_COTE côté firmware
    fun icone(appli: String, rgb565: ByteArray): List<String> {
        val nom = octets(nomPourSilky(appli), 23)
        val morceaux = android.util.Base64.encodeToString(rgb565, android.util.Base64.NO_WRAP).chunked(1200)
        return morceaux.mapIndexed { i, d ->
            JSONObject().put("t", "icone").put("app", nom).put("n", morceaux.size).put("i", i).put("d", d).toString()
        }
    }

    /** Une notification du téléphone, en texte que SilkyOS sait afficher. */
    fun notif(appli: String, titre: String, texte: String) = JSONObject()
        .put("t", "notif")
        .put("app", octets(nomPourSilky(appli), 23))
        .put("titre", octets(sansAccents(titre), 47))
        .put("texte", octets(sansAccents(texte.replace(Regex("\\s+"), " ")), 159))
        .toString()

    /** Ce que les polices de SilkyOS savent dessiner : latin avec accents, guillemets, €… */
    private const val EN_PLUS = "ŒœŸ–—‘’“”•…€"
    private fun dessinable(c: Char) = c == '\n' || c in ' '..'~' || c in '\u00A0'..'\u00FF' || c in EN_PLUS

    /** Garde les accents connus ; "ș" devient "s", les emoji sautent. */
    private fun sansAccents(s: String) = buildString {
        for (c in s) {
            if (dessinable(c)) append(c)
            else Normalizer.normalize(c.toString(), Normalizer.Form.NFD)
                .replace(Regex("\\p{M}"), "").filter(::dessinable).let(::append)
        }
    }.trim()

    /** Un nom de 31 octets max pour SilkyOS (un accent en prend 2). */
    fun nomPourSilky(nom: String): String = octets(sansAccents(nom), 31)

    /** Coupe à n octets UTF-8 sans casser de caractère. */
    private fun octets(s: String, n: Int): String {
        var total = 0
        val fin = s.indexOfFirst { total += it.toString().toByteArray().size; total > n }
        return if (fin < 0) s else s.substring(0, fin)
    }
}

data class Lieu(val nom: String, val lat: Double, val lon: Double)

data class InfoSilky(
    val version: String,
    val build: Int,
    val batterie: Int,
    val enCharge: Boolean,
    val villes: List<Lieu>,
)

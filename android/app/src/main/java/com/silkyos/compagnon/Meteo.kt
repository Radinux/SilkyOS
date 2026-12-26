package com.silkyos.compagnon

import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.location.Geocoder
import android.location.Location
import android.location.LocationManager
import android.Manifest
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONArray
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale
import kotlin.coroutines.resume
import kotlin.math.roundToInt

/** Une ville trouvée par la recherche : "Pont-a-Mousson" + "Grand Est, France". */
data class VilleTrouvee(val lieu: Lieu, val region: String)

data class Jour(val min: Int, val max: Int, val code: Int, val pluie: Int)

/** Une heure de prévision. */
data class Heure(val temp: Int, val code: Int, val pluie: Int)

data class MeteoVille(
    val lieu: Lieu,
    val temp: Int,
    val humidite: Int,
    val vent: Int,
    val code: Int,      // Code météo WMO, comme côté SilkyOS
    val uv: Int,
    val jours: List<Jour>,
    val heure0: Int = 0,               // Heure locale de la 1re prévision horaire
    val heures: List<Heure> = emptyList(),
)

object Meteo {
    /**
     * Une seule requête Open-Meteo pour toutes les villes, exactement comme le fait SilkyOS en WiFi :
     * les données arrivent sur la montre au même format, qu'elles passent par le WiFi ou le téléphone.
     */
    suspend fun telecharger(lieux: List<Lieu>): List<MeteoVille> = withContext(Dispatchers.IO) {
        if (lieux.isEmpty()) return@withContext emptyList()
        val lats = lieux.joinToString(",") { String.format(Locale.US, "%.4f", it.lat) }
        val lons = lieux.joinToString(",") { String.format(Locale.US, "%.4f", it.lon) }
        val url = URL(
            "https://api.open-meteo.com/v1/forecast?latitude=$lats&longitude=$lons" +
            "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code" +
            "&daily=weather_code,temperature_2m_max,temperature_2m_min," +
            "precipitation_probability_max,uv_index_max" +
            "&hourly=temperature_2m,weather_code,precipitation_probability&forecast_hours=24" +
            "&timezone=auto&forecast_days=3"
        )

        val cnx = url.openConnection() as HttpURLConnection
        cnx.connectTimeout = 10_000
        cnx.readTimeout = 10_000
        val corps = try {
            if (cnx.responseCode != 200) error("Open-Meteo : erreur HTTP ${cnx.responseCode}")
            cnx.inputStream.bufferedReader().use { it.readText() }
        } finally {
            cnx.disconnect()
        }

        // Plusieurs villes : un tableau. Une seule : un objet tout seul.
        val reponses = if (corps.trimStart().startsWith("[")) {
            val a = JSONArray(corps)
            List(a.length()) { a.getJSONObject(it) }
        } else {
            listOf(JSONObject(corps))
        }
        reponses.zip(lieux).map { (o, lieu) -> lireVille(o, lieu) }
    }

    private fun lireVille(o: JSONObject, lieu: Lieu): MeteoVille {
        val c = o.getJSONObject("current")
        val d = o.getJSONObject("daily")
        val jours = List(minOf(3, d.getJSONArray("time").length())) { j ->
            Jour(
                min   = d.getJSONArray("temperature_2m_min").optDouble(j, 0.0).roundToInt(),
                max   = d.getJSONArray("temperature_2m_max").optDouble(j, 0.0).roundToInt(),
                code  = d.getJSONArray("weather_code").optInt(j, 0),
                pluie = d.getJSONArray("precipitation_probability_max").optInt(j, 0),
            )
        }
        return MeteoVille(
            lieu     = lieu,
            temp     = c.optDouble("temperature_2m", 0.0).roundToInt(),
            humidite = c.optInt("relative_humidity_2m", 0),
            vent     = c.optDouble("wind_speed_10m", 0.0).roundToInt(),
            code     = c.optInt("weather_code", 0),
            uv       = d.getJSONArray("uv_index_max").optDouble(0, 0.0).roundToInt(),
            jours    = jours,
            heure0   = heure0(o),
            heures   = heures(o),
        )
    }

    private fun heure0(o: JSONObject): Int {
        val t = o.optJSONObject("hourly")?.optJSONArray("time")?.optString(0) ?: return 0
        return if (t.length >= 13) t.substring(11, 13).toIntOrNull() ?: 0 else 0
    }

    private fun heures(o: JSONObject): List<Heure> {
        val h = o.optJSONObject("hourly") ?: return emptyList()
        val t = h.optJSONArray("temperature_2m") ?: return emptyList()
        val c = h.optJSONArray("weather_code")
        val p = h.optJSONArray("precipitation_probability")
        return List(minOf(24, t.length())) { k ->
            Heure(t.optDouble(k, 0.0).roundToInt(), c?.optInt(k, 0) ?: 0, p?.optInt(k, 0) ?: 0)
        }
    }

    // ---------------------------------------------------------------- Recherche de ville

    /** Géocodage Open-Meteo (gratuit, sans clé), noms en français. */
    suspend fun chercherVilles(texte: String): List<VilleTrouvee> = withContext(Dispatchers.IO) {
        val q = java.net.URLEncoder.encode(texte.trim(), "UTF-8")
        val cnx = URL("https://geocoding-api.open-meteo.com/v1/search?name=$q&count=10&language=fr&format=json")
            .openConnection() as HttpURLConnection
        cnx.connectTimeout = 10_000
        cnx.readTimeout = 10_000
        val corps = try {
            if (cnx.responseCode != 200) error("Recherche : erreur HTTP ${cnx.responseCode}")
            cnx.inputStream.bufferedReader().use { it.readText() }
        } finally {
            cnx.disconnect()
        }
        val res = JSONObject(corps).optJSONArray("results") ?: return@withContext emptyList()
        List(res.length()) { res.getJSONObject(it) }.map { o ->
            VilleTrouvee(
                lieu = Lieu(Protocole.nomPourSilky(o.getString("name")), o.getDouble("latitude"), o.getDouble("longitude")),
                region = listOf(o.optString("admin1"), o.optString("country"))
                    .filter { it.isNotBlank() }.joinToString(", "),
            )
        }
    }

    // ---------------------------------------------------------------- Position du téléphone

    fun positionAutorisee(ctx: Context) =
        ctx.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED

    /**
     * Position actuelle (app ouverte) ou dernière connue (en arrière-plan, Android ne donne
     * souvent rien) : on retombe alors sur la dernière position enregistrée.
     */
    @SuppressLint("MissingPermission")
    suspend fun position(ctx: Context, fraiche: Boolean): Lieu? {
        var loc: Location? = null
        if (positionAutorisee(ctx)) {
            val lm = ctx.getSystemService(LocationManager::class.java)
            val fournisseur = when {
                lm.isProviderEnabled(LocationManager.FUSED_PROVIDER)   -> LocationManager.FUSED_PROVIDER
                lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER) -> LocationManager.NETWORK_PROVIDER
                else -> null
            }
            if (fournisseur != null) {
                loc = runCatching {
                    if (fraiche) withTimeoutOrNull(10_000) { positionActuelle(lm, fournisseur, ctx) }
                    else null
                }.getOrNull() ?: runCatching { lm.getLastKnownLocation(fournisseur) }.getOrNull()
            }
        }

        if (loc == null) return Stockage.positionEnregistree(ctx)

        val nom = nomDuLieu(ctx, loc.latitude, loc.longitude)
        val lieu = Lieu(nom, loc.latitude, loc.longitude)
        Stockage.enregistrerPosition(ctx, lieu)
        return lieu
    }

    @SuppressLint("MissingPermission")
    private suspend fun positionActuelle(lm: LocationManager, fournisseur: String, ctx: Context): Location? =
        suspendCancellableCoroutine { cont ->
            val annulation = android.os.CancellationSignal()
            cont.invokeOnCancellation { annulation.cancel() }
            lm.getCurrentLocation(fournisseur, annulation, ctx.mainExecutor) { cont.resume(it) }
        }

    private suspend fun nomDuLieu(ctx: Context, lat: Double, lon: Double): String {
        val trouve = withTimeoutOrNull(5_000) {
            suspendCancellableCoroutine<String?> { cont ->
                runCatching {
                    Geocoder(ctx, Locale.FRANCE).getFromLocation(lat, lon, 1, object : Geocoder.GeocodeListener {
                        override fun onGeocode(adresses: MutableList<android.location.Address>) {
                            val a = adresses.firstOrNull()
                            cont.resume(a?.locality ?: a?.subAdminArea)
                        }
                        override fun onError(message: String?) { cont.resume(null) }
                    })
                }.onFailure { cont.resume(null) }
            }
        }
        return Protocole.nomPourSilky(trouve ?: "Ma position").ifBlank { "Ma position" }
    }
}

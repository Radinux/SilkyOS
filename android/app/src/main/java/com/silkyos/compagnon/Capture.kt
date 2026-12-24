package com.silkyos.compagnon

import android.Manifest
import android.content.ContentValues
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.net.Uri
import android.provider.MediaStore
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import java.nio.ByteBuffer
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Capture d'écran de SilkyOS : on demande "capture", il répond par l'image (RGB565)
 * découpée en messages "ecran". Passe par la liaison permanente si elle est là.
 */
object Capture {

    suspend fun prendre(ctx: Context): Bitmap {
        val adresse = Stockage.adresse(ctx) ?: error("Aucun SilkyOS associé")
        if (ctx.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            error("Permission Bluetooth refusée")
        }
        EcouteNotifs.attendreLien()?.let { l ->
            return EcouteNotifs.gatt.withLock { recuperer(l) }
        }
        val lien = LienBle(ctx)
        try {
            EcouteNotifs.gatt.withLock { lien.connecter(adresse) }
            return EcouteNotifs.gatt.withLock { recuperer(lien) }
        } finally {
            if (!EcouteNotifs.boucleActive) runCatching { lien.desabonner() }
            lien.fermer()
        }
    }

    private suspend fun recuperer(lien: LienBle): Bitmap {
        lien.envoyer("{\"t\":\"capture\"}")
        var morceaux: Array<ByteArray?>? = null
        var w = 0
        var h = 0
        while (morceaux == null || morceaux.any { it == null }) {
            val o = lien.recevoir("ecran", 8_000)
                ?: error(if (morceaux == null) "SilkyOS ne répond pas (firmware à jour ?)" else "Capture incomplète : réessaie")
            val n = o.getInt("n")
            if (morceaux == null || morceaux.size != n) {
                morceaux = arrayOfNulls(n)
                w = o.getInt("w")
                h = o.getInt("h")
            }
            morceaux[o.getInt("i")] = android.util.Base64.decode(o.getString("d"), android.util.Base64.DEFAULT)
        }
        val octets = ByteBuffer.allocate(w * h * 2)
        morceaux.forEach { octets.put(it!!) }
        octets.rewind()
        // RGB565 petit-boutiste : exactement le format d'un Bitmap RGB_565
        val image = Bitmap.createBitmap(w, h, Bitmap.Config.RGB_565)
        image.copyPixelsFromBuffer(octets)
        return image
    }

    /** Dans la galerie, album Images/SilkyOS (PNG). */
    suspend fun enregistrer(ctx: Context, image: Bitmap): Uri = withContext(Dispatchers.IO) {
        val nom = "Silky_" + SimpleDateFormat("yyyyMMdd_HHmmss", Locale.FRANCE).format(Date()) + ".png"
        val valeurs = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, nom)
            put(MediaStore.Images.Media.MIME_TYPE, "image/png")
            put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/SilkyOS")
        }
        val uri = ctx.contentResolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, valeurs)
            ?: error("Galerie inaccessible")
        ctx.contentResolver.openOutputStream(uri)?.use { image.compress(Bitmap.CompressFormat.PNG, 100, it) }
            ?: error("Galerie inaccessible")
        uri
    }
}

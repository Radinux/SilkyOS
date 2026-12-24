package com.silkyos.compagnon

import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.launch

/** Capture de l'écran de Silky : l'image, enregistrée dans la galerie, et un bouton Partager. */
@Composable
internal fun EcranSilky(occupe: Boolean) {
    val ctx = LocalContext.current
    val portee = rememberCoroutineScope()
    var image by remember { mutableStateOf<Bitmap?>(null) }
    var fichier by remember { mutableStateOf<Uri?>(null) }
    var enCours by remember { mutableStateOf(false) }
    var erreur by remember { mutableStateOf<String?>(null) }

    fun capturer() {
        if (enCours || occupe) return
        enCours = true
        erreur = null
        portee.launch {
            runCatching {
                val b = Capture.prendre(ctx)
                image = b
                fichier = Capture.enregistrer(ctx, b)
            }.onFailure { erreur = it.message ?: it.javaClass.simpleName }
            enCours = false
        }
    }

    Titre("Écran de Silky")
    Spacer(Modifier.height(12.dp))
    Groupe {
        image?.let { b ->
            Box(Modifier.fillMaxWidth().padding(16.dp), contentAlignment = Alignment.Center) {
                Image(
                    b.asImageBitmap(),
                    contentDescription = "Écran de Silky",
                    filterQuality = FilterQuality.None,           // Pixels nets, sans flou
                    contentScale = ContentScale.Fit,
                    // Agrandie : 400 dp de haut en portrait, toute la largeur en paysage
                    modifier = (if (b.width < b.height) Modifier.height(400.dp) else Modifier.fillMaxWidth())
                        .aspectRatio(b.width.toFloat() / b.height)
                        .clip(RoundedCornerShape(12.dp)),
                )
            }
            Trait()
        }
        Row(
            Modifier
                .fillMaxWidth()
                .clickable(enabled = !enCours && !occupe) { capturer() }
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Text(
                    if (enCours) "Capture en cours…" else if (image == null) "Prendre une capture" else "Reprendre une capture",
                    color = Coul.accent, fontSize = 16.sp,
                )
                Text(
                    erreur ?: if (fichier != null) "Enregistrée dans Images › SilkyOS" else "Ce que Silky affiche, en quelques secondes",
                    color = if (erreur != null) Coul.rouge else Coul.texte2, fontSize = 13.sp,
                )
            }
            if (enCours) {
                Spacer(Modifier.width(12.dp))
                CircularProgressIndicator(Modifier.size(22.dp), color = Coul.accent, strokeWidth = 2.dp)
            }
        }
        fichier?.let { uri ->
            Trait()
            Row(
                Modifier
                    .fillMaxWidth()
                    .clickable {
                        val envoi = Intent(Intent.ACTION_SEND)
                            .setType("image/png")
                            .putExtra(Intent.EXTRA_STREAM, uri)
                            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                        ctx.startActivity(Intent.createChooser(envoi, "Partager la capture"))
                    }
                    .padding(horizontal = 16.dp, vertical = 14.dp),
                horizontalArrangement = Arrangement.Start,
            ) {
                Text("Partager", color = Coul.accent, fontSize = 16.sp)
            }
        }
    }
}

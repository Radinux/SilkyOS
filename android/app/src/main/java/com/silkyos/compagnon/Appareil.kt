package com.silkyos.compagnon

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import kotlinx.coroutines.delay
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Ce que montre la réplique de l'écran. */
sealed interface Affichage {
    data object Eteint : Affichage                     // Pas encore associé, pas de permission
    data object Recherche : Affichage                  // Scan Bluetooth en cours
    data class Allume(
        val meteo: MeteoVille?,                        // Ville principale (null : pas encore de météo)
        val batterie: Int,
        val enCharge: Boolean,
        val liaison: Boolean,                          // Synchro en cours : icône Bluetooth allumée
    ) : Affichage
}

/**
 * SilkyOS en miniature : un cadre avec l'encodeur, et l'écran 320 x 170 en paysage, dessiné comme
 * le firmware le dessine (Montserrat, Material Symbols, ses couleurs). Tout y est mesuré en
 * "pixels SilkyOS", convertis à la taille réelle de l'écran du téléphone.
 *
 * @param reveil change à chaque synchro réussie : l'écran se rallume, comme à la réception
 */
@Composable
fun Appareil(affichage: Affichage, reveil: Int, modifier: Modifier = Modifier) {
    Row(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(26.dp))
            .background(Coul.cadre)
            .border(1.dp, Color.White.copy(alpha = 0.06f), RoundedCornerShape(26.dp))
            .padding(start = 12.dp, top = 12.dp, bottom = 12.dp, end = 10.dp)
            .semantics { contentDescription = descriptionPourLecteur(affichage) },
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier
                .weight(1f)
                .aspectRatio(320f / 170f)
                .clip(RoundedCornerShape(8.dp))
                .background(Coul.ecran)
        ) {
            Ecran(affichage, reveil)
        }
        Spacer(Modifier.width(10.dp))
        Encodeur()
    }
}

/** Le bouton rotatif, à droite de l'écran. */
@Composable
private fun Encodeur() {
    Box(
        Modifier
            .size(30.dp)
            .clip(CircleShape)
            .background(Color(0xFF2A405A))
            .border(1.dp, Color.White.copy(alpha = 0.10f), CircleShape),
        contentAlignment = Alignment.Center,
    ) {
        Box(Modifier.size(16.dp).clip(CircleShape).background(Color(0xFF1A2B3F)))
    }
}

@Composable
private fun Ecran(affichage: Affichage, reveil: Int) {
    // Rétroéclairage : un voile noir qui s'efface quand des données arrivent
    val voile = remember { Animatable(0f) }
    LaunchedEffect(reveil) {
        if (reveil > 0) {
            voile.snapTo(0.92f)
            voile.animateTo(0f, tween(durationMillis = 900, easing = LinearEasing))
        }
    }

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val px = maxWidth / 320f                    // Un pixel de SilkyOS, en dp
        val d = LocalDensity.current
        fun sp(n: Float): TextUnit = with(d) { (px * n).toSp() }
        fun dp(n: Float): Dp = px * n

        when (affichage) {
            Affichage.Eteint -> Unit                // Écran noir : rien à dire tant qu'il n'est pas associé

            Affichage.Recherche -> {
                val t = rememberInfiniteTransition(label = "recherche")
                val a by t.animateFloat(
                    0.25f, 1f, infiniteRepeatable(tween(900), RepeatMode.Reverse), label = "pulsation",
                )
                Column(
                    Modifier.fillMaxSize(),
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Icone(Ico.BT_RECHERCHE, sp(34f), Coul.accent, Modifier.alpha(a))
                    Spacer(Modifier.height(dp(8f)))
                    TexteEcran("Recherche...", sp(13f), Coul.ecranTexte2)
                }
            }

            is Affichage.Allume -> {
                Column(Modifier.fillMaxSize().padding(horizontal = dp(10f), vertical = dp(6f))) {
                    BarreEtat(affichage, ::sp, ::dp)
                    Spacer(Modifier.height(dp(6f)))
                    val m = affichage.meteo
                    if (m == null) {
                        Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                            TexteEcran("Pas encore de meteo", sp(13f), Coul.ecranTexte2)
                        }
                    } else {
                        Row(Modifier.fillMaxSize()) {
                            MeteoActuelle(m, Modifier.weight(1.15f), ::sp, ::dp)
                            Spacer(Modifier.width(dp(8f)))
                            Previsions(m, Modifier.weight(1f), ::sp, ::dp)
                        }
                    }
                }
            }
        }

        if (voile.value > 0f) {
            Box(Modifier.fillMaxSize().background(Color.Black.copy(alpha = voile.value)))
        }
    }
}

@Composable
private fun BarreEtat(a: Affichage.Allume, sp: (Float) -> TextUnit, dp: (Float) -> Dp) {
    var heure by remember { mutableStateOf(heureActuelle()) }
    LaunchedEffect(Unit) {
        while (true) {
            heure = heureActuelle()
            delay(1_000)
        }
    }
    Row(Modifier.fillMaxWidth().height(dp(18f)), verticalAlignment = Alignment.CenterVertically) {
        TexteEcran(heure, sp(13f), Color.White, gras = true)
        Spacer(Modifier.weight(1f))
        if (a.liaison) {
            Icone(Ico.BT, sp(13f), Coul.accent)
            Spacer(Modifier.width(dp(6f)))
        }
        if (a.batterie >= 0) {
            TexteEcran("${a.batterie}%", sp(11f), Coul.ecranTexte2)
            Spacer(Modifier.width(dp(2f)))
            Icone(iconeBatterie(a.batterie, a.enCharge), sp(15f),
                if (a.batterie < 20 && !a.enCharge) Coul.rouge else Color.White)
        }
    }
}

/** La moitié gauche : comme la page détaillée de l'app Météo (icône, grande température, "C" en exposant). */
@Composable
private fun MeteoActuelle(m: MeteoVille, modifier: Modifier, sp: (Float) -> TextUnit, dp: (Float) -> Dp) {
    val (ico, couleur) = iconeMeteo(m.code)
    Column(
        modifier
            .fillMaxSize()
            .clip(RoundedCornerShape(dp(10f)))
            .background(Coul.ecranCarte)
            .padding(dp(8f)),
        verticalArrangement = Arrangement.Center,
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Icone(ico, sp(30f), couleur)
            Spacer(Modifier.width(dp(6f)))
            Row(verticalAlignment = Alignment.Top) {
                TexteEcran("${m.temp}", sp(44f), Color.White, gras = true)
                TexteEcran("C", sp(16f), Coul.accent, gras = true, modifier = Modifier.padding(top = dp(5f)))
            }
        }
        TexteEcran(descriptionMeteo(m.code), sp(13f), Coul.accent)
        Spacer(Modifier.height(dp(2f)))
        TexteEcran(m.lieu.nom, sp(11f), Coul.ecranTexte2)
    }
}

@Composable
private fun Previsions(m: MeteoVille, modifier: Modifier, sp: (Float) -> TextUnit, dp: (Float) -> Dp) {
    Column(modifier.fillMaxSize(), verticalArrangement = Arrangement.SpaceEvenly) {
        m.jours.take(3).forEachIndexed { i, j ->
            val (ico, couleur) = iconeMeteo(j.code)
            Row(verticalAlignment = Alignment.CenterVertically) {
                TexteEcran(nomJour(i), sp(11f), Coul.ecranTexte2, modifier = Modifier.width(dp(44f)))
                Icone(ico, sp(15f), couleur)
                Spacer(Modifier.width(dp(6f)))
                TexteEcran("${j.min} / ${j.max}", sp(12f), Color.White)
            }
        }
    }
}

@Composable
private fun TexteEcran(
    texte: String,
    taille: TextUnit,
    couleur: Color,
    gras: Boolean = false,
    modifier: Modifier = Modifier,
) {
    Text(
        texte,
        modifier = modifier,
        maxLines = 1,
        style = TextStyle(
            fontFamily = Montserrat,
            fontWeight = if (gras) FontWeight.Bold else FontWeight.Medium,
            fontSize = taille,
            lineHeight = taille * 1.15f,
            color = couleur,
        ),
    )
}

private fun heureActuelle() = SimpleDateFormat("HH:mm", Locale.FRANCE).format(Date())

private fun descriptionPourLecteur(a: Affichage) = when (a) {
    Affichage.Eteint -> "Écran de SilkyOS, éteint"
    Affichage.Recherche -> "Recherche de SilkyOS en cours"
    is Affichage.Allume -> a.meteo?.let {
        "SilkyOS affiche ${it.temp} degrés, ${descriptionMeteo(it.code)}, à ${it.lieu.nom}"
    } ?: "SilkyOS n'a pas encore reçu de météo"
}

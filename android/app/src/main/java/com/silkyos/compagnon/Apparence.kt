package com.silkyos.compagnon

import androidx.compose.material3.ColorScheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.TextUnit

// ---------------------------------------------------------------- Couleurs
// Material You sur noir OLED : fond noir pur, surfaces et accent tirés du fond d'écran
// (appliquer(), au démarrage). Les valeurs ci-dessous servent si le thème n'est pas encore là.
object Coul {
    var boitier  = Color(0xFF000000)   // Fond de l'app : noir pur (pixels éteints sur OLED)
    var surface  = Color(0xFF1B1B1F)   // Groupes de réglages, liste des villes
    var surfaceHaute = Color(0xFF26262B) // Dialogues, champs
    var trait    = Color(0xFF2E2E34)   // Séparateurs
    var cadre    = Color(0xFF1B1B1F)   // Le cadre autour de l'écran
    var texte    = Color(0xFFE6E1E6)
    var texte2   = Color(0xFFC9C4CF)
    var accent   = Color(0xFF0A84FF)
    var surAccent = Color.White        // Texte posé sur l'accent
    val vert     = Color(0xFF30D158)
    var rouge    = Color(0xFFFF6961)

    fun appliquer(cs: ColorScheme) {
        boitier = cs.background; surface = cs.surfaceContainer; surfaceHaute = cs.surfaceContainerHigh
        trait = cs.outlineVariant; cadre = cs.surfaceContainerLow
        texte = cs.onSurface; texte2 = cs.onSurfaceVariant
        accent = cs.primary; surAccent = cs.onPrimary; rouge = cs.error
    }

    // Sur l'écran de SilkyOS : exactement ses couleurs (Theme.cpp, page web)
    val ecran       = Color(0xFF000000)
    val ecranTexte2 = Color(0xFF8E8E93)
    val ecranCarte  = Color(0xFF1C1C1E)
}

// ---------------------------------------------------------------- Polices
// Montserrat : la police de SilkyOS (LVGL). Réservée à la réplique de l'écran et aux grands chiffres.
val Montserrat = FontFamily(
    Font(R.font.montserrat_medium, FontWeight.Medium),
    Font(R.font.montserrat_bold, FontWeight.Bold),
)

// Material Symbols Rounded, version pleine : les mêmes icônes que sur SilkyOS (Icones.h)
private val Symboles = FontFamily(Font(R.font.silky_symboles))

object Ico {
    const val SOLEIL = 0xE81A;  const val ECLAIRCIE = 0xF172; const val NUAGE = 0xE2BD
    const val BROUILLARD = 0xE818; const val PLUIE = 0xF176; const val NEIGE = 0xE2CD
    const val ORAGE = 0xEBDB;   const val BRUINE = 0xE3EA;  const val GOUTTE = 0xE798
    const val VENT = 0xEFD8;    const val PARAPLUIE = 0xF1AD
    const val BT = 0xE1A7;      const val BT_RECHERCHE = 0xE1AA; const val BT_OFF = 0xE1A9
    const val BAT_PLEINE = 0xE1A4; const val BAT_5 = 0xEBD4; const val BAT_3 = 0xEBDD
    const val BAT_1 = 0xEBD9;   const val BAT_CHARGE = 0xE1A3
    const val SYNC = 0xE627;    const val OK = 0xE86C;      const val ERREUR = 0xE000
    const val HORLOGE = 0xE192; const val LIEN_COUPE = 0xE16F
    const val AJOUTER = 0xE145; const val FERMER = 0xE14C;  const val CHERCHER = 0xE8B6
    const val ETOILE = 0xE838;  const val SUPPRIMER = 0xE872; const val MENU = 0xE5D4
}

@Composable
fun Icone(code: Int, taille: TextUnit, couleur: Color, modifier: Modifier = Modifier) {
    Text(
        String(Character.toChars(code)),
        modifier = modifier,
        style = TextStyle(fontFamily = Symboles, fontSize = taille, lineHeight = taille, color = couleur),
    )
}

/** Icône et couleur d'un code météo WMO : la même table que iconeMeteo() dans Icones.h. */
fun iconeMeteo(c: Int): Pair<Int, Color> = when {
    c == 0  -> Ico.SOLEIL to Color(0xFFFFD60A)
    c <= 2  -> Ico.ECLAIRCIE to Color(0xFFFFD60A)
    c == 3  -> Ico.NUAGE to Color(0xFFAEAEB2)
    c <= 48 -> Ico.BROUILLARD to Color(0xFFAEAEB2)
    c <= 57 -> Ico.BRUINE to Color(0xFF64D2FF)
    c <= 67 -> Ico.PLUIE to Color(0xFF0A84FF)
    c <= 77 -> Ico.NEIGE to Color.White
    c <= 82 -> Ico.PLUIE to Color(0xFF0A84FF)
    c <= 86 -> Ico.NEIGE to Color.White
    else    -> Ico.ORAGE to Color(0xFFBF5AF2)
}

/** Même texte que meteoDescription() côté firmware. */
fun descriptionMeteo(c: Int): String = when {
    c == 0  -> "Ciel degage"
    c <= 2  -> "Peu nuageux"
    c == 3  -> "Couvert"
    c <= 48 -> "Brouillard"
    c <= 57 -> "Bruine"
    c <= 67 -> "Pluie"
    c <= 77 -> "Neige"
    c <= 82 -> "Averses"
    c <= 86 -> "Averses de neige"
    else    -> "Orage"
}

fun iconeBatterie(pourcent: Int, enCharge: Boolean): Int = when {
    enCharge       -> Ico.BAT_CHARGE
    pourcent >= 80 -> Ico.BAT_PLEINE
    pourcent >= 50 -> Ico.BAT_5
    pourcent >= 25 -> Ico.BAT_3
    else           -> Ico.BAT_1
}

private val JOURS = arrayOf("Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam.")

/** "Auj.", "Demain", puis le nom du jour, comme l'app Météo de SilkyOS. */
fun nomJour(i: Int): String = when (i) {
    0 -> "Auj."
    1 -> "Demain"
    else -> {
        val c = java.util.Calendar.getInstance()
        c.add(java.util.Calendar.DAY_OF_YEAR, i)
        JOURS[c.get(java.util.Calendar.DAY_OF_WEEK) - 1]
    }
}

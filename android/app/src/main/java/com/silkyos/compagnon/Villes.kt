package com.silkyos.compagnon

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay

/**
 * Les villes de SilkyOS, dans son ordre (la première est la principale : AOD, 1re carte),
 * avec la météo de la dernière synchro. Chaque changement passe par une synchro.
 */
@Composable
fun Villes(
    villes: List<Lieu>,
    meteo: List<MeteoVille>,
    quandMs: Long,
    occupe: Boolean,
    commande: (String) -> Unit,
) {
    var ajout by remember { mutableStateOf(false) }

    Row(verticalAlignment = Alignment.Bottom) {
        Titre("Villes", Modifier.weight(1f))
        if (quandMs > 0 && meteo.isNotEmpty()) Text("Météo " + quand(quandMs), color = Coul.texte2, fontSize = 13.sp)
    }
    Spacer(Modifier.height(12.dp))

    Groupe {
        villes.forEachIndexed { i, lieu ->
            if (i > 0) Trait()
            CarteVille(
                lieu = lieu,
                meteo = meteo.firstOrNull { it.lieu.nom.equals(lieu.nom, ignoreCase = true) },
                principale = i == 0,
                plusieurs = villes.size > 1,
                occupe = occupe,
                enTete = { commande(Protocole.villePrincipale(lieu.nom)) },
                retirer = { commande(Protocole.retirerVille(lieu.nom)) },
            )
        }

        if (villes.size < Protocole.VILLES_MAX) {
            if (villes.isNotEmpty()) Trait()
            Row(
                Modifier
                    .fillMaxWidth()
                    .clickable(enabled = !occupe) { ajout = true }
                    .padding(horizontal = 16.dp, vertical = 16.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                val couleur = if (occupe) Coul.texte2 else Coul.accent
                Icone(Ico.AJOUTER, 22.sp, couleur)
                Spacer(Modifier.width(12.dp))
                Column(Modifier.weight(1f)) {
                    Text("Ajouter une ville", color = couleur, fontSize = 16.sp, fontWeight = FontWeight.Medium)
                    if (villes.isEmpty()) {
                        Text("Sans ville, SilkyOS reçoit la météo de ta position", color = Coul.texte2, fontSize = 13.sp)
                    }
                }
                Text("${villes.size} / ${Protocole.VILLES_MAX}", color = Coul.texte2, fontSize = 13.sp)
            }
        }
    }

    if (ajout) {
        AjoutVille(
            dejaLa = villes.map { it.nom.lowercase() }.toSet(),
            fermer = { ajout = false },
            choisir = { lieu ->
                ajout = false
                commande(Protocole.ajouterVille(lieu))
            },
        )
    }
}

@Composable
private fun CarteVille(
    lieu: Lieu,
    meteo: MeteoVille?,
    principale: Boolean,
    plusieurs: Boolean,
    occupe: Boolean,
    enTete: () -> Unit,
    retirer: () -> Unit,
) {
    var menu by remember { mutableStateOf(false) }

    Column(Modifier.padding(start = 16.dp, top = 12.dp, bottom = 16.dp, end = 4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            if (meteo != null) {
                val (ico, couleur) = iconeMeteo(meteo.code)
                Icone(ico, 26.sp, couleur)
                Spacer(Modifier.width(12.dp))
            }
            Column(Modifier.weight(1f)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        lieu.nom, color = Coul.texte, fontSize = 16.sp, fontWeight = FontWeight.Medium,
                        maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f, fill = false),
                    )
                    if (principale && plusieurs) {
                        Spacer(Modifier.width(6.dp))
                        Icone(Ico.ETOILE, 14.sp, Color(0xFFFFD60A))
                    }
                }
                Text(
                    if (meteo != null) "${descriptionMeteo(meteo.code)}, vent ${meteo.vent} km/h"
                    else "Météo à la prochaine synchro",
                    color = Coul.texte2, fontSize = 13.sp,
                )
            }
            if (meteo != null) {
                Text(
                    "${meteo.temp}°",
                    fontFamily = Montserrat, fontWeight = FontWeight.Bold, fontSize = 28.sp, color = Coul.texte,
                )
            }
            Box {
                IconButton(onClick = { menu = true }, enabled = !occupe) {
                    Icone(Ico.MENU, 22.sp, if (occupe) Coul.trait else Coul.texte2)
                }
                DropdownMenu(
                    expanded = menu,
                    onDismissRequest = { menu = false },
                    containerColor = Coul.surfaceHaute,
                ) {
                    if (!principale) {
                        DropdownMenuItem(
                            text = { Text("Ville principale", color = Coul.texte) },
                            leadingIcon = { Icone(Ico.ETOILE, 20.sp, Color(0xFFFFD60A)) },
                            onClick = { menu = false; enTete() },
                        )
                    }
                    DropdownMenuItem(
                        text = { Text("Retirer de SilkyOS", color = Coul.rouge) },
                        leadingIcon = { Icone(Ico.SUPPRIMER, 20.sp, Coul.rouge) },
                        onClick = { menu = false; retirer() },
                    )
                }
            }
        }

        if (meteo != null && meteo.jours.isNotEmpty()) {
            Spacer(Modifier.height(10.dp))
            Row(Modifier.fillMaxWidth().padding(end = 12.dp)) {
                meteo.jours.take(3).forEachIndexed { k, j ->
                    val (icoJ, couleurJ) = iconeMeteo(j.code)
                    Column(Modifier.weight(1f)) {
                        Text(nomJour(k), color = Coul.texte2, fontSize = 13.sp)
                        Spacer(Modifier.height(4.dp))
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icone(icoJ, 18.sp, couleurJ)
                            Spacer(Modifier.width(6.dp))
                            Text("${j.min}° ${j.max}°", color = Coul.texte, fontSize = 14.sp,
                                fontFamily = Montserrat, fontWeight = FontWeight.Medium)
                        }
                        if (j.pluie > 0) {
                            Spacer(Modifier.height(2.dp))
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Icone(Ico.GOUTTE, 12.sp, Color(0xFF64D2FF))
                                Spacer(Modifier.width(3.dp))
                                Text("${j.pluie} %", color = Coul.texte2, fontSize = 12.sp)
                            }
                        }
                    }
                }
            }
        }
    }
}

/** Recherche d'une ville par son nom (géocodage Open-Meteo), au fil de la frappe. */
@Composable
private fun AjoutVille(dejaLa: Set<String>, fermer: () -> Unit, choisir: (Lieu) -> Unit) {
    var texte by remember { mutableStateOf("") }
    var resultats by remember { mutableStateOf<List<VilleTrouvee>>(emptyList()) }
    var enCours by remember { mutableStateOf(false) }
    var erreur by remember { mutableStateOf<String?>(null) }
    val focus = remember { FocusRequester() }
    val clavier = LocalSoftwareKeyboardController.current

    LaunchedEffect(Unit) { focus.requestFocus() }

    // On attend une petite pause dans la frappe avant d'interroger le serveur
    LaunchedEffect(texte) {
        erreur = null
        if (texte.trim().length < 2) {
            resultats = emptyList()
            enCours = false
            return@LaunchedEffect
        }
        delay(350)
        enCours = true
        runCatching { Meteo.chercherVilles(texte) }
            .onSuccess { resultats = it }
            .onFailure { resultats = emptyList(); erreur = "Recherche impossible : vérifie la connexion Internet" }
        enCours = false
    }

    AlertDialog(
        onDismissRequest = fermer,
        containerColor = Coul.surfaceHaute,
        title = { Text("Ajouter une ville", color = Coul.texte) },
        text = {
            Column {
                OutlinedTextField(
                    value = texte,
                    onValueChange = { texte = it },
                    singleLine = true,
                    placeholder = { Text("Nom de la ville", color = Coul.texte2) },
                    leadingIcon = { Icone(Ico.CHERCHER, 22.sp, Coul.texte2) },
                    trailingIcon = {
                        if (enCours) CircularProgressIndicator(Modifier.size(18.dp), color = Coul.accent, strokeWidth = 2.dp)
                        else if (texte.isNotEmpty()) IconButton(onClick = { texte = "" }) { Icone(Ico.FERMER, 20.sp, Coul.texte2) }
                    },
                    keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Words, imeAction = ImeAction.Search),
                    keyboardActions = KeyboardActions(onSearch = { clavier?.hide() }),
                    shape = RoundedCornerShape(14.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedTextColor = Coul.texte, unfocusedTextColor = Coul.texte,
                        focusedBorderColor = Coul.accent, unfocusedBorderColor = Coul.trait,
                        cursorColor = Coul.accent,
                    ),
                    modifier = Modifier.fillMaxWidth().focusRequester(focus),
                )
                Spacer(Modifier.height(8.dp))

                val message = when {
                    erreur != null -> erreur
                    texte.trim().length >= 2 && !enCours && resultats.isEmpty() -> "Aucune ville trouvée"
                    else -> null
                }
                if (message != null) {
                    Text(message, color = Coul.texte2, fontSize = 14.sp, modifier = Modifier.padding(4.dp))
                }

                Column(Modifier.heightIn(max = 320.dp).verticalScroll(rememberScrollState())) {
                    resultats.forEach { r ->
                        val present = r.lieu.nom.lowercase() in dejaLa
                        Column(
                            Modifier
                                .fillMaxWidth()
                                .clickable(enabled = !present) { choisir(r.lieu) }
                                .padding(horizontal = 4.dp, vertical = 10.dp),
                        ) {
                            Text(
                                r.lieu.nom, fontSize = 16.sp, fontWeight = FontWeight.Medium,
                                color = if (present) Coul.texte2 else Coul.texte,
                            )
                            Text(
                                if (present) "Déjà sur SilkyOS" else r.region,
                                color = Coul.texte2, fontSize = 13.sp,
                            )
                        }
                        Box(Modifier.fillMaxWidth().height(1.dp).background(Coul.trait))
                    }
                }
            }
        },
        confirmButton = {},
        dismissButton = { TextButton(onClick = fermer) { Text("Annuler", color = Coul.texte) } },
    )
}

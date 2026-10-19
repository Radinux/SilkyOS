#include <Arduino.h>
#include "../App.h"
#include "../Bluetooth.h"
#include "../Clock.h"
#include "../Icones.h"
#include "../Meteo.h"
#include "../Network.h"
#include "../Theme.h"
#include "../Ui.h"
#include "../Widgets.h"

static const char *jours[] = { "Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam." };

static uint8_t villeChoisie = 0;          // Ville ouverte en grand (gardée au retour sur la grille)
static char    titreDetail[32];           // Titre de la page détaillée (doit survivre à l'ouverture)

// ---------- Outils communs ----------
// "il y a 12 min" ou "il y a 3 h"
static void texteAge(char *dest, size_t taille, uint32_t majMillis) {
  uint32_t min = (millis() - majMillis) / 60000;
  if (min < 60) snprintf(dest, taille, "il y a %lu min", (unsigned long)min);
  else          snprintf(dest, taille, "il y a %lu h",   (unsigned long)(min / 60));
}

// Les noms trop longs pour une mini-carte sont coupés : "Pont-a-Mousson" -> "Pont-a-Mo."
static void nomCourt(char *dest, size_t taille, const char *nom, size_t max) {
  strlcpy(dest, nom, taille);
  if (strlen(dest) > max && max + 2 <= taille) {
    dest[max - 1] = '.';
    dest[max]     = '\0';
  }
}

// =====================================================================
//  Page détaillée d'une ville
// =====================================================================
static lv_obj_t   *dIcone, *dTemp, *dDesc, *dDetails, *dPrevi, *dSource;
static lv_timer_t *timerDetail = nullptr;
static uint32_t    derniereMajDetail = UINT32_MAX;

static void majDetail(lv_timer_t *) {
  Meteo m;
  bool ok = meteoGetVille(villeChoisie, &m);

  // Source et âge : toujours à jour (l'âge change chaque minute)
  if (ok) {
    char age[24];
    texteAge(age, sizeof(age), m.majMillis);
    lv_label_set_text_fmt(dSource, "Source : %s\n%s",
                          m.source == SOURCE_TELEPHONE ? "telephone" : "WiFi", age);
  } else {
    lv_label_set_text(dSource, netIsConnected() ? "Telechargement..." : "Pas encore de donnees");
  }

  if (!ok) {
    if (derniereMajDetail != 0) {                  // On efface une seule fois
      lv_label_set_text(dIcone, "");
      lv_label_set_text(dTemp, "--");
      lv_label_set_text(dDesc, "");
      lv_label_set_text(dDetails, "");
      lv_label_set_text(dPrevi, "-");
      derniereMajDetail = 0;
    }
    return;
  }
  if (m.majMillis == derniereMajDetail) return;   // Rien de neuf depuis le dernier affichage
  derniereMajDetail = m.majMillis;

  // --- Temps actuel ---
  const char *ico;
  uint32_t couleurIcone;
  iconeMeteo(m.code, &ico, &couleurIcone);
  lv_label_set_text(dIcone, ico);
  lv_obj_set_style_text_color(dIcone, lv_color_hex(couleurIcone), 0);

  lv_label_set_text_fmt(dTemp, "%d", m.temp);
  lv_label_set_text(dDesc, meteoDescription(m.code));
  lv_label_set_text_fmt(dDetails, "Humidite %u %%   Pluie %u %%\nVent %d km/h   UV %u",
                        m.humidite, m.pluie, m.vent, m.uv);

  // --- Prévisions : 3 jours en WiFi, seulement aujourd'hui par le téléphone ---
  struct tm t;
  bool heure = clockGet(&t);
  uint8_t nb = m.nbJours ? min(m.nbJours, (uint8_t)3) : 1;
  char texte[160] = "";
  for (uint8_t i = 0; i < nb; i++) {
    const char *nom = (i == 0) ? "Auj." : (i == 1) ? "Demain"
                    : (heure ? jours[(t.tm_wday + 2) % 7] : "J+2");
    char ligne[48];
    snprintf(ligne, sizeof(ligne), "%s%s   %d / %d C   %u %%", i ? "\n" : "",
             nom, m.tmin[i], m.tmax[i], m.pluieJour[i]);
    strlcat(texte, ligne, sizeof(texte));
  }
  if (nb < 3) strlcat(texte, "\n(demain : en WiFi)", sizeof(texte));
  lv_label_set_text(dPrevi, texte);
}

static void detailCreate(lv_obj_t *contenu) {
  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);

  // --- Gauche : la météo actuelle ---
  lv_obj_t *heros = creerCarte(gauche);
  lv_obj_set_flex_align(heros, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(heros, 2, 0);

  dIcone = lv_label_create(heros);
  lv_label_set_text(dIcone, "");
  lv_obj_set_style_text_font(dIcone, &silky_icones_32, 0);

  // La température en grand, avec le "C" en petit et en haut, façon exposant
  lv_obj_t *rangeeTemp = creerRangeeVide(heros);
  lv_obj_set_style_pad_column(rangeeTemp, 2, 0);
  lv_obj_set_flex_align(rangeeTemp, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  dTemp = lv_label_create(rangeeTemp);
  lv_label_set_text(dTemp, "--");
  lv_obj_set_style_text_font(dTemp, &lv_font_montserrat_48, 0);
  lv_obj_set_style_text_color(dTemp, lv_color_hex(COUL_TEXTE), 0);

  lv_obj_t *unite = lv_label_create(rangeeTemp);
  lv_label_set_text(unite, "C");
  lv_obj_set_style_text_font(unite, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(unite, lv_color_hex(COUL_ACCENT), 0);

  dDesc = lv_label_create(heros);
  lv_obj_set_style_text_color(dDesc, lv_color_hex(COUL_ACCENT), 0);

  dDetails = lv_label_create(heros);
  lv_obj_set_style_text_font(dDetails, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(dDetails, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_text_align(dDetails, LV_TEXT_ALIGN_CENTER, 0);

  // --- Droite : prévisions et source ---
  dPrevi = creerInfo(droite, "Previsions (min / max, pluie)");
  lv_obj_set_style_text_font(dPrevi, &lv_font_montserrat_12, 0);

  dSource = lv_label_create(droite);
  lv_obj_set_width(dSource, lv_pct(100));
  lv_obj_set_style_text_font(dSource, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(dSource, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_text_align(dSource, LV_TEXT_ALIGN_CENTER, 0);

  derniereMajDetail = UINT32_MAX;                 // Force le premier affichage
  majDetail(nullptr);
  timerDetail = lv_timer_create(majDetail, 1000, nullptr);
}

static void detailExit() {
  if (timerDetail) { lv_timer_delete(timerDetail); timerDetail = nullptr; }
}

// =====================================================================
//  Page principale : une mini-carte par ville
// =====================================================================
struct Mini {
  lv_obj_t *carte, *icone, *temp;
  uint32_t  maj;                                  // majMillis déjà affiché (0 = pas de données)
};

static Mini        minis[METEO_MAX_VILLES];
static uint8_t     nbAffichees = 0;
static lv_obj_t   *labelEtat, *icoBt;
static lv_timer_t *timerMeteo    = nullptr;
static uint32_t    messageJusqua = 0;             // Message du bouton gardé jusqu'à ce moment

static void arreterTimer() {
  if (timerMeteo) { lv_timer_delete(timerMeteo); timerMeteo = nullptr; }
}

static void majGrille(lv_timer_t *) {
  uint8_t n = meteoNbVilles();
  if (n != nbAffichees) {                         // Ville ajoutée ou retirée depuis la page web
    uiRecharger();
    return;
  }

  bool wifi = netIsConnected();
  bool bt   = btConnecte();
  lv_obj_set_hidden(icoBt, !bt);

  // --- Les mini-cartes : redessinées seulement quand leurs données changent ---
  bool     aucune      = true;
  uint32_t plusRecente = 0;
  for (uint8_t i = 0; i < n; i++) {
    Meteo m;
    bool ok = meteoGetVille(i, &m);
    if (ok && (aucune || (int32_t)(m.majMillis - plusRecente) > 0)) {
      plusRecente = m.majMillis;
      aucune      = false;
    }

    uint32_t maj = ok ? m.majMillis : 0;
    if (maj == minis[i].maj) continue;
    minis[i].maj = maj;

    if (ok) {
      const char *ico;
      uint32_t couleur;
      iconeMeteo(m.code, &ico, &couleur);
      lv_label_set_text(minis[i].icone, ico);
      lv_obj_set_style_text_color(minis[i].icone, lv_color_hex(couleur), 0);
      lv_label_set_text_fmt(minis[i].temp, "%d C", m.temp);
    } else {
      lv_label_set_text(minis[i].icone, "");
      lv_label_set_text(minis[i].temp, "--");
    }
  }

  // --- Ligne d'état ---
  if ((int32_t)(millis() - messageJusqua) < 0) return;   // Le message du bouton reste affiché

  if (n == 0) {
    if (wifi)    lv_label_set_text_fmt(labelEtat, "Ajoute des villes sur\nhttp://%s", netGetIP().c_str());
    else if (bt) lv_label_set_text(labelEtat, "Telephone connecte :\nactualise Breezy");
    else         lv_label_set_text(labelEtat, "Ajoute des villes sur\nla page web (WiFi)");
  } else if (!aucune) {
    char age[24];
    texteAge(age, sizeof(age), plusRecente);
    lv_label_set_text_fmt(labelEtat, "Mis a jour %s", age);
  } else if (wifi) {
    lv_label_set_text(labelEtat, "Telechargement...");
  } else if (bt) {
    lv_label_set_text(labelEtat, "Telephone connecte :\nactualise Breezy");
  } else {
    lv_label_set_text(labelEtat, "En attente du WiFi\nou du telephone");
  }
}

static void actualiserCb(lv_event_t *) {
  messageJusqua = millis() + 3000;
  if (netIsConnected()) {
    meteoDemanderMaj();                           // La tâche réseau s'en chargera
    lv_label_set_text(labelEtat, "Actualisation...");
  } else if (btConnecte()) {
    // En Bluetooth, c'est le téléphone qui décide quand il envoie la météo
    lv_label_set_text(labelEtat, "Sans WiFi : actualise\nBreezy sur le telephone");
  } else {
    lv_label_set_text(labelEtat, "Ni WiFi ni telephone");
  }
}

static void carteCb(lv_event_t *e) {
  villeChoisie = (uint8_t)(uintptr_t)lv_event_get_user_data(e);

  Meteo m;
  meteoGetVille(villeChoisie, &m);
  strlcpy(titreDetail, m.ville[0] ? m.ville : "Meteo", sizeof(titreDetail));

  arreterTimer();                                 // La grille va disparaître : son timer aussi
  uiOuvrirPage(titreDetail, detailCreate, detailExit);
}

static lv_obj_t *creerMini(lv_obj_t *parent, uint8_t i, int32_t largeur) {
  Meteo m;
  meteoGetVille(i, &m);

  lv_obj_t *carte = lv_button_create(parent);
  lv_obj_set_size(carte, largeur, LV_SIZE_CONTENT);
  themeCarte(carte);
  lv_obj_set_style_pad_all(carte, 6, 0);
  lv_obj_set_style_pad_row(carte, 0, 0);
  lv_obj_set_flex_flow(carte, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(carte, LV_OBJ_FLAG_SCROLL_ON_FOCUS);   // La page suit le focus de l'encodeur

  char nom[16];
  nomCourt(nom, sizeof(nom), m.ville, 10);
  lv_obj_t *labelNom = lv_label_create(carte);
  lv_label_set_text(labelNom, nom);
  lv_obj_set_style_text_font(labelNom, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(labelNom, lv_color_hex(i == 0 ? COUL_ACCENT : COUL_TEXTE_2), 0);

  minis[i].icone = lv_label_create(carte);
  lv_label_set_text(minis[i].icone, "");
  lv_obj_set_style_text_font(minis[i].icone, &silky_icones_32, 0);

  minis[i].temp = lv_label_create(carte);
  lv_label_set_text(minis[i].temp, "--");
  lv_obj_set_style_text_font(minis[i].temp, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(minis[i].temp, lv_color_hex(COUL_TEXTE), 0);

  minis[i].carte = carte;
  minis[i].maj   = UINT32_MAX;                    // Force le premier affichage
  lv_obj_add_event_cb(carte, carteCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  return carte;
}

void meteoCreate(lv_obj_t *contenu) {
  arreterTimer();                                 // Rechargement de l'écran : l'ancien timer s'arrête
  nbAffichees = meteoNbVilles();

  if (nbAffichees == 0) {
    lv_obj_t *info = creerInfo(contenu, "Aucune ville");
    lv_label_set_text(info, "En WiFi : ajoute jusqu'a 6 villes sur la page web.\n"
                            "En Bluetooth : la ville de Breezy arrive toute seule.");
    lv_obj_set_style_text_font(info, &lv_font_montserrat_12, 0);
  } else {
    // Grille : 2 colonnes en portrait, 3 en paysage
    lv_obj_t *grille = lv_obj_create(contenu);
    lv_obj_set_size(grille, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(grille, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grille, 0, 0);
    lv_obj_set_style_pad_all(grille, 0, 0);
    lv_obj_set_style_pad_row(grille, 6, 0);
    lv_obj_set_style_pad_column(grille, 6, 0);
    lv_obj_set_scrollable(grille, false);
    lv_obj_set_flex_flow(grille, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grille, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    int32_t largeur = uiPaysage() ? lv_pct(31) : lv_pct(47);
    for (uint8_t i = 0; i < nbAffichees; i++) creerMini(grille, i, largeur);
  }

  // --- Actualisation, Bluetooth, état ---
  lv_obj_t *rangee = creerRangeeVide(contenu);
  creerBoutonAction(rangee, LV_SYMBOL_REFRESH, COUL_ACCENT, actualiserCb);

  icoBt = lv_label_create(rangee);
  lv_label_set_text(icoBt, ICO_BLUETOOTH);
  lv_obj_set_style_text_font(icoBt, &silky_icones_20, 0);
  lv_obj_set_style_text_color(icoBt, lv_color_hex(0x0A84FF), 0);   // Bleu Bluetooth
  lv_obj_set_hidden(icoBt, true);

  labelEtat = lv_label_create(contenu);
  lv_obj_set_width(labelEtat, lv_pct(100));
  lv_obj_set_style_text_font(labelEtat, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(labelEtat, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);

  // Retour d'une page détaillée : le focus revient sur la carte qu'on avait ouverte
  if (villeChoisie < nbAffichees) lv_group_focus_obj(minis[villeChoisie].carte);

  messageJusqua = millis();
  majGrille(nullptr);
  timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
}

void meteoExit() {
  arreterTimer();
}

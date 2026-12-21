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

// Label sur une seule ligne, qui se termine par "..." s'il n'a pas la place
static void uneLigne(lv_obj_t *l, const lv_font_t *police) {
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_height(l, lv_font_get_line_height(police));
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
}

// =====================================================================
//  Page détaillée d'une ville
// =====================================================================
static const uint8_t NB_PREVIS = 3;
static lv_obj_t   *dIcone, *dTemp, *dDesc, *dSource;
static lv_obj_t   *dHum, *dPluie, *dVent, *dUv;                 // Grille 2 x 2 des détails
static lv_obj_t   *pRangee[NB_PREVIS], *pJour[NB_PREVIS], *pTemps[NB_PREVIS], *pPluie[NB_PREVIS];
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
      lv_obj_t *vals[] = { dHum, dPluie, dVent, dUv };
      for (lv_obj_t *v : vals) lv_label_set_text(v, "-");
      for (uint8_t i = 0; i < NB_PREVIS; i++) lv_obj_set_hidden(pRangee[i], i > 0);
      lv_label_set_text(pJour[0], "Pas de donnees");
      lv_label_set_text(pTemps[0], "");
      lv_label_set_text(pPluie[0], "");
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
  lv_label_set_text_fmt(dHum,   "%u %%", m.humidite);
  lv_label_set_text_fmt(dPluie, "%u %%", m.pluie);
  lv_label_set_text_fmt(dVent,  "%d km/h", m.vent);
  lv_label_set_text_fmt(dUv,    "%u", m.uv);

  // --- Prévisions : un tableau "jour | min / max | pluie" ---
  struct tm t;
  bool heure = clockGet(&t);
  uint8_t nb = m.nbJours ? min(m.nbJours, NB_PREVIS) : 1;
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_set_hidden(pRangee[i], i >= nb);
    if (i >= nb) continue;
    const char *nom = (i == 0) ? "Auj." : (i == 1) ? "Demain"
                    : (heure ? jours[(t.tm_wday + 2) % 7] : "J+2");
    lv_label_set_text(pJour[i], nom);
    lv_label_set_text_fmt(pTemps[i], "%d / %d C", m.tmin[i], m.tmax[i]);
    lv_label_set_text_fmt(pPluie[i], "%u %%", m.pluieJour[i]);
  }
}

// Une case de la grille des détails : libellé en petit, valeur dessous ; renvoie la valeur
static lv_obj_t *creerDetail(lv_obj_t *grille, const char *libelle) {
  lv_obj_t *c = lv_obj_create(grille);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(50), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *l = lv_label_create(c);
  lv_label_set_text(l, libelle);
  lv_obj_set_style_text_font(l, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_t *v = lv_label_create(c);
  lv_label_set_text(v, "-");
  lv_obj_set_style_text_color(v, lv_color_hex(COUL_TEXTE), 0);
  return v;
}

static void detailCreate(lv_obj_t *contenu) {
  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);

  // --- Gauche : la météo actuelle ---
  lv_obj_t *heros = creerCadran(gauche);         // Directement sur le noir
  lv_obj_set_style_pad_row(heros, uiPx(2), 0);

  lv_obj_t *nomVille = lv_label_create(heros);
  lv_label_set_text(nomVille, titreDetail);
  lv_obj_set_width(nomVille, lv_pct(100));
  lv_obj_set_style_text_align(nomVille, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(nomVille, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(nomVille, lv_font_get_line_height(uiGabarit().titre));
  lv_obj_set_style_text_font(nomVille, uiGabarit().titre, 0);
  lv_obj_set_style_text_color(nomVille, lv_color_hex(COUL_TEXTE), 0);

  dIcone = lv_label_create(heros);
  lv_label_set_text(dIcone, "");
  lv_obj_set_style_text_font(dIcone, uiGabarit().iconeGrande, 0);

  // La température en grand, avec le "C" en petit et en haut, façon exposant
  lv_obj_t *rangeeTemp = creerRangeeVide(heros);
  lv_obj_set_style_pad_column(rangeeTemp, uiPx(2), 0);
  lv_obj_set_flex_align(rangeeTemp, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  dTemp = lv_label_create(rangeeTemp);
  lv_label_set_text(dTemp, "--");
  lv_obj_set_style_text_font(dTemp, uiGabarit().geante, 0);
  lv_obj_set_style_text_color(dTemp, lv_color_hex(COUL_TEXTE), 0);

  lv_obj_t *unite = lv_label_create(rangeeTemp);
  lv_label_set_text(unite, "C");
  lv_obj_set_style_text_font(unite, uiGabarit().titre, 0);
  lv_obj_set_style_text_color(unite, lv_color_hex(COUL_ACCENT), 0);

  dDesc = lv_label_create(heros);
  lv_obj_set_style_text_color(dDesc, lv_color_hex(COUL_ACCENT), 0);

  // Détails : grille 2 x 2, toujours dans la largeur de la carte
  lv_obj_t *carteDetails = creerCarte(gauche);
  lv_obj_t *grille = lv_obj_create(carteDetails);
  lv_obj_remove_style_all(grille);
  lv_obj_set_size(grille, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(grille, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_row(grille, uiPx(6), 0);
  dHum   = creerDetail(grille, "Humidite");
  dPluie = creerDetail(grille, "Pluie");
  dVent  = creerDetail(grille, "Vent");
  dUv    = creerDetail(grille, "UV");

  // --- Droite : prévisions et source ---
  lv_obj_t *previs = creerCarte(droite);
  lv_obj_set_style_pad_row(previs, uiPx(4), 0);
  lv_obj_t *titrePrevis = lv_label_create(previs);
  lv_label_set_text(titrePrevis, "Previsions");
  lv_obj_set_style_text_color(titrePrevis, lv_color_hex(COUL_TEXTE_2), 0);

  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    // "Demain ....... 5 / 8 C    45 %" : le jour prend la place restante
    lv_obj_t *rg = lv_obj_create(previs);
    lv_obj_remove_style_all(rg);
    lv_obj_set_size(rg, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(rg, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(rg, uiPx(6), 0);
    pRangee[i] = rg;

    pJour[i] = lv_label_create(rg);
    lv_obj_set_flex_grow(pJour[i], 1);
    lv_obj_set_width(pJour[i], 1);
    uneLigne(pJour[i], uiGabarit().mini);
    lv_obj_set_style_text_color(pJour[i], lv_color_hex(COUL_TEXTE), 0);

    pTemps[i] = lv_label_create(rg);
    lv_obj_set_style_text_font(pTemps[i], uiGabarit().mini, 0);
    lv_obj_set_style_text_color(pTemps[i], lv_color_hex(COUL_TEXTE), 0);

    pPluie[i] = lv_label_create(rg);
    lv_obj_set_width(pPluie[i], uiPx(32));          // Colonne alignée, même pour "100 %"
    lv_obj_set_style_text_font(pPluie[i], uiGabarit().mini, 0);
    lv_obj_set_style_text_color(pPluie[i], lv_color_hex(COUL_ACCENT), 0);
    lv_obj_set_style_text_align(pPluie[i], LV_TEXT_ALIGN_RIGHT, 0);
  }

  dSource = lv_label_create(droite);
  lv_obj_set_width(dSource, lv_pct(100));
  lv_obj_set_style_text_font(dSource, uiGabarit().mini, 0);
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
static lv_obj_t   *labelEtat;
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
    else if (bt) lv_label_set_text(labelEtat, "Telephone connecte :\nsynchro en cours...");
    else         lv_label_set_text(labelEtat, "Ajoute des villes sur\nla page web (WiFi)");
  } else if (!aucune) {
    char age[24];
    texteAge(age, sizeof(age), plusRecente);
    lv_label_set_text_fmt(labelEtat, "Mis a jour %s", age);
  } else if (wifi) {
    lv_label_set_text(labelEtat, "Telechargement...");
  } else if (bt) {
    lv_label_set_text(labelEtat, "Telephone connecte :\nsynchro en cours...");
  } else {
    lv_label_set_text(labelEtat, "En attente du WiFi\nou du telephone");
  }
}

static void actualiserCb(lv_event_t *) {
  messageJusqua = millis() + 3000;
  if (netIsConnected()) {
    meteoDemanderMaj();                           // La tâche réseau s'en chargera
    lv_label_set_text(labelEtat, "Actualisation...");
  } else {
    // Sans WiFi, c'est l'app Compagnon qui apporte la météo (toutes les 30 min)
    lv_label_set_text(labelEtat, "Sans WiFi : synchro\npar le telephone");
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
  lv_obj_set_style_pad_all(carte, uiPx(6), 0);
  lv_obj_set_style_pad_row(carte, 0, 0);
  lv_obj_set_flex_flow(carte, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(carte, LV_OBJ_FLAG_SCROLL_ON_FOCUS);   // La page suit le focus de l'encodeur

  lv_obj_t *labelNom = lv_label_create(carte);
  lv_label_set_text(labelNom, m.ville);
  lv_obj_set_width(labelNom, lv_pct(100));
  lv_obj_set_style_text_align(labelNom, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(labelNom, uiGabarit().mini);           // Trop long pour la carte : "Pont-a-Mou..."
  lv_obj_set_style_text_color(labelNom, lv_color_hex(i == 0 ? COUL_ACCENT : COUL_TEXTE_2), 0);

  minis[i].icone = lv_label_create(carte);
  lv_label_set_text(minis[i].icone, "");
  lv_obj_set_style_text_font(minis[i].icone, uiGabarit().iconeGrande, 0);

  minis[i].temp = lv_label_create(carte);
  lv_label_set_text(minis[i].temp, "--");
  lv_obj_set_style_text_font(minis[i].temp, uiGabarit().titre, 0);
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
                            "Sinon, l'app Compagnon envoie la meteo de ta position.");
    lv_obj_set_style_text_font(info, uiGabarit().mini, 0);
  } else {
    // Grille de mini-cartes
    lv_obj_t *grille = lv_obj_create(contenu);
    lv_obj_set_size(grille, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(grille, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grille, 0, 0);
    lv_obj_set_style_pad_all(grille, 0, 0);
    lv_obj_set_style_pad_row(grille, uiPx(6), 0);
    lv_obj_set_style_pad_column(grille, uiPx(6), 0);

    if (uiPaysage()) {
      // Paysage : toutes les villes sur une seule rangée, qui défile de côté avec le focus.
      // Elles se partagent la largeur, sans descendre sous ~3 cartes visibles.
      lv_obj_set_flex_flow(grille, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(grille, LV_FLEX_ALIGN_START,
                            LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
      lv_obj_set_scroll_dir(grille, LV_DIR_HOR);
      lv_obj_set_scrollbar_mode(grille, LV_SCROLLBAR_MODE_OFF);
      for (uint8_t i = 0; i < nbAffichees; i++) {
        lv_obj_t *c = creerMini(grille, i, 1);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_style_min_width(c, uiPx(88), 0);
      }
    } else {
      // Portrait : 2 colonnes, mais une ville seule prend toute la largeur
      lv_obj_set_scrollable(grille, false);
      lv_obj_set_flex_flow(grille, LV_FLEX_FLOW_ROW_WRAP);
      lv_obj_set_flex_align(grille, LV_FLEX_ALIGN_CENTER,
                            LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
      int32_t largeur = nbAffichees == 1 ? lv_pct(100) : lv_pct(48);
      for (uint8_t i = 0; i < nbAffichees; i++) creerMini(grille, i, largeur);
    }
  }

  // --- Actualisation, Bluetooth, état ---
  lv_obj_t *rangee = creerRangeeVide(contenu);
  lv_obj_t *btnMaj = creerBoutonAction(rangee, LV_SYMBOL_REFRESH, COUL_ACCENT, actualiserCb);


  if (uiPaysage()) {
    // Paysage : bouton, Bluetooth et état sur la même ligne, pour tenir en hauteur
    lv_obj_set_flex_grow(btnMaj, 0);
    lv_obj_set_width(btnMaj, uiPx(64));
    labelEtat = lv_label_create(rangee);
    lv_obj_set_width(labelEtat, 1);
    lv_obj_set_flex_grow(labelEtat, 1);
    lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_LEFT, 0);
  } else {
    labelEtat = lv_label_create(contenu);
    lv_obj_set_width(labelEtat, lv_pct(100));
    lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_obj_set_style_text_font(labelEtat, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelEtat, lv_color_hex(COUL_TEXTE_2), 0);

  // Retour d'une page détaillée : le focus revient sur la carte qu'on avait ouverte
  if (villeChoisie < nbAffichees) lv_group_focus_obj(minis[villeChoisie].carte);

  messageJusqua = millis();
  majGrille(nullptr);
  timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
}

void meteoExit() {
  arreterTimer();
}

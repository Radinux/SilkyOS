#include <Arduino.h>
#include "../Langue.h"
#include "../App.h"
#include "../Bluetooth.h"
#include "../Clock.h"
#include "../Icones.h"
#include "../Meteo.h"
#include "../Network.h"
#include "../Theme.h"
#include "../Ui.h"
#include "../Widgets.h"

// =====================================================================
//  Météo, en couleurs : chaque ville est teintée par son temps (soleil
//  jaune, pluie bleue, orage violet...) et chaque température par sa
//  valeur (du bleu glacé au rouge). Même structure dans les deux sens
//  d'écran : une carte vedette, et la liste des villes à côté (paysage)
//  ou dessous (portrait), qui défile dans son propre cadre.
// =====================================================================
static const char *jours[]   = { "Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam." };
static const char *joursEn[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

static uint8_t villeChoisie = 0;          // Ville en vedette (gardée au retour d'une page détaillée)
static char    titreDetail[32];           // Nom de la ville ouverte (doit survivre à l'ouverture)

// ---------- Couleurs ----------
static const uint32_t COUL_FROID = 0x5AC8FA;   // Min des prévisions
static const uint32_t COUL_CHAUD = 0xFF9F0A;   // Max des prévisions
static const uint32_t COUL_EAU   = 0x64D2FF;

static bool themeClair() { return lv_color_luminance(lv_color_hex(COUL_FOND)) > 128; }

// Couleur vive lisible sur le thème : assombrie sur fond clair (le jaune sur blanc ne se lit pas)
static lv_color_t vif(uint32_t c) {
  lv_color_t col = lv_color_hex(c);
  return themeClair() ? lv_color_mix(col, lv_color_black(), 165) : col;
}

// La couleur c fondue dans celle des cartes : force 0 = carte, 255 = couleur pure
static lv_color_t teinte(uint32_t c, uint8_t force) {
  return lv_color_mix(lv_color_hex(c), lv_color_hex(COUL_CARTE), force);
}

static uint32_t couleurTemp(int t) {
  if (t < 0)  return 0xA5E1FF;    // Gel
  if (t < 10) return 0x5AC8FA;    // Froid
  if (t < 18) return 0x30D158;    // Doux
  if (t < 25) return 0xFFD60A;    // Bon
  if (t < 30) return 0xFF9F0A;    // Chaud
  return 0xFF453A;                // Canicule
}

static uint32_t couleurUv(uint8_t uv) {
  if (uv <= 2)  return 0x30D158;
  if (uv <= 5)  return 0xFFD60A;
  if (uv <= 7)  return 0xFF9F0A;
  if (uv <= 10) return 0xFF453A;
  return 0xBF5AF2;
}

// ---------- Outils communs ----------
// "il y a 12 min" ou "il y a 3 h"
static void texteAge(char *dest, size_t taille, uint32_t majMillis) {
  uint32_t min = (millis() - majMillis) / 60000;
  if (min < 60) snprintf(dest, taille, T("il y a %lu min", "%lu min ago"), (unsigned long)min);
  else          snprintf(dest, taille, T("il y a %lu h", "%lu h ago"),   (unsigned long)(min / 60));
}

static lv_obj_t *etiquette(lv_obj_t *parent, const lv_font_t *police, lv_color_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_label_set_text(l, "");
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, couleur, 0);
  return l;
}

// Label sur une seule ligne, qui se termine par "..." s'il n'a pas la place
static void uneLigne(lv_obj_t *l, const lv_font_t *police) {
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_height(l, lv_font_get_line_height(police));
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
}

// Conteneur flex sans style
static lv_obj_t *boite(lv_obj_t *parent, lv_flex_flow_t sens) {
  lv_obj_t *b = lv_obj_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(b, sens);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(b, false);
  lv_obj_set_clickable(b, false);
  return b;
}

// =====================================================================
//  Page détaillée d'une ville, sur fond noir comme une montre : les trois
//  jours en grandes lignes, puis quatre anneaux (humidité, pluie, vent, UV).
// =====================================================================
static const uint8_t NB_PREVIS = 3;
static lv_obj_t   *dSource;
static lv_obj_t   *pRangee[NB_PREVIS], *pJour[NB_PREVIS], *pIcone[NB_PREVIS], *pMin[NB_PREVIS], *pMax[NB_PREVIS];

struct Jauge { lv_obj_t *arc, *val; int32_t max; };
enum { J_HUM, J_PLUIE, J_VENT, J_UV, NB_JAUGES };
static Jauge       jauges[NB_JAUGES];
static lv_timer_t *timerDetail = nullptr;
static uint32_t    derniereMajDetail = UINT32_MAX;

static void majJauge(Jauge &j, int32_t v, uint32_t couleur) {
  lv_label_set_text_fmt(j.val, "%d", (int)v);
  lv_arc_set_value(j.arc, (int32_t)(constrain(v, 0, j.max) * 1000 / j.max));
  if (couleur) lv_obj_set_style_arc_color(j.arc, vif(couleur), LV_PART_INDICATOR);
}

static void majDetail(lv_timer_t *) {
  Meteo m;
  bool ok = meteoGetVille(villeChoisie, &m);

  // Source et âge : toujours à jour (l'âge change chaque minute)
  if (ok) {
    char age[24];
    texteAge(age, sizeof(age), m.majMillis);
    lv_label_set_text_fmt(dSource, T("Par %s, %s", "From %s, %s"),
                          m.source == SOURCE_TELEPHONE ? T("le téléphone", "phone") : "WiFi", age);
  } else {
    lv_label_set_text(dSource, T("Pas encore de données", "No data yet"));
  }

  if (!ok) {
    if (derniereMajDetail != 0) {                  // On efface une seule fois
      for (uint8_t i = 0; i < NB_PREVIS; i++) lv_obj_set_hidden(pRangee[i], true);
      for (Jauge &j : jauges) { lv_label_set_text(j.val, "-"); lv_arc_set_value(j.arc, 0); }
      derniereMajDetail = 0;
    }
    return;
  }
  if (m.majMillis == derniereMajDetail) return;   // Rien de neuf depuis le dernier affichage
  derniereMajDetail = m.majMillis;

  majJauge(jauges[J_HUM],   m.humidite, 0);
  majJauge(jauges[J_PLUIE], m.pluie,    0);
  majJauge(jauges[J_VENT],  m.vent,     0);
  majJauge(jauges[J_UV],    m.uv,       couleurUv(m.uv));

  struct tm t;
  bool heure = clockGet(&t);
  uint8_t nb = min(m.nbJours, NB_PREVIS);
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_set_hidden(pRangee[i], i >= nb);
    if (i >= nb) continue;
    const char *nom = (i == 0) ? T("Auj.", "Today") : (i == 1) ? T("Dem.", "Tmrw")
                    : (heure ? (langueAnglais() ? joursEn : jours)[(t.tm_wday + 2) % 7] : "J+2");
    lv_label_set_text(pJour[i], nom);

    const char *ico;
    uint32_t ciel;
    iconeMeteo(m.codeJour[i], &ico, &ciel);
    lv_label_set_text(pIcone[i], ico);
    lv_obj_set_style_text_color(pIcone[i], vif(ciel), 0);

    lv_label_set_text_fmt(pMax[i], "%d°", m.tmax[i]);
    lv_obj_set_style_text_color(pMax[i], vif(couleurTemp(m.tmax[i])), 0);
    lv_label_set_text_fmt(pMin[i], "%d°", m.tmin[i]);
  }
}

// Un anneau de mesure : la valeur au centre, l'icône dessous, le libellé sous l'anneau
static void creerJauge(lv_obj_t *parent, Jauge &j, const char *icone, uint32_t couleur,
                       const char *libelle, int32_t max) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *col = boite(parent, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, uiPx(4), 0);

  lv_obj_t *dedans;
  j.arc = creerAnneau(col, uiPx(64), &dedans);
  lv_obj_set_style_arc_width(j.arc, uiPx(5), LV_PART_MAIN);
  lv_obj_set_style_arc_width(j.arc, uiPx(5), LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(j.arc, vif(couleur), LV_PART_INDICATOR);
  lv_obj_set_width(dedans, uiPx(48));
  j.max = max;

  lv_obj_t *ico = etiquette(dedans, g.icone, vif(couleur));
  lv_label_set_text(ico, icone);
  j.val = etiquette(dedans, g.titre, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(j.val, "-");
  lv_obj_set_style_margin_top(j.val, -uiPx(3), 0);

  lv_obj_t *l = etiquette(col, g.mini, lv_color_hex(COUL_TEXTE_2));
  lv_label_set_text(l, libelle);
}

static void detailCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  lv_obj_set_flex_flow(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(contenu, uiPx(14), 0);
  lv_obj_set_style_pad_hor(contenu, uiPx(g.paysage ? 24 : 10), 0);

  // --- Les trois jours : "Dem.   [nuage]        8°  7°", séparés d'un filet ---
  lv_obj_t *previs = boite(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(previs, lv_pct(100));
  lv_obj_set_style_pad_row(previs, 0, 0);
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_t *rg = boite(previs, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(rg, lv_pct(100));
    lv_obj_set_style_pad_column(rg, uiPx(8), 0);
    lv_obj_set_style_pad_ver(rg, uiPx(7), 0);
    if (i < NB_PREVIS - 1) {
      lv_obj_set_style_border_side(rg, LV_BORDER_SIDE_BOTTOM, 0);
      lv_obj_set_style_border_width(rg, 1, 0);
      lv_obj_set_style_border_color(rg, lv_color_hex(COUL_CARTE_FOCUS), 0);
    }
    pRangee[i] = rg;

    pJour[i] = etiquette(rg, g.texte, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(pJour[i], uiPx(40));
    uneLigne(pJour[i], g.texte);
    pIcone[i] = etiquette(rg, g.icone, lv_color_hex(COUL_TEXTE));
    lv_obj_set_flex_grow(pIcone[i], 1);

    pMax[i] = etiquette(rg, g.titre, lv_color_hex(COUL_TEXTE));
    pMin[i] = etiquette(rg, g.texte, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(pMin[i], uiPx(30));
    lv_obj_set_style_text_align(pMin[i], LV_TEXT_ALIGN_RIGHT, 0);
  }

  // --- Quatre anneaux : 2 x 2 en portrait, sur une ligne en paysage ---
  lv_obj_t *grille = boite(contenu, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_width(grille, lv_pct(100));
  lv_obj_set_flex_align(grille, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(grille, uiPx(12), 0);
  creerJauge(grille, jauges[J_HUM],   ICO_HUMIDITE, COUL_EAU, T("Humidité %", "Humidity %"), 100);
  creerJauge(grille, jauges[J_PLUIE], ICO_PLUIE,    0x0A84FF, T("Pluie %", "Rain %"), 100);
  creerJauge(grille, jauges[J_VENT],  ICO_VENT,     0x40C8E0, "km/h", 80);
  creerJauge(grille, jauges[J_UV],    ICO_SOLEIL,   0x30D158, T("Indice UV", "UV index"), 11);

  dSource = etiquette(contenu, g.mini, lv_color_hex(COUL_TEXTE_2));
  lv_obj_set_width(dSource, lv_pct(100));
  lv_obj_set_style_text_align(dSource, LV_TEXT_ALIGN_CENTER, 0);

  derniereMajDetail = UINT32_MAX;                 // Force le premier affichage
  majDetail(nullptr);
  timerDetail = lv_timer_create(majDetail, 1000, nullptr);
}

static void detailExit() {
  if (timerDetail) { lv_timer_delete(timerDetail); timerDetail = nullptr; }
}

// =====================================================================
//  Page principale : une ville par écran, comme sur une montre. La molette
//  passe d'une ville à l'autre ; un clic ouvre ses détails. Dernière page :
//  actualiser. Pas de carte : tout sur le noir, la température géante,
//  l'icône du ciel en couleur, et les trois jours en colonnes en bas.
// =====================================================================
struct PageVille {
  lv_obj_t *page, *nom, *temp, *icone, *desc, *min, *max, *pluie;
  lv_obj_t *jours, *jour[NB_PREVIS], *jIco[NB_PREVIS], *jTemp[NB_PREVIS];   // Prévisions (portrait)
  uint32_t  maj;                                  // majMillis déjà affiché (0 = pas de données)
};

static PageVille   pages[METEO_MAX_VILLES];
static uint8_t     nbAffichees = 0;
static lv_obj_t   *labelEtat;
static lv_obj_t   *points[METEO_MAX_VILLES + 1];  // Repères de page, à droite
static lv_timer_t *timerMeteo    = nullptr;
static uint32_t    messageJusqua = 0;             // Message du bouton gardé jusqu'à ce moment

static void arreterTimer() {
  if (timerMeteo) { lv_timer_delete(timerMeteo); timerMeteo = nullptr; }
}

static void majPage(PageVille &p, const Meteo *m) {
  const Gabarit &g = uiGabarit();
  if (!m) {
    lv_label_set_text(p.temp, "--");
    lv_label_set_text(p.icone, "");
    lv_label_set_text(p.desc, netIsConnected() ? T("Téléchargement…", "Downloading…") : T("Pas encore de données", "No data yet"));
    lv_label_set_text(p.min, "");
    lv_label_set_text(p.max, "");
    lv_label_set_text(p.pluie, "");
    if (p.jours) lv_obj_set_hidden(p.jours, true);
    return;
  }
  const char *ico;
  uint32_t ciel;
  iconeMeteo(m->code, &ico, &ciel);

  lv_obj_set_style_text_font(p.temp, m->temp <= -10 ? g.chiffresMoyens : g.chiffres, 0);
  lv_label_set_text_fmt(p.temp, "%d°", m->temp);
  lv_label_set_text(p.icone, ico);
  lv_obj_set_style_text_color(p.icone, vif(ciel), 0);
  lv_label_set_text(p.desc, meteoDescription(m->code));
  if (m->nbJours) {
    lv_label_set_text_fmt(p.min, LV_SYMBOL_DOWN " %d°", m->tmin[0]);
    lv_label_set_text_fmt(p.max, LV_SYMBOL_UP " %d°", m->tmax[0]);
    lv_label_set_text_fmt(p.pluie, LV_SYMBOL_TINT " %u%%", m->pluie);
  }

  if (!p.jours) return;
  struct tm t;
  bool heure = clockGet(&t);
  uint8_t nb = min(m->nbJours, NB_PREVIS);
  lv_obj_set_hidden(p.jours, nb == 0);
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_t *col = lv_obj_get_parent(p.jour[i]);
    lv_obj_set_hidden(col, i >= nb);
    if (i >= nb) continue;
    const char *nom = (i == 0) ? T("Auj.", "Today") : (i == 1) ? T("Dem.", "Tmrw")
                    : (heure ? (langueAnglais() ? joursEn : jours)[(t.tm_wday + 2) % 7] : "J+2");
    lv_label_set_text(p.jour[i], nom);
    const char *ic;
    uint32_t c;
    iconeMeteo(m->codeJour[i], &ic, &c);
    lv_label_set_text(p.jIco[i], ic);
    lv_obj_set_style_text_color(p.jIco[i], vif(c), 0);
    lv_label_set_text_fmt(p.jTemp[i], "%d° %d°", m->tmax[i], m->tmin[i]);
  }
}

static void majGrille(lv_timer_t *) {
  uint8_t n = meteoNbVilles();
  if (n != nbAffichees) {                         // Ville ajoutée ou retirée (page web, téléphone)
    uiRecharger();
    return;
  }

  bool wifi = netIsConnected();
  bool bt   = btConnecte();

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
    if (maj == pages[i].maj) continue;            // Redessinée seulement quand ses données changent
    pages[i].maj = maj;
    majPage(pages[i], ok ? &m : nullptr);
  }

  // --- Ligne d'état ---
  if ((int32_t)(millis() - messageJusqua) < 0) return;   // Le message du bouton reste affiché

  if (n == 0) {
    if (wifi)    lv_label_set_text_fmt(labelEtat, T("Ajoute des villes sur\nhttp://%s", "Add cities at\nhttp://%s"), netGetIP().c_str());
    else if (bt) lv_label_set_text(labelEtat, T("Téléphone connecté :\nsynchro en cours…", "Phone connected:\nsyncing…"));
    else         lv_label_set_text(labelEtat, T("Ajoute des villes depuis\nl'app Compagnon ou la page web", "Add cities from the\nCompagnon app or web page"));
  } else if (!aucune) {
    char age[24];
    texteAge(age, sizeof(age), plusRecente);
    lv_label_set_text_fmt(labelEtat, T("Mis à jour %s", "Updated %s"), age);
  } else if (wifi) {
    lv_label_set_text(labelEtat, T("Téléchargement…", "Downloading…"));
  } else if (bt) {
    lv_label_set_text(labelEtat, T("Synchro par le téléphone…", "Syncing via phone…"));
  } else {
    lv_label_set_text(labelEtat, T("En attente du WiFi\nou du téléphone", "Waiting for WiFi\nor phone"));
  }
}

static void actualiserCb(lv_event_t *) {
  messageJusqua = millis() + 3000;
  if (netIsConnected()) {
    meteoDemanderMaj();                           // La tâche réseau s'en chargera
    lv_label_set_text(labelEtat, T("Actualisation…", "Refreshing…"));
  } else if (btConnecte()) {
    btDemanderSynchro();                          // L'app Compagnon télécharge et envoie
    lv_label_set_text(labelEtat, T("Demandé au téléphone…", "Asked the phone…"));
  } else {
    lv_label_set_text(labelEtat, T("Ni WiFi ni téléphone :\npas d'actualisation", "No WiFi or phone:\ncan't refresh"));
  }
}

// Repères de page : celui de la page affichée est allongé et en couleur
static void majPoints(uint8_t actif) {
  for (uint8_t i = 0; i <= nbAffichees; i++) {
    bool a = i == actif;
    lv_obj_set_size(points[i], uiPx(4), uiPx(a ? 14 : 4));
    lv_obj_set_style_bg_color(points[i], lv_color_hex(a ? COUL_ACCENT : COUL_TEXTE_2), 0);
  }
}

static void pageFocusCb(lv_event_t *e) {
  uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  if (i < nbAffichees) villeChoisie = i;
  majPoints(i);
}

static void pageCb(lv_event_t *e) {
  villeChoisie = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  Meteo m;
  meteoGetVille(villeChoisie, &m);
  strlcpy(titreDetail, m.ville[0] ? m.ville : "Météo", sizeof(titreDetail));
  arreterTimer();                                 // La page va disparaître : son timer aussi
  uiOuvrirPage(titreDetail, detailCreate, detailExit);
}

// Une page plein écran, focusable : la molette passe de l'une à l'autre
static lv_obj_t *creerPageVide(lv_obj_t *pager, uint8_t i) {
  lv_obj_t *p = lv_button_create(pager);
  lv_obj_remove_style_all(p);                     // Pas de carte : la page est l'écran même
  lv_obj_set_size(p, lv_pct(100), lv_pct(100));
  lv_obj_set_style_pad_all(p, uiPx(6), 0);
  lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(p, pageFocusCb, LV_EVENT_FOCUSED, (void *)(uintptr_t)i);
  return p;
}

static void creerPageVille(lv_obj_t *pager, uint8_t i) {
  const Gabarit &g = uiGabarit();
  bool pay = g.paysage;
  Meteo m;
  meteoGetVille(i, &m);
  PageVille &v = pages[i];

  v.page = creerPageVide(pager, i);
  lv_obj_set_flex_flow(v.page, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(v.page, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_event_cb(v.page, pageCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

  // Paysage : la température à gauche, le reste en colonne à droite
  lv_obj_t *infos = v.page;
  v.nom = etiquette(v.page, g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_width(v.nom, lv_pct(pay ? 45 : 100));
  lv_obj_set_style_text_align(v.nom, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(v.nom, g.texte);
  lv_label_set_text(v.nom, m.ville);

  v.temp = etiquette(v.page, g.chiffres, lv_color_hex(COUL_TEXTE));
  if (pay) {                                      // Ordre en paysage : température, puis infos
    lv_obj_move_to_index(v.temp, 0);
    infos = boite(v.page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(infos, lv_pct(45));
    lv_obj_set_style_pad_row(infos, uiPx(6), 0);
    lv_obj_set_parent(v.nom, infos);
  }

  lv_obj_t *ciel = boite(infos, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(ciel, uiPx(6), 0);
  v.icone = etiquette(ciel, g.icone, lv_color_hex(COUL_TEXTE));
  v.desc  = etiquette(ciel, g.texte, lv_color_hex(COUL_TEXTE_2));

  lv_obj_t *bas = boite(infos, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(bas, uiPx(12), 0);
  v.min   = etiquette(bas, g.texte, vif(COUL_FROID));
  v.max   = etiquette(bas, g.texte, vif(COUL_CHAUD));
  v.pluie = etiquette(bas, g.texte, vif(COUL_EAU));

  // Portrait : les trois jours en colonnes (jour, icône, max min), sans cadre
  v.jours = nullptr;
  if (!pay) {
    v.jours = boite(v.page, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(v.jours, lv_pct(100));
    lv_obj_set_flex_align(v.jours, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    for (uint8_t j = 0; j < NB_PREVIS; j++) {
      lv_obj_t *col = boite(v.jours, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_style_pad_row(col, uiPx(2), 0);
      v.jour[j]  = etiquette(col, g.mini, lv_color_hex(COUL_TEXTE_2));
      v.jIco[j]  = etiquette(col, g.icone, lv_color_hex(COUL_TEXTE));
      v.jTemp[j] = etiquette(col, g.mini, lv_color_hex(COUL_TEXTE));
    }
  }

  // Le nom de la ville, discret ; l'icône du ciel, grande
  lv_obj_set_style_text_color(v.nom, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_text_font(v.icone, g.iconeGrande, 0);

  v.maj = UINT32_MAX;                             // Force le premier affichage
}

void meteoCreate(lv_obj_t *contenu) {
  arreterTimer();                                 // Rechargement de l'écran : l'ancien timer s'arrête
  nbAffichees = meteoNbVilles();
  const Gabarit &g = uiGabarit();

  if (nbAffichees == 0) {
    lv_obj_t *info = creerInfo(contenu, T("Aucune ville", "No city"));
    lv_label_set_text(info, T("Ajoute jusqu'à 6 villes depuis l'app Compagnon, ou sur la page web en WiFi.",
                              "Add up to 6 cities from the Compagnon app, or on the web page over WiFi."));
    lv_obj_set_style_text_font(info, g.mini, 0);
    lv_obj_t *rangee = creerRangeeVide(contenu);
    creerBoutonAction(rangee, LV_SYMBOL_REFRESH, COUL_ACCENT, actualiserCb);
    labelEtat = etiquette(contenu, g.mini, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(labelEtat, lv_pct(100));
    lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);
    messageJusqua = millis();
    majGrille(nullptr);
    timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
    return;
  }

  // Le contenu devient un "pager" : une page par ville, qui s'aimante au défilement
  lv_obj_t *pager = contenu;
  lv_obj_set_style_pad_all(pager, uiPx(4), 0);
  lv_obj_set_style_pad_right(pager, uiPx(14), 0);   // Place pour les repères de page
  lv_obj_set_style_pad_row(pager, uiPx(8), 0);
  lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
  // Pas d'aimant : Lvgl.cpp prendrait le pager pour la molette du menu (dansRoue)

  for (uint8_t i = 0; i < nbAffichees; i++) creerPageVille(pager, i);

  // Dernière page : actualiser, et l'âge des données
  lv_obj_t *fin = creerPageVide(pager, nbAffichees);
  lv_obj_set_flex_flow(fin, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(fin, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(fin, uiPx(10), 0);
  lv_obj_add_event_cb(fin, actualiserCb, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *rond = lv_obj_create(fin);
  lv_obj_remove_style_all(rond);
  lv_obj_set_size(rond, uiPx(64), uiPx(64));
  lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rond, lv_color_hex(COUL_CONTENEUR), 0);
  lv_obj_remove_flag(rond, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *ico = etiquette(rond, g.titre, lv_color_hex(COUL_SUR_CONTENEUR));
  lv_label_set_text(ico, LV_SYMBOL_REFRESH);
  lv_obj_center(ico);
  lv_obj_t *act = etiquette(fin, g.texte, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(act, T("Actualiser", "Refresh"));
  labelEtat = etiquette(fin, g.mini, lv_color_hex(COUL_TEXTE_2));
  lv_obj_set_width(labelEtat, lv_pct(100));
  lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);

  // Repères de page, fixes sur le bord droit
  lv_obj_t *ecran = lv_obj_get_parent(contenu);
  lv_obj_t *colonne = boite(ecran, LV_FLEX_FLOW_COLUMN);
  lv_obj_add_flag(colonne, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_style_pad_row(colonne, uiPx(4), 0);
  for (uint8_t i = 0; i <= nbAffichees; i++) {
    points[i] = lv_obj_create(colonne);
    lv_obj_remove_style_all(points[i]);
    lv_obj_set_style_radius(points[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(points[i], LV_OPA_COVER, 0);
  }
  lv_obj_align(colonne, LV_ALIGN_RIGHT_MID, -uiPx(4), uiPx(10));

  // Retour d'une page détaillée : on revient sur la ville ouverte
  if (villeChoisie >= nbAffichees) villeChoisie = 0;
  lv_obj_update_layout(ecran);
  lv_obj_scroll_to_view(pages[villeChoisie].page, LV_ANIM_OFF);
  lv_group_focus_obj(pages[villeChoisie].page);
  majPoints(villeChoisie);

  messageJusqua = millis();
  majGrille(nullptr);
  timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
}

void meteoExit() {
  arreterTimer();
}

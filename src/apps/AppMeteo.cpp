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
//  La carte vedette : nom, icône + température en grand, ciel, min / max / pluie.
//  Fond en dégradé, de la couleur du temps vers celle des cartes.
// =====================================================================
struct Vedette {
  lv_obj_t *carte, *nom, *icone, *temp, *unite, *desc, *min, *max, *pluie;
};

static Vedette creerVedette(lv_obj_t *parent) {
  Vedette v;
  const Gabarit &g = uiGabarit();

  v.carte = boite(parent, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(v.carte, lv_pct(100));
  lv_obj_set_style_radius(v.carte, uiPx(12), 0);
  lv_obj_set_style_bg_opa(v.carte, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(v.carte, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_grad_color(v.carte, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_grad_dir(v.carte, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_pad_hor(v.carte, uiPx(8), 0);
  lv_obj_set_style_pad_ver(v.carte, uiPx(6), 0);
  lv_obj_set_style_pad_row(v.carte, 0, 0);

  v.nom = etiquette(v.carte, g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_width(v.nom, lv_pct(100));
  lv_obj_set_style_text_align(v.nom, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(v.nom, g.texte);

  // Icône et température côte à côte, le "C" en petit et en haut, façon exposant
  lv_obj_t *rangee = boite(v.carte, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(rangee, uiPx(4), 0);
  v.icone = etiquette(rangee, g.iconeGrande, lv_color_hex(COUL_TEXTE));
  v.temp  = etiquette(rangee, g.geante, lv_color_hex(COUL_TEXTE));
  v.unite = etiquette(rangee, g.titre, lv_color_hex(COUL_TEXTE_2));
  lv_label_set_text(v.unite, "C");
  lv_obj_set_style_pad_bottom(v.unite, uiPx(16), 0);

  v.desc = etiquette(v.carte, g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_width(v.desc, lv_pct(100));
  lv_obj_set_style_text_align(v.desc, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(v.desc, g.texte);

  // Min, max, pluie : chacun sa couleur
  lv_obj_t *bas = boite(v.carte, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(bas, uiPx(8), 0);
  lv_obj_set_style_pad_top(bas, uiPx(2), 0);
  v.min = etiquette(bas, g.mini, vif(COUL_FROID));
  v.max = etiquette(bas, g.mini, vif(COUL_CHAUD));
  lv_obj_t *pluie = boite(bas, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(pluie, uiPx(1), 0);
  lv_obj_t *goutte = etiquette(pluie, g.mini, vif(COUL_EAU));
  lv_label_set_text(goutte, LV_SYMBOL_TINT);
  v.pluie = etiquette(pluie, g.mini, vif(COUL_EAU));
  return v;
}

static void majVedette(Vedette &v, const char *nom, const Meteo *m) {
  lv_label_set_text(v.nom, nom);
  if (!m) {
    lv_label_set_text(v.icone, "");
    lv_label_set_text(v.temp, "--");
    lv_obj_set_style_text_color(v.temp, lv_color_hex(COUL_TEXTE_2), 0);
    lv_label_set_text(v.desc, netIsConnected() ? T("Telechargement...", "Downloading...") : T("Pas encore de donnees", "No data yet"));
    lv_label_set_text(v.min, "");
    lv_label_set_text(v.max, "");
    lv_label_set_text(v.pluie, "-");
    lv_obj_set_style_bg_color(v.carte, lv_color_hex(COUL_CARTE), 0);
    return;
  }

  const char *ico;
  uint32_t ciel;
  iconeMeteo(m->code, &ico, &ciel);
  lv_label_set_text(v.icone, ico);
  lv_obj_set_style_text_color(v.icone, vif(ciel), 0);
  lv_obj_set_style_bg_color(v.carte, teinte(ciel, 95), 0);    // Haut du dégradé

  // "-12" en géante déborderait de la carte en paysage : un cran plus petit
  bool long3 = m->temp <= -10 || m->temp >= 100;
  lv_obj_set_style_text_font(v.temp, long3 ? uiGabarit().grande : uiGabarit().geante, 0);
  lv_label_set_text_fmt(v.temp, "%d", m->temp);
  lv_obj_set_style_text_color(v.temp, vif(couleurTemp(m->temp)), 0);

  lv_label_set_text(v.desc, meteoDescription(m->code));
  if (m->nbJours) {
    lv_label_set_text_fmt(v.min, LV_SYMBOL_DOWN " %d", m->tmin[0]);
    lv_label_set_text_fmt(v.max, LV_SYMBOL_UP " %d", m->tmax[0]);
  } else {
    lv_label_set_text(v.min, "");
    lv_label_set_text(v.max, "");
  }
  lv_label_set_text_fmt(v.pluie, "%u %%", m->pluie);
}

// =====================================================================
//  Page détaillée d'une ville
// =====================================================================
static const uint8_t NB_PREVIS = 3;
static Vedette     dVedette;
static lv_obj_t   *dSource;
static lv_obj_t   *dHum, *dPluie, *dVent, *dUv, *dUvIco, *dUvCase;
static lv_obj_t   *pRangee[NB_PREVIS], *pJour[NB_PREVIS], *pIcone[NB_PREVIS];
static lv_obj_t   *pMin[NB_PREVIS], *pBarre[NB_PREVIS], *pMax[NB_PREVIS];
static lv_timer_t *timerDetail = nullptr;
static uint32_t    derniereMajDetail = UINT32_MAX;

static void majDetail(lv_timer_t *) {
  Meteo m;
  bool ok = meteoGetVille(villeChoisie, &m);

  // Source et âge : toujours à jour (l'âge change chaque minute)
  if (ok) {
    char age[24];
    texteAge(age, sizeof(age), m.majMillis);
    lv_label_set_text_fmt(dSource, T("Par %s, %s", "From %s, %s"),
                          m.source == SOURCE_TELEPHONE ? T("le telephone", "phone") : "WiFi", age);
  } else {
    lv_label_set_text(dSource, "");
  }

  if (!ok) {
    if (derniereMajDetail != 0) {                  // On efface une seule fois
      majVedette(dVedette, titreDetail, nullptr);
      lv_obj_t *vals[] = { dHum, dPluie, dVent, dUv };
      for (lv_obj_t *v : vals) lv_label_set_text(v, "-");
      for (uint8_t i = 0; i < NB_PREVIS; i++) lv_obj_set_hidden(pRangee[i], true);
      derniereMajDetail = 0;
    }
    return;
  }
  if (m.majMillis == derniereMajDetail) return;   // Rien de neuf depuis le dernier affichage
  derniereMajDetail = m.majMillis;

  majVedette(dVedette, titreDetail, &m);
  lv_label_set_text_fmt(dHum,   "%u %%", m.humidite);
  lv_label_set_text_fmt(dPluie, "%u %%", m.pluie);
  lv_label_set_text_fmt(dVent,  "%d km/h", m.vent);
  lv_label_set_text_fmt(dUv,    "%u", m.uv);
  lv_obj_set_style_text_color(dUvIco, vif(couleurUv(m.uv)), 0);
  lv_obj_set_style_bg_color(dUvCase, teinte(couleurUv(m.uv), 50), 0);

  // --- Prévisions : chaque jour, une barre min → max sur l'échelle des 3 jours ---
  struct tm t;
  bool heure = clockGet(&t);
  uint8_t nb = min(m.nbJours, NB_PREVIS);
  int bas = 100, haut = -100;
  for (uint8_t i = 0; i < nb; i++) {
    bas  = min<int>(bas, m.tmin[i]);
    haut = max<int>(haut, m.tmax[i]);
  }
  if (haut <= bas) haut = bas + 1;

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

    lv_label_set_text_fmt(pMin[i], "%d", m.tmin[i]);
    lv_label_set_text_fmt(pMax[i], "%d", m.tmax[i]);
    lv_bar_set_range(pBarre[i], bas, haut);
    lv_bar_set_value(pBarre[i], m.tmax[i], LV_ANIM_OFF);
    lv_bar_set_start_value(pBarre[i], m.tmin[i], LV_ANIM_OFF);
    lv_obj_set_style_bg_color(pBarre[i], lv_color_hex(couleurTemp(m.tmin[i])), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(pBarre[i], lv_color_hex(couleurTemp(m.tmax[i])), LV_PART_INDICATOR);
  }
}

// Une pastille de détail : icône colorée, valeur, libellé ; renvoie la valeur
static lv_obj_t *creerPastille(lv_obj_t *grille, uint8_t col, uint8_t lig, const char *icone,
                               uint32_t couleur, const char *libelle, lv_obj_t **caseOut = nullptr,
                               lv_obj_t **icoOut = nullptr) {
  lv_obj_t *c = boite(grille, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_grid_cell(c, LV_GRID_ALIGN_STRETCH, col, 1, LV_GRID_ALIGN_STRETCH, lig, 1);
  lv_obj_set_style_radius(c, uiPx(10), 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(c, teinte(couleur, 50), 0);
  lv_obj_set_style_pad_ver(c, uiPx(5), 0);
  lv_obj_set_style_pad_hor(c, uiPx(4), 0);

  lv_obj_t *ico = etiquette(c, uiGabarit().icone, vif(couleur));
  lv_label_set_text(ico, icone);
  lv_obj_t *v = etiquette(c, uiGabarit().texte, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(v, "-");
  lv_obj_t *l = etiquette(c, uiGabarit().mini, lv_color_hex(COUL_TEXTE_2));
  lv_label_set_text(l, libelle);

  if (caseOut) *caseOut = c;
  if (icoOut)  *icoOut  = ico;
  return v;
}

static void detailCreate(lv_obj_t *contenu) {
  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);
  if (uiPaysage()) {
    // Les deux colonnes partent du haut (la page défile librement à l'encodeur)
    lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  }

  // --- Gauche : la vedette, puis les prévisions ---
  dVedette = creerVedette(gauche);

  lv_obj_t *previs = creerCarte(gauche);
  lv_obj_set_style_pad_row(previs, uiPx(4), 0);
  lv_obj_set_style_pad_hor(previs, uiPx(8), 0);
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    // "Dem.  [nuage]  4  ━━━━━━  12"
    lv_obj_t *rg = boite(previs, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(rg, lv_pct(100));
    lv_obj_set_style_pad_column(rg, uiPx(4), 0);
    pRangee[i] = rg;

    pJour[i] = etiquette(rg, uiGabarit().mini, lv_color_hex(COUL_TEXTE));
    lv_obj_set_width(pJour[i], uiPx(30));
    uneLigne(pJour[i], uiGabarit().mini);

    pIcone[i] = etiquette(rg, uiGabarit().icone, lv_color_hex(COUL_TEXTE));

    pMin[i] = etiquette(rg, uiGabarit().mini, vif(COUL_FROID));
    lv_obj_set_width(pMin[i], uiPx(22));
    lv_obj_set_style_text_align(pMin[i], LV_TEXT_ALIGN_RIGHT, 0);

    pBarre[i] = lv_bar_create(rg);
    lv_bar_set_mode(pBarre[i], LV_BAR_MODE_RANGE);
    lv_obj_set_height(pBarre[i], uiPx(5));
    lv_obj_set_width(pBarre[i], 1);
    lv_obj_set_flex_grow(pBarre[i], 1);
    lv_obj_set_style_bg_color(pBarre[i], teinte(COUL_TEXTE_2, 60), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(pBarre[i], LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_anim_duration(pBarre[i], 0, 0);

    pMax[i] = etiquette(rg, uiGabarit().mini, vif(COUL_CHAUD));
    lv_obj_set_width(pMax[i], uiPx(22));
  }

  // --- Droite : les détails en pastilles 2 x 2, et la source ---
  static const int32_t colonnes[] = { LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST };
  static const int32_t lignes[]   = { LV_GRID_CONTENT, LV_GRID_CONTENT, LV_GRID_TEMPLATE_LAST };
  lv_obj_t *grille = lv_obj_create(droite);
  lv_obj_remove_style_all(grille);
  lv_obj_set_size(grille, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_grid_dsc_array(grille, colonnes, lignes);
  lv_obj_set_style_pad_column(grille, uiPx(6), 0);
  lv_obj_set_style_pad_row(grille, uiPx(6), 0);
  lv_obj_set_scrollable(grille, false);

  dHum   = creerPastille(grille, 0, 0, ICO_HUMIDITE, COUL_EAU, T("Humidite", "Humidity"));
  dPluie = creerPastille(grille, 1, 0, ICO_PLUIE,    0x0A84FF, T("Pluie", "Rain"));
  dVent  = creerPastille(grille, 0, 1, ICO_VENT,     0x40C8E0, T("Vent", "Wind"));
  dUv    = creerPastille(grille, 1, 1, ICO_SOLEIL,   0x30D158, "UV", &dUvCase, &dUvIco);

  dSource = etiquette(droite, uiGabarit().mini, lv_color_hex(COUL_TEXTE_2));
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
//  Page principale : la vedette + la liste des villes
// =====================================================================
struct Ligne {
  lv_obj_t *carte, *icone, *temp;
  uint32_t  maj;                                  // majMillis déjà affiché (0 = pas de données)
};

static Ligne       lignes[METEO_MAX_VILLES];
static uint8_t     nbAffichees = 0;
static Vedette     vedette;
static int8_t      vedetteAffichee = -1;          // Ville montrée par la vedette
static uint32_t    vedetteMaj = UINT32_MAX;
static lv_obj_t   *labelEtat;
static lv_timer_t *timerMeteo    = nullptr;
static uint32_t    messageJusqua = 0;             // Message du bouton gardé jusqu'à ce moment

static void arreterTimer() {
  if (timerMeteo) { lv_timer_delete(timerMeteo); timerMeteo = nullptr; }
}

// Teinte une ligne : discrète au repos, plus franche quand elle a le focus
static void teinterLigne(lv_obj_t *carte, uint32_t ciel) {
  lv_obj_set_style_bg_color(carte, teinte(ciel, 40), 0);
  lv_obj_set_style_bg_color(carte, teinte(ciel, 85), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(carte, teinte(ciel, 85), LV_STATE_FOCUS_KEY);
}

static void majVedetteGrille() {
  if (nbAffichees == 0 || vedetteAffichee < 0) return;
  Meteo m;
  bool ok = meteoGetVille(vedetteAffichee, &m);
  uint32_t maj = ok ? m.majMillis : 0;
  if (maj == vedetteMaj) return;
  vedetteMaj = maj;
  majVedette(vedette, m.ville, ok ? &m : nullptr);
}

static void majGrille(lv_timer_t *) {
  uint8_t n = meteoNbVilles();
  if (n != nbAffichees) {                         // Ville ajoutée ou retirée (page web, téléphone)
    uiRecharger();
    return;
  }

  bool wifi = netIsConnected();
  bool bt   = btConnecte();

  // --- Les lignes : redessinées seulement quand leurs données changent ---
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
    if (maj == lignes[i].maj) continue;
    lignes[i].maj = maj;

    if (ok) {
      const char *ico;
      uint32_t ciel;
      iconeMeteo(m.code, &ico, &ciel);
      lv_label_set_text(lignes[i].icone, ico);
      lv_obj_set_style_text_color(lignes[i].icone, vif(ciel), 0);
      lv_label_set_text_fmt(lignes[i].temp, "%d C", m.temp);
      lv_obj_set_style_text_color(lignes[i].temp, vif(couleurTemp(m.temp)), 0);
      teinterLigne(lignes[i].carte, ciel);
    } else {
      lv_label_set_text(lignes[i].icone, "");
      lv_label_set_text(lignes[i].temp, "--");
      lv_obj_set_style_text_color(lignes[i].temp, lv_color_hex(COUL_TEXTE_2), 0);
      teinterLigne(lignes[i].carte, COUL_CARTE);
    }
  }
  majVedetteGrille();

  // --- Ligne d'état ---
  if ((int32_t)(millis() - messageJusqua) < 0) return;   // Le message du bouton reste affiché

  if (n == 0) {
    if (wifi)    lv_label_set_text_fmt(labelEtat, T("Ajoute des villes sur\nhttp://%s", "Add cities at\nhttp://%s"), netGetIP().c_str());
    else if (bt) lv_label_set_text(labelEtat, T("Telephone connecte :\nsynchro en cours...", "Phone connected:\nsyncing..."));
    else         lv_label_set_text(labelEtat, T("Ajoute des villes depuis\nl'app Compagnon ou la page web", "Add cities from the\nCompagnon app or web page"));
  } else if (!aucune) {
    char age[24];
    texteAge(age, sizeof(age), plusRecente);
    lv_label_set_text_fmt(labelEtat, T("Mis a jour %s", "Updated %s"), age);
  } else if (wifi) {
    lv_label_set_text(labelEtat, T("Telechargement...", "Downloading..."));
  } else if (bt) {
    lv_label_set_text(labelEtat, T("Synchro par le telephone...", "Syncing via phone..."));
  } else {
    lv_label_set_text(labelEtat, T("En attente du WiFi\nou du telephone", "Waiting for WiFi\nor phone"));
  }
}

static void actualiserCb(lv_event_t *) {
  messageJusqua = millis() + 3000;
  if (netIsConnected()) {
    meteoDemanderMaj();                           // La tâche réseau s'en chargera
    lv_label_set_text(labelEtat, T("Actualisation...", "Refreshing..."));
  } else {
    // Sans WiFi, c'est l'app Compagnon qui apporte la météo (toutes les 30 min)
    lv_label_set_text(labelEtat, T("Sans WiFi : synchro\npar le telephone", "No WiFi: synced\nby the phone"));
  }
}

// La molette passe sur une ville : la vedette la montre
static void ligneFocusCb(lv_event_t *e) {
  vedetteAffichee = (int8_t)(uintptr_t)lv_event_get_user_data(e);
  vedetteMaj      = UINT32_MAX;
  majVedetteGrille();
}

static void ligneCb(lv_event_t *e) {
  villeChoisie = (uint8_t)(uintptr_t)lv_event_get_user_data(e);

  Meteo m;
  meteoGetVille(villeChoisie, &m);
  strlcpy(titreDetail, m.ville[0] ? m.ville : "Meteo", sizeof(titreDetail));

  arreterTimer();                                 // La grille va disparaître : son timer aussi
  uiOuvrirPage(titreDetail, detailCreate, detailExit);
}

// Une ville de la liste : [icône]  Nom .........  12 C
static void creerLigne(lv_obj_t *liste, uint8_t i) {
  Meteo m;
  meteoGetVille(i, &m);

  lv_obj_t *carte = lv_button_create(liste);
  lv_obj_set_size(carte, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(carte);
  lv_obj_set_style_pad_ver(carte, uiPx(5), 0);
  lv_obj_set_style_pad_right(carte, uiPx(8), 0);
  lv_obj_set_flex_flow(carte, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(carte, uiPx(6), 0);
  lv_obj_add_flag(carte, LV_OBJ_FLAG_SCROLL_ON_FOCUS);   // La liste suit le focus de l'encodeur

  lignes[i].icone = etiquette(carte, uiGabarit().icone, lv_color_hex(COUL_TEXTE));

  lv_obj_t *nom = etiquette(carte, uiGabarit().texte, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(nom, m.ville);
  lv_obj_set_width(nom, 1);
  lv_obj_set_flex_grow(nom, 1);
  uneLigne(nom, uiGabarit().texte);

  lignes[i].temp = etiquette(carte, uiGabarit().titre, lv_color_hex(COUL_TEXTE_2));
  lv_label_set_text(lignes[i].temp, "--");

  lignes[i].carte = carte;
  lignes[i].maj   = UINT32_MAX;                   // Force le premier affichage
  teinterLigne(carte, COUL_CARTE);
  lv_obj_add_event_cb(carte, ligneCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  lv_obj_add_event_cb(carte, ligneFocusCb, LV_EVENT_FOCUSED, (void *)(uintptr_t)i);
}

void meteoCreate(lv_obj_t *contenu) {
  arreterTimer();                                 // Rechargement de l'écran : l'ancien timer s'arrête
  nbAffichees = meteoNbVilles();
  bool pay = uiPaysage();

  if (nbAffichees == 0) {
    lv_obj_t *info = creerInfo(contenu, T("Aucune ville", "No city"));
    lv_label_set_text(info, T("Ajoute jusqu'a 6 villes depuis l'app Compagnon, ou sur la page web en WiFi.",
                              "Add up to 6 cities from the Compagnon app, or on the web page over WiFi."));
    lv_obj_set_style_text_font(info, uiGabarit().mini, 0);
    lv_obj_t *rangee = creerRangeeVide(contenu);
    creerBoutonAction(rangee, LV_SYMBOL_REFRESH, COUL_ACCENT, actualiserCb);
    labelEtat = etiquette(contenu, uiGabarit().mini, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(labelEtat, lv_pct(100));
    lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);
  } else {
    // Toute la hauteur est découpée ici : seule la liste défile, la vedette reste en place
    lv_obj_set_scrollable(contenu, false);
    lv_obj_set_style_pad_bottom(contenu, uiPx(6), 0);

    lv_obj_t *zone = lv_obj_create(contenu);
    lv_obj_remove_style_all(zone);
    lv_obj_set_width(zone, lv_pct(100));
    lv_obj_set_flex_grow(zone, 1);
    lv_obj_set_flex_flow(zone, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_column(zone, uiPx(6), 0);
    lv_obj_set_style_pad_row(zone, uiPx(6), 0);
    lv_obj_set_scrollable(zone, false);

    vedette = creerVedette(zone);
    if (pay) {
      lv_obj_set_size(vedette.carte, lv_pct(46), lv_pct(100));
    }

    lv_obj_t *liste = lv_obj_create(zone);
    lv_obj_remove_style_all(liste);
    if (pay) lv_obj_set_size(liste, 1, lv_pct(100));
    else     lv_obj_set_size(liste, lv_pct(100), 1);
    lv_obj_set_flex_grow(liste, 1);
    lv_obj_set_flex_flow(liste, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(liste, uiPx(5), 0);
    lv_obj_set_scroll_dir(liste, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(liste, LV_SCROLLBAR_MODE_OFF);

    for (uint8_t i = 0; i < nbAffichees; i++) creerLigne(liste, i);

    // En bas de la liste : actualiser, et l'âge des données
    lv_obj_t *btnMaj = creerBoutonAction(liste, langueAnglais() ? LV_SYMBOL_REFRESH "  Refresh" : LV_SYMBOL_REFRESH "  Actualiser", COUL_ACCENT, actualiserCb);
    lv_obj_set_flex_grow(btnMaj, 0);
    lv_obj_set_width(btnMaj, lv_pct(100));
    lv_obj_set_style_pad_ver(btnMaj, uiPx(5), 0);
    lv_obj_set_style_text_font(lv_obj_get_child(btnMaj, 0), uiGabarit().texte, 0);
    lv_obj_add_flag(btnMaj, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    labelEtat = etiquette(liste, uiGabarit().mini, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(labelEtat, lv_pct(100));
    lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);
  }

  // Retour d'une page détaillée : le focus (et la vedette) reviennent sur la ville ouverte
  if (villeChoisie >= nbAffichees) villeChoisie = 0;
  vedetteAffichee = nbAffichees ? villeChoisie : -1;
  vedetteMaj      = UINT32_MAX;
  if (nbAffichees) lv_group_focus_obj(lignes[villeChoisie].carte);

  messageJusqua = millis();
  majGrille(nullptr);
  timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
}

void meteoExit() {
  arreterTimer();
}

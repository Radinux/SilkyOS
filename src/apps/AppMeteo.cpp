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
//  d'écran : la ville vedette en grand, et la liste des villes à côté (paysage)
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
  if (min == 0)     snprintf(dest, taille, "%s", T("à l'instant", "just now"));
  else if (min < 60) snprintf(dest, taille, T("il y a %lu min", "%lu min ago"), (unsigned long)min);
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
//  Page détaillée d'une ville, posée sur le fond comme la page principale :
//  le temps actuel en grand, les 24 prochaines heures en bande horizontale
//  (la molette passe d'heure en heure), puis les trois jours et les mesures
//  du moment en lignes de liste Material (icône dans un rond, valeur à droite).
// =====================================================================
static const uint8_t NB_PREVIS = 3;
static lv_obj_t   *dSource;
static lv_obj_t   *pRangee[NB_PREVIS], *pIcone[NB_PREVIS], *pJour[NB_PREVIS], *pDesc[NB_PREVIS],
                  *pMax[NB_PREVIS], *pMin[NB_PREVIS];

struct Mesure { lv_obj_t *val, *barre; int32_t max; const char *unite; };
enum { J_HUM, J_PLUIE, J_VENT, J_UV, NB_JAUGES };
static Mesure      mesures[NB_JAUGES];
static lv_obj_t   *dIcone, *dTemp, *dDesc, *dMinMax, *dBande;
static lv_obj_t   *hrCol[METEO_HEURES], *hrHeure[METEO_HEURES], *hrIco[METEO_HEURES],
                  *hrTemp[METEO_HEURES], *hrPluie[METEO_HEURES];
static lv_timer_t *timerDetail = nullptr;
static uint32_t    derniereMajDetail = UINT32_MAX;

static void majMesure(Mesure &j, int32_t v, uint32_t couleur) {
  lv_label_set_text_fmt(j.val, "%d%s", (int)v, j.unite);
  lv_bar_set_value(j.barre, constrain(v, 0, j.max) * 100 / j.max, LV_ANIM_OFF);
  if (couleur) lv_obj_set_style_bg_color(j.barre, vif(couleur), LV_PART_INDICATOR);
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
      for (Mesure &j : mesures) { lv_label_set_text(j.val, "-"); lv_bar_set_value(j.barre, 0, LV_ANIM_OFF); }
      derniereMajDetail = 0;
    }
    return;
  }
  if (m.majMillis == derniereMajDetail) return;   // Rien de neuf depuis le dernier affichage
  derniereMajDetail = m.majMillis;

  // --- Le temps actuel ---
  {
    const Gabarit &g = uiGabarit();
    const char *ico;
    uint32_t ciel;
    iconeMeteo(m.code, &ico, &ciel);
    lv_label_set_text(dIcone, ico);
    lv_obj_set_style_text_color(dIcone, vif(ciel), 0);
    lv_obj_set_style_text_font(dTemp, m.temp <= -10 ? g.chiffresPetits : g.chiffresMoyens, 0);
    lv_label_set_text_fmt(dTemp, "%d°", m.temp);
    lv_label_set_text(dDesc, meteoDescription(m.code));
    if (m.nbJours) lv_label_set_text_fmt(dMinMax, LV_SYMBOL_DOWN " %d°   " LV_SYMBOL_UP " %d°", m.tmin[0], m.tmax[0]);
  }

  // --- Heure par heure ---
  lv_obj_set_hidden(dBande, m.nbHeures == 0);
  for (uint8_t k = 0; k < METEO_HEURES; k++) {
    lv_obj_set_hidden(hrCol[k], k >= m.nbHeures);
    if (k >= m.nbHeures) continue;
    if (k == 0) lv_label_set_text(hrHeure[k], T("Maint.", "Now"));
    else        lv_label_set_text_fmt(hrHeure[k], langueAnglais() ? "%u:00" : "%uh", (m.heure0 + k) % 24);
    const char *ico;
    uint32_t ciel;
    iconeMeteo(m.codeH[k], &ico, &ciel);
    lv_label_set_text(hrIco[k], ico);
    lv_obj_set_style_text_color(hrIco[k], vif(ciel), 0);
    lv_label_set_text_fmt(hrTemp[k], "%d°", m.tH[k]);
    if (m.pluieH[k] >= 10) lv_label_set_text_fmt(hrPluie[k], "%u%%", m.pluieH[k]);
    else                   lv_label_set_text(hrPluie[k], "");
  }

  majMesure(mesures[J_HUM],   m.humidite, 0);
  majMesure(mesures[J_PLUIE], m.pluie,    0);
  majMesure(mesures[J_VENT],  m.vent,     0);
  majMesure(mesures[J_UV],    m.uv,       couleurUv(m.uv));

  struct tm t;
  bool heure = clockGet(&t);
  static const char *joursLongs[]   = { "Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi" };
  static const char *joursLongsEn[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  uint8_t nb = min(m.nbJours, NB_PREVIS);
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_set_hidden(pRangee[i], i >= nb);
    if (i >= nb) continue;
    bool court = !uiGabarit().paysage;           // Portrait : la place manque pour les noms longs
    const char *nom = (i == 0) ? (court ? T("Auj.", "Today") : T("Aujourd'hui", "Today"))
                    : (i == 1) ? (court ? T("Demain", "Tmrw") : T("Demain", "Tomorrow"))
                    : (heure ? (court ? (langueAnglais() ? joursEn : jours)
                                      : (langueAnglais() ? joursLongsEn : joursLongs))[(t.tm_wday + 2) % 7] : "J+2");
    lv_label_set_text(pJour[i], nom);
    lv_label_set_text(pDesc[i], meteoDescription(m.codeJour[i]));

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

// Titre de section Material : petit, dans la couleur de l'app
static void titreSection(lv_obj_t *parent, const char *texte) {
  lv_obj_t *l = etiquette(parent, uiGabarit().mini, lv_color_hex(COUL_ACCENT));
  lv_label_set_text(l, texte);
  lv_obj_set_style_pad_left(l, uiPx(6), 0);
  lv_obj_set_style_pad_top(l, uiPx(6), 0);
}

// Sélection Material : pilule tonale quand l'élément a le focus
static void pastilleFocus(lv_obj_t *o) {
  lv_obj_set_style_radius(o, uiPx(18), 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(COUL_CONTENEUR), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_FOCUSED);
  lv_obj_set_style_text_color(o, lv_color_hex(COUL_SUR_CONTENEUR), LV_STATE_FOCUSED);
}

// Rangée de liste : rond + colonne (libellé, dessous) ; rend la colonne
static lv_obj_t *rangeeDetail(lv_obj_t *parent, lv_obj_t **rangee, lv_obj_t **icone) {
  lv_obj_t *rg = lv_button_create(parent);       // Focusable : la molette descend de ligne en ligne
  lv_obj_remove_style_all(rg);
  lv_obj_set_size(rg, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(rg, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(rg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(rg, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  pastilleFocus(rg);
  lv_obj_set_style_pad_column(rg, uiPx(8), 0);
  lv_obj_set_style_pad_hor(rg, uiPx(5), 0);
  lv_obj_set_style_pad_ver(rg, uiPx(4), 0);
  lv_obj_t *rond = lv_obj_create(rg);
  lv_obj_remove_style_all(rond);
  lv_obj_set_size(rond, uiPx(32), uiPx(32));
  lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rond, lv_color_hex(COUL_CARTE), 0);
  *icone = etiquette(rond, uiGabarit().icone, lv_color_hex(COUL_TEXTE));
  lv_obj_center(*icone);
  lv_obj_t *col = boite(rg, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(col, uiPx(3), 0);
  lv_obj_set_flex_grow(col, 1);
  if (rangee) *rangee = rg;
  return col;
}

// Une mesure : libellé et fine barre de progression, valeur à droite
static void creerMesure(lv_obj_t *parent, Mesure &j, const char *icone, uint32_t couleur,
                        const char *libelle, int32_t max, const char *unite) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *ico;
  lv_obj_t *col = rangeeDetail(parent, nullptr, &ico);
  lv_label_set_text(ico, icone);
  lv_obj_set_style_text_color(ico, vif(couleur), 0);
  lv_obj_t *l = etiquette(col, g.texte, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(l, libelle);
  j.barre = lv_bar_create(col);
  lv_obj_remove_style_all(j.barre);
  lv_obj_set_size(j.barre, lv_pct(100), uiPx(4));
  lv_obj_set_style_radius(j.barre, uiPx(2), 0);
  lv_obj_set_style_bg_opa(j.barre, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(j.barre, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_radius(j.barre, uiPx(2), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(j.barre, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(j.barre, vif(couleur), LV_PART_INDICATOR);
  lv_bar_set_range(j.barre, 0, 100);
  j.max   = max;
  j.unite = unite;
  j.val = etiquette(lv_obj_get_parent(col), g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_style_text_align(j.val, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(j.val, "-");
}

// Bande des heures : pilule sur l'heure choisie, seulement en mode édition (après un clic)
static uint8_t  heureChoisie = 0;
static uint32_t ouverture    = 0;                // millis() à l'ouverture de la page

static void montrerHeure(bool edition) {
  for (uint8_t k = 0; k < METEO_HEURES; k++)
    lv_obj_set_style_bg_opa(hrCol[k], edition && k == heureChoisie ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  if (edition) lv_obj_scroll_to_view(hrCol[heureChoisie], LV_ANIM_ON);
}

static void bandeCb(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  lv_group_t *gr = lv_obj_get_group(dBande);
  bool edition = gr && lv_group_get_editing(gr) && lv_group_get_focused(gr) == dBande;
  if (code == LV_EVENT_KEY) {
    uint32_t k = lv_event_get_key(e);
    uint8_t nb = 0;
    while (nb < METEO_HEURES && !lv_obj_has_flag(hrCol[nb], LV_OBJ_FLAG_HIDDEN)) nb++;
    if ((k == LV_KEY_RIGHT || k == LV_KEY_DOWN) && heureChoisie + 1 < nb) heureChoisie++;
    if ((k == LV_KEY_LEFT  || k == LV_KEY_UP)   && heureChoisie > 0)      heureChoisie--;
    montrerHeure(true);
  } else if (code == LV_EVENT_CLICKED) {          // Clic en mode édition : on ressort
    if (edition) lv_group_set_editing(gr, false);
  } else if (code == LV_EVENT_FOCUSED || code == LV_EVENT_DEFOCUSED) {
    // Le clic qui a ouvert la page retombe sur la bande : il ne doit pas y entrer
    if (edition && millis() - ouverture < 600) { lv_group_set_editing(gr, false); return; }
    montrerHeure(code == LV_EVENT_FOCUSED && edition);
  }
}

static void detailCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  lv_obj_set_flex_flow(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(contenu, uiPx(2), 0);
  lv_obj_set_style_pad_hor(contenu, uiPx(g.paysage ? 16 : 6), 0);
  lv_obj_set_style_pad_top(contenu, uiPx(18), 0);
  lv_obj_add_flag(contenu, LV_OBJ_FLAG_USER_3);   // Pas de bouclage : en haut, la molette s'arrête

  // --- Le temps actuel, en grand ---
  lv_obj_t *hero = boite(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(hero, lv_pct(100));
  lv_obj_set_style_pad_row(hero, uiPx(2), 0);
  lv_obj_set_style_pad_ver(hero, uiPx(4), 0);
  lv_obj_t *ciel = boite(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(ciel, uiPx(8), 0);
  dIcone = etiquette(ciel, g.iconeGrande, lv_color_hex(COUL_TEXTE));
  dTemp  = etiquette(ciel, g.chiffresMoyens, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(dTemp, "--");
  dDesc = etiquette(hero, g.texte, lv_color_hex(COUL_TEXTE));
  dMinMax = etiquette(hero, g.mini, lv_color_hex(COUL_TEXTE_2));

  // --- Les 24 prochaines heures : UNE ligne pour la molette ; un clic y entre (mode édition),
  //     la molette passe alors d'heure en heure, un autre clic en ressort ---
  titreSection(contenu, T("Prochaines heures", "Next hours"));
  dBande = lv_obj_create(contenu);
  lv_obj_remove_style_all(dBande);
  lv_group_add_obj(lv_group_get_default(), dBande);
  lv_obj_add_flag(dBande, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_set_style_radius(dBande, uiPx(18), 0);
  lv_obj_set_style_bg_color(dBande, lv_color_hex(COUL_CARTE), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(dBande, LV_OPA_COVER, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(dBande, LV_OPA_TRANSP, LV_STATE_FOCUSED | LV_STATE_EDITED);
  lv_obj_add_event_cb(dBande, bandeCb, LV_EVENT_ALL, nullptr);
  lv_obj_set_size(dBande, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(dBande, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dBande, uiPx(2), 0);
  lv_obj_set_scroll_dir(dBande, LV_DIR_HOR);
  lv_obj_set_scrollbar_mode(dBande, LV_SCROLLBAR_MODE_OFF);
  for (uint8_t k = 0; k < METEO_HEURES; k++) {
    lv_obj_t *c = lv_obj_create(dBande);          // Pas focusable : c'est la bande qui l'est
    lv_obj_remove_style_all(c);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(c, uiPx(42), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_ver(c, uiPx(6), 0);
    lv_obj_set_style_pad_row(c, uiPx(3), 0);
    lv_obj_set_style_radius(c, uiPx(18), 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(COUL_CONTENEUR), 0);
    hrCol[k]   = c;
    hrHeure[k] = etiquette(c, g.mini, lv_color_hex(COUL_TEXTE_2));
    hrIco[k]   = etiquette(c, g.icone, lv_color_hex(COUL_TEXTE));
    hrTemp[k]  = etiquette(c, g.texte, lv_color_hex(COUL_TEXTE));
    hrPluie[k] = etiquette(c, g.mini, vif(COUL_EAU));
    lv_obj_set_hidden(c, true);
  }

  titreSection(contenu, T("Prochains jours", "Next days"));
  for (uint8_t i = 0; i < NB_PREVIS; i++) {
    lv_obj_t *col = rangeeDetail(contenu, &pRangee[i], &pIcone[i]);
    pJour[i] = etiquette(col, g.texte, lv_color_hex(COUL_TEXTE));
    lv_obj_set_width(pJour[i], lv_pct(100));
    uneLigne(pJour[i], g.texte);
    pDesc[i] = etiquette(col, g.mini, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_width(pDesc[i], lv_pct(100));
    uneLigne(pDesc[i], g.mini);
    pMax[i] = etiquette(pRangee[i], g.texte, lv_color_hex(COUL_TEXTE));
    pMin[i] = etiquette(pRangee[i], g.texte, lv_color_hex(COUL_TEXTE_2));
    lv_obj_set_style_min_width(pMin[i], uiPx(24), 0);
    lv_obj_set_style_text_align(pMin[i], LV_TEXT_ALIGN_RIGHT, 0);
  }

  titreSection(contenu, T("En ce moment", "Right now"));
  creerMesure(contenu, mesures[J_HUM],   ICO_HUMIDITE, COUL_EAU, T("Humidité", "Humidity"), 100, "%");
  creerMesure(contenu, mesures[J_PLUIE], ICO_PLUIE,    0x0A84FF, T("Pluie", "Rain"), 100, "%");
  creerMesure(contenu, mesures[J_VENT],  ICO_VENT,     0x40C8E0, T("Vent", "Wind"), 80, " km/h");
  creerMesure(contenu, mesures[J_UV],    ICO_SOLEIL,   0x30D158, T("UV", "UV"), 11, "");

  dSource = etiquette(contenu, g.mini, lv_color_hex(COUL_TEXTE_2));
  lv_obj_set_width(dSource, lv_pct(100));
  lv_obj_set_style_text_align(dSource, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_ver(dSource, uiPx(6), 0);

  derniereMajDetail = UINT32_MAX;                 // Force le premier affichage
  majDetail(nullptr);
  lv_obj_update_layout(contenu);
  heureChoisie = 0;
  ouverture    = millis();
  lv_obj_scroll_to_y(contenu, 0, LV_ANIM_OFF);    // Le temps actuel reste en vue au départ
  timerDetail = lv_timer_create(majDetail, 1000, nullptr);
}

static void detailExit() {
  if (timerDetail) { lv_timer_delete(timerDetail); timerDetail = nullptr; }
}

// =====================================================================
//  Page principale, posée sur le fond (pas de carte) : la ville choisie en
//  grand (icône du ciel, température, temps, min/max/pluie), puis les villes
//  en lignes fines (dessous en portrait, à droite en paysage). La molette
//  passe d'une ligne à l'autre et la vedette suit ; un clic ouvre les
//  détails. Dernière ligne : actualiser.
// =====================================================================
struct LigneVille { lv_obj_t *btn, *rond, *icone, *nom, *sous, *temp; uint32_t maj; };

static LigneVille  lignes[METEO_MAX_VILLES];
static uint8_t     nbAffichees = 0;
static lv_obj_t   *hNom, *hIcone, *hTemp, *hDesc, *hMin, *hMax, *hPluie;   // La vedette
static uint32_t    majVedette = UINT32_MAX;       // majMillis déjà affiché dans la vedette
static lv_obj_t   *ligneMaj, *labelEtat;
static lv_timer_t *timerMeteo    = nullptr;
static uint32_t    messageJusqua = 0;             // Message du bouton gardé jusqu'à ce moment

static void arreterTimer() {
  if (timerMeteo) { lv_timer_delete(timerMeteo); timerMeteo = nullptr; }
}

static void majVedetteVille() {
  const Gabarit &g = uiGabarit();
  Meteo m;
  bool ok = meteoGetVille(villeChoisie, &m);
  lv_label_set_text(hNom, m.ville);
  uint32_t maj = ok ? m.majMillis : 0;
  if (maj == majVedette) return;
  majVedette = maj;
  if (!ok) {
    lv_label_set_text(hTemp, "--");
    lv_label_set_text(hIcone, "");
    lv_label_set_text(hDesc, netIsConnected() ? T("Téléchargement…", "Downloading…") : T("Pas encore de données", "No data yet"));
    lv_label_set_text(hMin, "");
    lv_label_set_text(hMax, "");
    lv_label_set_text(hPluie, "");
    return;
  }
  const char *ico;
  uint32_t ciel;
  iconeMeteo(m.code, &ico, &ciel);
  lv_label_set_text(hIcone, ico);
  lv_obj_set_style_text_color(hIcone, vif(ciel), 0);
  lv_obj_set_style_text_font(hTemp, m.temp <= -10 ? g.chiffresPetits : g.chiffresMoyens, 0);
  lv_label_set_text_fmt(hTemp, "%d°", m.temp);
  lv_label_set_text(hDesc, meteoDescription(m.code));
  if (m.nbJours) {
    lv_label_set_text_fmt(hMin, LV_SYMBOL_DOWN " %d°", m.tmin[0]);
    lv_label_set_text_fmt(hMax, LV_SYMBOL_UP " %d°", m.tmax[0]);
    lv_label_set_text_fmt(hPluie, LV_SYMBOL_TINT " %u%%", m.pluie);
  } else {
    lv_label_set_text(hMin, "");
    lv_label_set_text(hMax, "");
    lv_label_set_text(hPluie, "");
  }
}

static void majLigne(LigneVille &l, const Meteo *m) {
  if (!m) {
    lv_label_set_text(l.icone, "");
    lv_label_set_text(l.temp, "--");
    lv_obj_set_style_text_color(l.temp, lv_color_hex(COUL_TEXTE_2), 0);
    lv_label_set_text(l.sous, T("Pas encore de données", "No data yet"));
    return;
  }
  const char *ico;
  uint32_t ciel;
  iconeMeteo(m->code, &ico, &ciel);
  lv_label_set_text(l.icone, ico);
  lv_obj_set_style_text_color(l.icone, vif(ciel), 0);
  lv_label_set_text_fmt(l.temp, "%d°", m->temp);
  lv_obj_set_style_text_color(l.temp, vif(couleurTemp(m->temp)), 0);
  lv_label_set_text(l.sous, meteoDescription(m->code));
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
    if (maj == lignes[i].maj) continue;           // Redessinée seulement quand ses données changent
    lignes[i].maj = maj;
    majLigne(lignes[i], ok ? &m : nullptr);
  }
  if (n) majVedetteVille();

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
    lv_label_set_text(labelEtat, T("En attente du WiFi ou du téléphone", "Waiting for WiFi or phone"));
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
    lv_label_set_text(labelEtat, T("Ni WiFi ni téléphone : pas d'actualisation", "No WiFi or phone: can't refresh"));
  }
}

// La ligne sélectionnée : une pilule tonale (Material 3), texte « sur conteneur »
static void majSelection(uint8_t actif) {
  for (uint8_t i = 0; i <= nbAffichees; i++) {
    bool a = i == actif;
    lv_obj_t *b = i < nbAffichees ? lignes[i].btn : ligneMaj;
    lv_obj_set_style_bg_opa(b, a ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_t *nom = lv_obj_get_child(lv_obj_get_child(b, 1), 0);
    lv_obj_set_style_text_color(nom, lv_color_hex(a ? COUL_SUR_CONTENEUR : COUL_TEXTE), 0);
  }
}

static void ligneFocusCb(lv_event_t *e) {
  uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  if (i < nbAffichees && i != villeChoisie) {
    villeChoisie = i;
    majVedette   = UINT32_MAX;                    // Autre ville : la vedette se redessine
    majVedetteVille();
  }
  majSelection(i);
}

static void ligneCb(lv_event_t *e) {
  villeChoisie = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  Meteo m;
  meteoGetVille(villeChoisie, &m);
  strlcpy(titreDetail, m.ville[0] ? m.ville : "Météo", sizeof(titreDetail));
  arreterTimer();                                 // La page va disparaître : son timer aussi
  uiOuvrirPage(titreDetail, detailCreate, detailExit);
}

// Une ligne de liste Material : icône dans un rond, nom et texte secondaire, valeur à droite.
// Enfants : 0 rond, 1 colonne (nom, sous-titre), puis ce que l'appelant ajoute.
static lv_obj_t *creerLigne(lv_obj_t *liste, uint8_t i, lv_obj_t **rond, lv_obj_t **icone,
                            lv_obj_t **nom, lv_obj_t **sous) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *b = lv_button_create(liste);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_ver(b, uiPx(5), 0);
  lv_obj_set_style_pad_left(b, uiPx(5), 0);
  lv_obj_set_style_pad_right(b, uiPx(10), 0);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(COUL_CONTENEUR), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(b, uiPx(8), 0);
  lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(b, ligneFocusCb, LV_EVENT_FOCUSED, (void *)(uintptr_t)i);

  *rond = lv_obj_create(b);
  lv_obj_remove_style_all(*rond);
  lv_obj_set_size(*rond, uiPx(32), uiPx(32));
  lv_obj_set_style_radius(*rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(*rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(*rond, lv_color_hex(COUL_CARTE), 0);
  lv_obj_remove_flag(*rond, LV_OBJ_FLAG_CLICKABLE);
  *icone = etiquette(*rond, g.icone, lv_color_hex(COUL_TEXTE));
  lv_obj_center(*icone);

  lv_obj_t *col = boite(b, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_flex_grow(col, 1);
  *nom = etiquette(col, g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_width(*nom, lv_pct(100));
  uneLigne(*nom, g.texte);
  *sous = etiquette(col, g.mini, lv_color_hex(COUL_TEXTE_2));
  lv_obj_set_width(*sous, lv_pct(100));
  uneLigne(*sous, g.mini);
  return b;
}

void meteoCreate(lv_obj_t *contenu) {
  arreterTimer();                                 // Rechargement de l'écran : l'ancien timer s'arrête
  nbAffichees = meteoNbVilles();
  const Gabarit &g = uiGabarit();
  bool pay = g.paysage;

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

  // Le contenu ne défile pas : seule la liste des villes défile
  lv_obj_set_flex_flow(contenu, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(contenu, uiPx(6), 0);
  lv_obj_set_style_pad_row(contenu, uiPx(6), 0);
  lv_obj_set_style_pad_column(contenu, uiPx(10), 0);
  lv_obj_remove_flag(contenu, LV_OBJ_FLAG_SCROLLABLE);

  // --- La vedette ---
  lv_obj_t *hero = boite(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_width(hero, pay ? lv_pct(48) : lv_pct(100));
  if (pay) lv_obj_set_height(hero, lv_pct(100));
  lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(hero, uiPx(2), 0);

  hNom = etiquette(hero, g.texte, lv_color_hex(COUL_TEXTE_2));
  lv_obj_set_width(hNom, lv_pct(100));
  lv_obj_set_style_text_align(hNom, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(hNom, g.texte);

  lv_obj_t *ciel = boite(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(ciel, uiPx(8), 0);
  hIcone = etiquette(ciel, g.iconeGrande, lv_color_hex(COUL_TEXTE));
  hTemp  = etiquette(ciel, g.chiffresMoyens, lv_color_hex(COUL_TEXTE));

  hDesc = etiquette(hero, g.texte, lv_color_hex(COUL_TEXTE));
  lv_obj_set_width(hDesc, lv_pct(100));
  lv_obj_set_style_text_align(hDesc, LV_TEXT_ALIGN_CENTER, 0);
  uneLigne(hDesc, g.texte);

  lv_obj_t *bas = boite(hero, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(bas, uiPx(10), 0);
  hMin   = etiquette(bas, g.mini, vif(COUL_FROID));
  hMax   = etiquette(bas, g.mini, vif(COUL_CHAUD));
  hPluie = etiquette(bas, g.mini, vif(COUL_EAU));

  // --- Les villes en lignes fines, séparées de la vedette par un filet ---
  lv_obj_t *liste = lv_obj_create(contenu);
  lv_obj_remove_style_all(liste);
  lv_obj_set_flex_flow(liste, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(liste, uiPx(2), 0);
  lv_obj_set_scrollbar_mode(liste, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_scroll_dir(liste, LV_DIR_VER);
  lv_obj_set_flex_grow(liste, 1);
  if (pay) lv_obj_set_height(liste, lv_pct(100));
  else     lv_obj_set_width(liste, lv_pct(100));

  for (uint8_t i = 0; i < nbAffichees; i++) {
    Meteo m;
    meteoGetVille(i, &m);
    LigneVille &l = lignes[i];
    l.btn  = creerLigne(liste, i, &l.rond, &l.icone, &l.nom, &l.sous);
    lv_label_set_text(l.nom, m.ville);
    l.temp = etiquette(l.btn, g.titre, lv_color_hex(COUL_TEXTE));
    l.maj  = UINT32_MAX;                          // Force le premier affichage
    lv_obj_add_event_cb(l.btn, ligneCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  }

  // Dernière ligne : actualiser, l'âge des données en texte secondaire
  lv_obj_t *rondMaj, *icoMaj, *nomMaj;
  ligneMaj = creerLigne(liste, nbAffichees, &rondMaj, &icoMaj, &nomMaj, &labelEtat);
  lv_obj_set_style_bg_color(rondMaj, lv_color_hex(COUL_SECONDAIRE), 0);
  lv_label_set_text(icoMaj, LV_SYMBOL_REFRESH);
  lv_obj_set_style_text_font(icoMaj, g.texte, 0);
  lv_obj_set_style_text_color(icoMaj, lv_color_hex(COUL_SUR_SECONDAIRE), 0);
  lv_label_set_text(nomMaj, T("Actualiser", "Refresh"));
  lv_obj_add_event_cb(ligneMaj, actualiserCb, LV_EVENT_CLICKED, nullptr);

  // Retour d'une page détaillée : on revient sur la ville ouverte
  if (villeChoisie >= nbAffichees) villeChoisie = 0;
  majVedette = UINT32_MAX;
  lv_obj_update_layout(contenu);
  lv_group_focus_obj(lignes[villeChoisie].btn);
  lv_obj_scroll_to_view(lignes[villeChoisie].btn, LV_ANIM_OFF);
  majSelection(villeChoisie);

  messageJusqua = millis();
  majGrille(nullptr);
  timerMeteo = lv_timer_create(majGrille, 1000, nullptr);
}

void meteoExit() {
  arreterTimer();
}

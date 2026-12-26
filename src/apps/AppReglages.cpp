#include <Arduino.h>
#include "../App.h"
#include "../Ui.h"
#include "../Lvgl.h"
#include "../Display.h"
#include "../Storage.h"
#include "../Network.h"
#include "../Widgets.h"
#include "../Theme.h"
#include "../Langue.h"

// =====================================================================
//  Réglages : une liste de catégories colorées, chacune ouvre sa page
// =====================================================================
void wifiPageCreate(lv_obj_t *contenu);
void wifiPageExit();
void infosCreate(lv_obj_t *contenu);
void infosExit();
void majPageCreate(lv_obj_t *contenu);
void btPageCreate(lv_obj_t *contenu);
void btPageExit();
void majPageExit();

static lv_obj_t *sliderLumi, *ddTheme, *ddRotation, *ddMenu, *labelReset;
static bool      resetArme = false;
static int8_t    focusRetour = -1;        // Widget à refocaliser après reconstruction de la page
static uint8_t   derniereCategorie = 0;   // Catégorie refocalisée au retour sur la liste
static const int LUMI_PAS = 20;

static void sauver(lv_event_t *) { storageSave(); }

// Interrupteur dans une ligne, lié à un booléen des réglages
static void interCb(lv_event_t *e) {
  *(bool *)lv_event_get_user_data(e) = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
  storageSave();
}

static lv_obj_t *creerInter(lv_obj_t *parent, const char *nom, bool *valeur) {
  lv_obj_t *sw = lv_switch_create(creerLigne(parent, nom));
  lv_obj_set_size(sw, uiPx(40), uiPx(22));
  lv_obj_set_style_bg_color(sw, lv_color_hex(COUL_VERT), LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_state(sw, LV_STATE_CHECKED, *valeur);
  lv_obj_add_event_cb(sw, interCb, LV_EVENT_VALUE_CHANGED, valeur);
  return sw;
}

// ---------- Affichage ----------
static void lumiCb(lv_event_t *) {
  reglages.luminosite = lv_slider_get_value(sliderLumi) * 255 / LUMI_PAS;
  displaySetBrightness(reglages.luminosite);     // Sauvé en sortant de la page
}

static void themeCb(lv_event_t *) {
  reglages.theme = lv_dropdown_get_selected(ddTheme);
  storageSave();
  themeAppliquer(reglages.theme);
  focusRetour = 0;
  uiRecharger();
}

static void rotationCb(lv_event_t *) {
  reglages.rotation = lv_dropdown_get_selected(ddRotation);
  storageSave();
  lvglSetRotation(reglages.rotation);
  focusRetour = 1;
  uiRecharger();
}

static void menuCb(lv_event_t *) {
  reglages.launcher = lv_dropdown_get_selected(ddMenu);
  storageSave();
}

static void pageAffichage(lv_obj_t *c) {
  sliderLumi = creerSlider(c, T("Luminosité", "Brightness"), 1, LUMI_PAS, lumiCb);
  int v = reglages.luminosite * LUMI_PAS / 255;
  sliderSetValeur(sliderLumi, v < 1 ? 1 : v);
  ddTheme    = creerDropdown(c, T("Thème", "Theme"), themeOptions(), themeCb);
  ddRotation = creerDropdown(c, T("Sens", "View"), T("Portrait\nPaysage\nInversé\nPaysage 2",
                                                     "Portrait\nLandsc.\nFlipped\nLandsc. 2"), rotationCb);
  ddMenu     = creerDropdown(c, "Menu", T("Liste\nGrille\nMolette\nCartes", "List\nGrid\nWheel\nCards"), menuCb);
  dropdownSetValeur(ddTheme, reglages.theme);
  dropdownSetValeur(ddRotation, reglages.rotation);
  dropdownSetValeur(ddMenu, reglages.launcher);
  if (focusRetour == 0) lv_group_focus_obj(ddTheme);
  if (focusRetour == 1) lv_group_focus_obj(ddRotation);
  focusRetour = -1;
}

// ---------- Veille ----------
static void veilleCb(lv_event_t *e) {
  reglages.veille = lv_dropdown_get_selected(lv_event_get_target_obj(e));
  storageSave();
}

static void pageVeille(lv_obj_t *c) {
  dropdownSetValeur(creerDropdown(c, T("Délai", "Delay"), uiVeilleOptions(), veilleCb), reglages.veille);
  creerInter(c, T("Horloge en veille", "Always-on clock"), &reglages.aod);
}

// ---------- Connexion : le mode WiFi, puis l'état du réseau ----------
static void wifiCb(lv_event_t *e) {
  reglages.modeWifi = lv_dropdown_get_selected(lv_event_get_target_obj(e));
  storageSave();
  netApply(reglages.modeWifi);
}

static void pageConnexion(lv_obj_t *c) {
  dropdownSetValeur(creerDropdown(c, "WiFi", T("OFF\nAP\nBox\nAuto", "OFF\nAP\nRouter\nAuto"), wifiCb),
                    reglages.modeWifi);
  wifiPageCreate(c);
}

// ---------- Molette ----------
static void pageMolette(lv_obj_t *c) {
  creerInter(c, T("Sens inverse", "Reverse direction"), &reglages.sensEncodeur);
}

// ---------- Langue : une carte par langue, la langue active cochée ----------
static void langueCb(lv_event_t *e) {
  uint8_t l = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  if (l == reglages.langue) return;
  reglages.langue = l;
  storageSave();
  focusRetour = l;
  uiRecharger();                   // La page se refait dans la nouvelle langue
}

static void pageLangue(lv_obj_t *c) {
  static const char *noms[]   = { "Français", "English" };
  static const char *drapeau[] = { "FR", "EN" };
  for (uint8_t i = 0; i < 2; i++) {
    bool active = i == reglages.langue;
    lv_obj_t *btn = lv_button_create(c);
    lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
    themeCarte(btn);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(btn, uiPx(8), 0);

    lv_obj_t *code = lv_label_create(btn);         // Petite pastille "FR" / "EN"
    lv_label_set_text(code, drapeau[i]);
    lv_obj_set_style_text_font(code, uiGabarit().mini, 0);
    lv_obj_set_style_text_color(code, lv_color_hex(active ? COUL_FOND : COUL_TEXTE_2), 0);
    lv_obj_set_style_bg_color(code, lv_color_hex(active ? COUL_ACCENT : COUL_CARTE_FOCUS), 0);
    lv_obj_set_style_bg_opa(code, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(code, uiPx(6), 0);
    lv_obj_set_style_pad_hor(code, uiPx(5), 0);
    lv_obj_set_style_pad_ver(code, uiPx(3), 0);

    lv_obj_t *nom = lv_label_create(btn);
    lv_label_set_text(nom, noms[i]);
    lv_obj_set_style_text_font(nom, uiGabarit().titre, 0);
    lv_obj_set_flex_grow(nom, 1);

    if (active) {
      lv_obj_t *ok = lv_label_create(btn);
      lv_label_set_text(ok, LV_SYMBOL_OK);
      lv_obj_set_style_text_color(ok, lv_color_hex(COUL_ACCENT), 0);
    }
    lv_obj_add_event_cb(btn, langueCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    if (focusRetour == i || (focusRetour < 0 && active)) lv_group_focus_obj(btn);
  }
  focusRetour = -1;
}

// ---------- La liste des catégories ----------
struct Categorie {
  const char *nom, *nomEn, *icone;
  uint32_t    couleur;
  void      (*onCreate)(lv_obj_t *);
  void      (*onExit)();
};

static const Categorie categories[] = {
  { "Affichage",   "Display",  LV_SYMBOL_IMAGE,     0xFF9F0A, pageAffichage, nullptr      },
  { "Veille",      "Sleep",    LV_SYMBOL_EYE_CLOSE, 0x5E5CE6, pageVeille,    nullptr      },
  { "Connexion",   "Network",  LV_SYMBOL_WIFI,      0x0A84FF, pageConnexion, wifiPageExit },
  { "Bluetooth",   "Bluetooth", LV_SYMBOL_BLUETOOTH, 0x3478F6, btPageCreate,  btPageExit   },
  { "Molette",     "Wheel",    LV_SYMBOL_REFRESH,   0xFF375F, pageMolette,   nullptr      },
  { "Langue",      "Language", LV_SYMBOL_KEYBOARD,  0x30D158, pageLangue,    nullptr      },
  { "Mise à jour", "Update",   LV_SYMBOL_DOWNLOAD,  0x64D2FF, majPageCreate, majPageExit  },
  { "Système",     "System",   LV_SYMBOL_SETTINGS,  0x8E8E93, infosCreate,   infosExit    },
};
static const uint8_t NB_CATEGORIES = sizeof(categories) / sizeof(categories[0]);
static lv_obj_t *lignes[NB_CATEGORIES];
static void (*sortiePage)() = nullptr;

// Toutes les pages passent par ici en sortant : on sauve (luminosité...) et on nettoie
static void sortieCategorie() {
  storageSave();
  if (sortiePage) sortiePage();
}

static void categorieCb(lv_event_t *e) {
  derniereCategorie = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  const Categorie &k = categories[derniereCategorie];
  sortiePage = k.onExit;
  uiOuvrirPage(T(k.nom, k.nomEn), k.onCreate, sortieCategorie);
}

// Résumé affiché à droite de certaines catégories
static const char *resume(uint8_t i) {
  static const char *wifi[] = { "OFF", "AP", "Box", "Auto" };
  switch (i) {
    case 2: return reglages.modeWifi < 4 ? wifi[reglages.modeWifi] : "";
    case 5: return langueAnglais() ? "EN" : "FR";
    default: return "";
  }
}

// Double validation : 1er clic arme, 2e clic exécute, quitter le bouton désarme
static void resetCb(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_DEFOCUSED || resetArme == false) {
    resetArme = lv_event_get_code(e) != LV_EVENT_DEFOCUSED;
    lv_label_set_text(labelReset, resetArme ? T("Confirmer ?", "Confirm?")
                                            : T("Réinitialiser", "Reset settings"));
    return;
  }
  resetArme = false;
  storageReset();
  displaySetBrightness(reglages.luminosite);
  lvglSetRotation(reglages.rotation);
  netApply(reglages.modeWifi);
  themeAppliquer(reglages.theme);
  uiRecharger();
}

void reglagesCreate(lv_obj_t *contenu) {
  resetArme = false;
  lv_obj_set_style_pad_row(contenu, uiPx(2), 0);

  for (uint8_t i = 0; i < NB_CATEGORIES; i++) {
    const Categorie &k = categories[i];
    lv_obj_t *btn = lv_button_create(contenu);
    lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
    themeCarte(btn);
    // Comme le menu : sur le noir au repos, une pilule teintée sous la ligne choisie
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    for (lv_state_t st : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {
      lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, st);
      lv_obj_set_style_bg_color(btn, lv_color_mix(lv_color_hex(k.couleur), lv_color_hex(COUL_FOND), 64), st);
      lv_obj_set_style_border_opa(btn, LV_OPA_TRANSP, st);
    }
    lv_obj_set_style_pad_ver(btn, uiPx(5), 0);
    lv_obj_set_style_pad_left(btn, uiPx(5), 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(btn, uiPx(8), 0);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    int32_t cote = uiPx(34);
    lv_obj_t *pastille = lv_obj_create(btn);
    lv_obj_remove_style_all(pastille);
    lv_obj_set_size(pastille, cote, cote);
    lv_obj_set_style_radius(pastille, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pastille, lv_color_hex(k.couleur), 0);
    lv_obj_set_style_bg_opa(pastille, LV_OPA_COVER, 0);
    lv_obj_set_clickable(pastille, false);
    lv_obj_t *ico = lv_label_create(pastille);
    lv_label_set_text(ico, k.icone);
    lv_obj_set_style_text_font(ico, uiGabarit().texte, 0);
    lv_obj_set_style_text_color(ico, lv_color_white(), 0);
    lv_obj_set_style_text_font(ico, uiGabarit().titre, 0);
    lv_obj_center(ico);

    // Nom, et sous lui l'état actuel en petit (comme sur une montre) : jamais coupé en deux
    lv_obj_t *textes = lv_obj_create(btn);
    lv_obj_remove_style_all(textes);
    lv_obj_set_flex_grow(textes, 1);
    lv_obj_set_size(textes, 1, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(textes, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_clickable(textes, false);

    lv_obj_t *nom = lv_label_create(textes);
    lv_label_set_text(nom, T(k.nom, k.nomEn));
    lv_obj_set_width(nom, lv_pct(100));
    lv_label_set_long_mode(nom, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(nom, lv_font_get_line_height(uiGabarit().texte));

    const char *r = resume(i);
    if (r[0]) {
      lv_obj_t *val = lv_label_create(textes);
      lv_label_set_text(val, r);
      lv_obj_set_style_text_font(val, uiGabarit().mini, 0);
      lv_obj_set_style_text_color(val, lv_color_hex(COUL_ACCENT), 0);
    }

    lv_obj_add_event_cb(btn, categorieCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    lignes[i] = btn;
  }

  // Réinitialisation : à part, en rouge
  lv_obj_t *btnReset = lv_button_create(contenu);
  lv_obj_set_size(btnReset, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btnReset);
  lv_obj_set_style_margin_top(btnReset, uiPx(8), 0);
  labelReset = lv_label_create(btnReset);
  lv_label_set_text(labelReset, T("Réinitialiser", "Reset settings"));
  lv_obj_set_style_text_color(labelReset, lv_color_hex(COUL_ROUGE), 0);
  lv_obj_center(labelReset);
  lv_obj_add_event_cb(btnReset, resetCb, LV_EVENT_CLICKED,   nullptr);
  lv_obj_add_event_cb(btnReset, resetCb, LV_EVENT_DEFOCUSED, nullptr);

  lv_group_focus_obj(lignes[derniereCategorie]);
}

void reglagesExit() {
  derniereCategorie = 0;
  storageSave();
}

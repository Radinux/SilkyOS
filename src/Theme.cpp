#include "Langue.h"
#include <string.h>
#include <math.h>
#include <Preferences.h>
#include <src/themes/lv_theme_private.h>   // lv_theme_t : thème enfant (widgets Material 3)
#include "Theme.h"
#include "Storage.h"
#include "Ui.h"

// ---------- Palettes : Material You ----------
// Chaque thème n'est qu'une couleur de départ (la « graine ») : tous les rôles (cartes, textes,
// accent, sélection...) en sont tirés à des tons fixes, comme Material 3 sur Android. Les gris
// gardent une pointe de la teinte : tout l'écran s'accorde à la couleur choisie.
// ⚠️ On ajoute toujours les nouveaux thèmes À LA FIN : le thème sauvegardé est un numéro.
struct Graine { const char *fr, *en; uint32_t rgb; };
static const Graine GRAINES[] = {
  { "Bleu",     "Blue",     0x0A84FF }, { "Orange",  "Orange",  0xFF9F0A },
  { "Menthe",   "Mint",     0x66D4CF }, { "Violet",  "Purple",  0xBF5AF2 },
  { "Rose",     "Pink",     0xFF375F }, { "Rouge",   "Red",     0xFF453A },
  { "Jaune",    "Yellow",   0xFFD60A }, { "Vert",    "Green",   0x30D158 },
  { "Indigo",   "Indigo",   0x5E5CE6 }, { "Cyan",    "Cyan",    0x64D2FF },
  { "Graphite", "Graphite", 0x8E8E93 },
  { "Téléphone", "Phone",   0x0A84FF },   // Graine envoyée par l'app (fond d'écran du téléphone)
};
const uint8_t NB_PALETTES = sizeof(GRAINES) / sizeof(GRAINES[0]);
static const uint8_t THEME_TELEPHONE = 11;
static uint32_t graineTelephone = 0x0A84FF;

// --- Couleurs : sRGB <-> CIELAB. Le ton Material (HCT) est la clarté L* de CIELAB ---
static float lineaire(float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
static float gamma(float c)    { return c <= 0.0031308f ? 12.92f * c : 1.055f * powf(c, 1 / 2.4f) - 0.055f; }
static float fLab(float t)     { return t > 0.008856f ? cbrtf(t) : 7.787f * t + 16 / 116.0f; }
static float fLabInv(float t)  { float t3 = t * t * t; return t3 > 0.008856f ? t3 : (t - 16 / 116.0f) / 7.787f; }

static void versLch(uint32_t rgb, float *L, float *C, float *H) {
  float r = lineaire(((rgb >> 16) & 255) / 255.0f), g = lineaire(((rgb >> 8) & 255) / 255.0f),
        b = lineaire((rgb & 255) / 255.0f);
  float x = (0.4124f * r + 0.3576f * g + 0.1805f * b) / 0.95047f;
  float y =  0.2126f * r + 0.7152f * g + 0.0722f * b;
  float z = (0.0193f * r + 0.1192f * g + 0.9505f * b) / 1.08883f;
  float fx = fLab(x), fy = fLab(y), fz = fLab(z);
  float A = 500 * (fx - fy), B = 200 * (fy - fz);
  *L = 116 * fy - 16;
  *C = sqrtf(A * A + B * B);
  *H = atan2f(B, A);
}

// LCh -> sRGB ; faux si la couleur sort de l'écran (trop saturée pour ce ton)
static bool depuisLch(float L, float C, float H, uint32_t *rgb) {
  float fy = (L + 16) / 116, fx = fy + C * cosf(H) / 500, fz = fy - C * sinf(H) / 200;
  float x = fLabInv(fx) * 0.95047f, y = fLabInv(fy), z = fLabInv(fz) * 1.08883f;
  float c[3] = {  3.2406f * x - 1.5372f * y - 0.4986f * z,
                 -0.9689f * x + 1.8758f * y + 0.0415f * z,
                  0.0557f * x - 0.2040f * y + 1.0570f * z };
  bool dedans = true;
  uint32_t v = 0;
  for (int i = 0; i < 3; i++) {
    if (c[i] < -0.001f || c[i] > 1.001f) dedans = false;
    float g = gamma(c[i] < 0 ? 0 : c[i] > 1 ? 1 : c[i]);
    v = (v << 8) | (uint32_t)(g * 255 + 0.5f);
  }
  *rgb = v;
  return dedans;
}

// Ton (0 noir .. 100 blanc) de la teinte de la graine, saturation plafonnée à `chroma`
// (et à celle de la graine) ; réduite jusqu'à tenir dans les couleurs de l'écran
uint32_t themeTon(uint32_t graine, float ton, float chroma) {
  float L, C, H;
  versLch(graine, &L, &C, &H);
  float c = C < chroma ? C : chroma;
  uint32_t rgb;
  if (depuisLch(ton, c, H, &rgb)) return rgb;
  float bas = 0, haut = c;                 // Dichotomie sur la saturation
  for (int i = 0; i < 10; i++) {
    float m = (bas + haut) / 2;
    if (depuisLch(ton, m, H, &rgb)) bas = m; else haut = m;
  }
  depuisLch(ton, bas, H, &rgb);
  return rgb;
}

// Les tons de Material 3 (thème sombre), fond noir pur pour l'OLED
static Palette generer(uint32_t g) {
  Palette p;
  p.fond          = 0x000000;
  p.carte         = themeTon(g, 11, 6);
  p.carteFocus    = themeTon(g, 22, 8);
  p.texte         = themeTon(g, 93, 4);
  p.texte2        = themeTon(g, 78, 10);
  p.accent        = themeTon(g, 80, 60);
  p.surAccent     = themeTon(g, 20, 60);
  p.conteneur     = themeTon(g, 30, 50);
  p.surConteneur  = themeTon(g, 90, 40);
  p.secondaire    = themeTon(g, 28, 16);
  p.surSecondaire = themeTon(g, 90, 16);
  p.contour       = themeTon(g, 60, 10);
  p.vert          = 0x6DD58C;
  p.rouge         = 0xFFB4AB;              // error (tone 80)
  return p;
}

static uint32_t graineDuTheme(uint8_t i) {
  return i == THEME_TELEPHONE ? graineTelephone : GRAINES[i].rgb;
}

// La palette en service : celle du thème, ou celle de l'app ouverte (Météo en cyan,
// Musique en violet...) : tout l'écran de l'app prend sa teinte
static Palette paletteCourante = generer(GRAINES[0].rgb);
const Palette *paletteActive = &paletteCourante;
static uint8_t paletteIndex  = 0;
static uint32_t accentApp    = 0;

static lv_style_t styleCarte;
static lv_style_t styleCarteFocus;

// Carte sélectionnée (Material 3) : elle prend la couleur de conteneur de l'accent
lv_color_t themeTeinteFocus() { return lv_color_hex(COUL_CONTENEUR); }

// Recolore nos styles et prévient LVGL que les objets qui les utilisent doivent se redessiner
static void majStyles() {
  lv_style_set_bg_color(&styleCarte, lv_color_hex(COUL_CARTE));
  lv_style_set_text_color(&styleCarte, lv_color_hex(COUL_TEXTE));

  // Dimensions : suivent la taille de l'écran (recalculées à chaque rotation)
  lv_style_set_radius(&styleCarte, uiPx(20));           // Grands arrondis, façon Material 3
  lv_style_set_border_width(&styleCarte, 0);
  lv_style_set_pad_hor(&styleCarte, uiPx(10));
  lv_style_set_pad_ver(&styleCarte, uiPx(11));

  // Carte sélectionnée : remplie de la couleur de conteneur (pas d'anneau)
  lv_style_set_bg_color(&styleCarteFocus, themeTeinteFocus());
  lv_style_set_text_color(&styleCarteFocus, lv_color_hex(COUL_SUR_CONTENEUR));

  lv_obj_report_style_change(&styleCarte);
  lv_obj_report_style_change(&styleCarteFocus);
}

void themeInit() {
  // « Carte » : posée sur le fond (transparente) ; sélectionnée, une pilule tonale (styleCarteFocus)
  lv_style_init(&styleCarte);
  lv_style_set_bg_opa(&styleCarte, LV_OPA_TRANSP);
  lv_style_set_bg_grad_dir(&styleCarte, LV_GRAD_DIR_NONE);
  lv_style_set_shadow_width(&styleCarte, 0);
  // Rayon et marges : dans majStyles(), ils dépendent de la taille de l'écran

  lv_style_init(&styleCarteFocus);
  lv_style_set_bg_opa(&styleCarteFocus, LV_OPA_COVER);
  lv_style_set_outline_width(&styleCarteFocus, 0);       // Pas le contour du thème
  lv_style_set_border_width(&styleCarteFocus, 0);

  Preferences p;                                         // Couleur du téléphone, gardée
  if (p.begin("theme", true)) { graineTelephone = p.getUInt("graine", graineTelephone); p.end(); }

  themeAppliquer(reglages.theme);
}


// ---------- Widgets Material 3 : interrupteurs, curseurs, barres ----------
// Un thème enfant du thème LVGL par défaut : il ajoute nos styles à chaque widget créé.
static lv_theme_t themeSilky;
static lv_style_t stSwitch, stSwitchOn, stSwitchKnob, stSwitchKnobOn;
static lv_style_t stSlider, stSliderInd, stSliderKnob;
static bool stylesM3Prets = false;

static void majStylesM3() {
  if (!stylesM3Prets) {
    lv_style_t *tous[] = { &stSwitch, &stSwitchOn, &stSwitchKnob, &stSwitchKnobOn,
                           &stSlider, &stSliderInd, &stSliderKnob };
    for (lv_style_t *st : tous) lv_style_init(st);
    stylesM3Prets = true;
  }
  // Interrupteur : piste cerclée et petit rond au repos ; piste pleine et grand rond allumé
  int32_t h = uiPx(24);
  lv_style_set_width(&stSwitch, uiPx(40));
  lv_style_set_height(&stSwitch, h);
  lv_style_set_radius(&stSwitch, LV_RADIUS_CIRCLE);
  lv_style_set_bg_opa(&stSwitch, LV_OPA_COVER);
  lv_style_set_bg_color(&stSwitch, lv_color_hex(COUL_CARTE_FOCUS));
  lv_style_set_border_width(&stSwitch, uiPx(2));
  lv_style_set_border_color(&stSwitch, lv_color_hex(COUL_CONTOUR));
  lv_style_set_border_opa(&stSwitch, LV_OPA_COVER);
  lv_style_set_bg_color(&stSwitchOn, lv_color_hex(COUL_ACCENT));
  lv_style_set_border_color(&stSwitchOn, lv_color_hex(COUL_ACCENT));
  lv_style_set_bg_color(&stSwitchKnob, lv_color_hex(COUL_CONTOUR));
  lv_style_set_bg_opa(&stSwitchKnob, LV_OPA_COVER);
  lv_style_set_radius(&stSwitchKnob, LV_RADIUS_CIRCLE);
  lv_style_set_pad_all(&stSwitchKnob, -uiPx(6));           // Rond de 12 px au repos
  lv_style_set_bg_color(&stSwitchKnobOn, lv_color_hex(COUL_SUR_ACCENT));
  lv_style_set_pad_all(&stSwitchKnobOn, -uiPx(3));         // 18 px allumé

  // Curseur : piste épaisse, partie active d'accent, poignée en barre verticale
  lv_style_set_height(&stSlider, uiPx(12));
  lv_style_set_radius(&stSlider, LV_RADIUS_CIRCLE);
  lv_style_set_bg_opa(&stSlider, LV_OPA_COVER);
  lv_style_set_bg_color(&stSlider, lv_color_hex(COUL_SECONDAIRE));
  lv_style_set_bg_color(&stSliderInd, lv_color_hex(COUL_ACCENT));
  lv_style_set_radius(&stSliderInd, LV_RADIUS_CIRCLE);
  lv_style_set_bg_color(&stSliderKnob, lv_color_hex(COUL_ACCENT));
  lv_style_set_bg_opa(&stSliderKnob, LV_OPA_COVER);
  lv_style_set_radius(&stSliderKnob, uiPx(2));
  lv_style_set_pad_ver(&stSliderKnob, uiPx(5));
  lv_style_set_pad_hor(&stSliderKnob, -uiPx(4));
  lv_style_set_border_width(&stSliderKnob, uiPx(2));       // Liseré noir : la poignée se détache
  lv_style_set_border_color(&stSliderKnob, lv_color_hex(COUL_CARTE));

  lv_style_t *tous[] = { &stSwitch, &stSwitchOn, &stSwitchKnob, &stSwitchKnobOn,
                         &stSlider, &stSliderInd, &stSliderKnob };
  for (lv_style_t *st : tous) lv_obj_report_style_change(st);
}

static void appliquerM3(lv_theme_t *, lv_obj_t *obj) {
  if (lv_obj_check_type(obj, &lv_switch_class)) {
    lv_obj_add_style(obj, &stSwitch, 0);
    lv_obj_add_style(obj, &stSwitchOn, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_add_style(obj, &stSwitchOn, LV_STATE_CHECKED);
    lv_obj_add_style(obj, &stSwitchKnob, LV_PART_KNOB);
    lv_obj_add_style(obj, &stSwitchKnobOn, LV_PART_KNOB | LV_STATE_CHECKED);
  } else if (lv_obj_check_type(obj, &lv_slider_class)) {
    lv_obj_add_style(obj, &stSlider, 0);
    lv_obj_add_style(obj, &stSliderInd, LV_PART_INDICATOR);
    lv_obj_add_style(obj, &stSliderKnob, LV_PART_KNOB);
  }
}

static void themeM3(lv_theme_t *parent) {
  majStylesM3();
  themeSilky = *parent;
  lv_theme_set_parent(&themeSilky, parent);
  lv_theme_set_apply_cb(&themeSilky, appliquerM3);
}

void themeAppliquer(uint8_t index) {
  if (index >= NB_PALETTES) index = 0;
  paletteIndex    = index;
  paletteCourante = generer(accentApp ? accentApp : graineDuTheme(index));

  majStyles();

  // Thème de base LVGL (sliders, dropdowns, focus...) recoloré
  lv_display_t *disp = lv_display_get_default();
  lv_theme_t *theme = lv_theme_default_init(disp,
      lv_color_hex(COUL_ACCENT),
      lv_color_hex(COUL_VERT),
      true,                            // Mode sombre
      uiGabarit().texte);              // Police par défaut : suit la taille de l'écran
  themeM3(theme);
  lv_display_set_theme(disp, &themeSilky);
}

// Appelée par la tâche Bluetooth : on note seulement, la boucle LVGL applique (themeTick)
static volatile uint32_t graineEnAttente = 0;     // Bit 24 : une graine attend
void themeGraineTelephone(uint32_t graine) { graineEnAttente = (graine & 0xFFFFFF) | 0x1000000; }

void themeTick() {
  uint32_t g = graineEnAttente;
  if (!g) return;
  graineEnAttente = 0;
  g &= 0xFFFFFF;
  if (g == graineTelephone) return;
  graineTelephone = g;
  Preferences p;
  p.begin("theme", false);
  p.putUInt("graine", g);
  p.end();
  Serial.printf("[Theme] Couleur du telephone : %06lX\n", (unsigned long)g);
  if (paletteIndex == THEME_TELEPHONE && !accentApp) {
    themeAppliquer(paletteIndex);
    uiRecharger();                                 // Les couleurs posées à la création suivent
  }
}

static lv_obj_t *carteAllumee = nullptr;         // Carte allumée par le widget qu'elle contient

static void carteSupprCb(lv_event_t *e) {
  if (lv_event_get_target(e) == carteAllumee) carteAllumee = nullptr;
}

void themeAdapter() { themeAppliquer(paletteIndex); }

void themeAccentApp(uint32_t couleur) {
  if (couleur == accentApp) return;
  accentApp = couleur;
  themeAppliquer(paletteIndex);
}

void themeLigneReglage(lv_obj_t *carte) { lv_obj_add_flag(carte, LV_OBJ_FLAG_USER_2); }

void themeCarte(lv_obj_t *obj) {
  lv_obj_add_flag(obj, LV_OBJ_FLAG_USER_1);      // "Je suis une carte" : voir themeFocusCb()
  lv_obj_add_event_cb(obj, carteSupprCb, LV_EVENT_DELETE, nullptr);
  lv_obj_add_style(obj, &styleCarte, 0);
  // À l'encodeur, un widget est FOCUSED *et* FOCUS_KEY, et FOCUS_KEY l'emporte :
  // on applique notre style aux deux, sinon le contour du thème revient par FOCUS_KEY
  lv_obj_add_style(obj, &styleCarteFocus, LV_STATE_FOCUSED);
  lv_obj_add_style(obj, &styleCarteFocus, LV_STATE_FOCUS_KEY);
}

// Vrai bouton d'action (OK, Vérifier, Associer…) : bouton tonal Material, rempli même au repos
void themeBouton(lv_obj_t *obj) {
  themeCarte(obj);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(obj, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_color(obj, themeTeinteFocus(), LV_STATE_FOCUSED);
  lv_obj_set_style_bg_color(obj, themeTeinteFocus(), LV_STATE_FOCUS_KEY);
  lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
}

// Un widget (interrupteur, liste, curseur) reçoit le focus dans une LIGNE À UN SEUL RÉGLAGE
// (marquée themeLigneReglage) : c'est la ligne entière qui s'allume, pas le petit widget, qui
// ne garde un contour qu'en cours d'édition. Ailleurs (plusieurs widgets dans une carte, comme
// les rouleaux du minuteur), chaque widget garde sa propre surbrillance.
void themeFocusCb(lv_group_t *g) {
  if (carteAllumee) {
    lv_obj_remove_state(carteAllumee, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
  }
  carteAllumee = nullptr;

  lv_obj_t *focus = lv_group_get_focused(g);
  if (!focus || lv_obj_has_flag(focus, LV_OBJ_FLAG_USER_1)) return;    // Une carte : rien à faire

  for (lv_obj_t *p = lv_obj_get_parent(focus); p; p = lv_obj_get_parent(p)) {
    if (!lv_obj_has_flag(p, LV_OBJ_FLAG_USER_2)) continue;
    lv_obj_add_state(p, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
    carteAllumee = p;
    lv_obj_set_style_outline_width(focus, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(focus, uiPx(2), LV_STATE_FOCUS_KEY | LV_STATE_EDITED);
    break;
  }
}

const char *themeOptions() {
  static char   options[192] = "";
  static int8_t langueOptions = -1;   // Reconstruit quand la langue change
  if (langueOptions != reglages.langue) {
    langueOptions = reglages.langue;
    options[0] = '\0';
    for (uint8_t i = 0; i < NB_PALETTES; i++) {
      strcat(options, langueAnglais() ? GRAINES[i].en : GRAINES[i].fr);
      if (i < NB_PALETTES - 1) strcat(options, "\n");
    }
  }
  return options;
}

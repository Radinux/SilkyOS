#include "Langue.h"
#include <string.h>
#include "Theme.h"
#include "Storage.h"
#include "Ui.h"

// ---------- Palettes ----------
// Même base sombre pour toutes, seul l'accent change.
// ⚠️ On ajoute toujours les nouvelles palettes À LA FIN : le thème sauvegardé est un numéro,
// insérer au milieu décalerait le thème de tout le monde.
const Palette palettes[] = {
  // Style montre : noir pur, cartes à peine plus claires, l'accent pour ce qui est sélectionné.
  //  nom         fond      carte     focus     texte     texte2    accent    vert      rouge
  { "Bleu",     0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0x0A84FF, 0x30D158, 0xFF453A },
  { "Orange",   0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xFF9F0A, 0x30D158, 0xFF453A },
  { "Menthe",   0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0x66D4CF, 0x30D158, 0xFF453A },
  { "Violet",   0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xBF5AF2, 0x30D158, 0xFF453A },
  { "Rose",     0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xFF375F, 0x30D158, 0xFF453A },
  { "Rouge",    0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xFF453A, 0x30D158, 0xFF453A },
  { "Jaune",    0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xFFD60A, 0x30D158, 0xFF453A },
  { "Vert",     0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0x30D158, 0x30D158, 0xFF453A },
  { "Indigo",   0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0x5E5CE6, 0x30D158, 0xFF453A },
  { "Cyan",     0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0x64D2FF, 0x30D158, 0xFF453A },
  { "Graphite", 0x000000, 0x141416, 0x232327, 0xFFFFFF, 0x8E8E93, 0xAEAEB2, 0x30D158, 0xFF453A },
};

const uint8_t  NB_PALETTES   = sizeof(palettes) / sizeof(palettes[0]);
// La palette en service : celle du thème, dont l'accent prend la couleur de l'app ouverte
// (comme sur une montre : Météo en cyan, Musique en violet...). Le thème choisi colore le menu.
static Palette paletteCourante = palettes[0];
const Palette *paletteActive = &paletteCourante;
static uint8_t paletteIndex  = 0;
static uint32_t accentApp    = 0;

// Teinte d'accent de la carte sélectionnée (0 = aucune, 255 = accent pur).
// Cartes PLATES : un dégradé vertical fait des bandes visibles en 16 bits (RGB565).
static const uint8_t TEINTE_FOCUS = 36;    // 14 % : l'anneau d'accent fait le reste

static lv_style_t styleCarte;
static lv_style_t styleCarteFocus;

// Mélange l'accent dans une couleur de carte
static lv_color_t fondu(uint32_t carte, uint8_t force) {
  return lv_color_mix(lv_color_hex(COUL_ACCENT), lv_color_hex(carte), force);
}

lv_color_t themeTeinteFocus() { return fondu(COUL_CARTE, TEINTE_FOCUS); }

// Recolore nos styles et prévient LVGL que les objets qui les utilisent doivent se redessiner
static void majStyles() {
  lv_style_set_bg_color(&styleCarte, lv_color_hex(COUL_CARTE));
  lv_style_set_text_color(&styleCarte, lv_color_hex(COUL_TEXTE));

  // Dimensions : suivent la taille de l'écran (recalculées à chaque rotation)
  lv_style_set_radius(&styleCarte, uiPx(16));
  lv_style_set_border_width(&styleCarte, uiPx(2));      // Anneau TOUJOURS là (invisible au repos) :
  lv_style_set_pad_hor(&styleCarte, uiPx(12) - uiPx(2));    // le contenu ne bouge pas au focus
  lv_style_set_pad_ver(&styleCarte, uiPx(11) - uiPx(2));

  // Carte sélectionnée : à peine teintée, cerclée d'accent
  lv_style_set_bg_color(&styleCarteFocus, themeTeinteFocus());
  lv_style_set_border_color(&styleCarteFocus, lv_color_hex(COUL_ACCENT));

  lv_obj_report_style_change(&styleCarte);
  lv_obj_report_style_change(&styleCarteFocus);
}

void themeInit() {
  // Carte : gris très foncé, plate, arrondie, sans ombre
  lv_style_init(&styleCarte);
  lv_style_set_bg_opa(&styleCarte, LV_OPA_COVER);
  lv_style_set_bg_grad_dir(&styleCarte, LV_GRAD_DIR_NONE);
  lv_style_set_shadow_width(&styleCarte, 0);
  lv_style_set_border_side(&styleCarte, LV_BORDER_SIDE_FULL);
  lv_style_set_border_opa(&styleCarte, LV_OPA_TRANSP);   // Anneau invisible au repos
  // Rayon, filet et marges : dans majStyles(), ils dépendent de la taille de l'écran

  // Carte sélectionnée : fond à peine teinté, l'anneau d'accent apparaît
  lv_style_init(&styleCarteFocus);
  lv_style_set_border_opa(&styleCarteFocus, LV_OPA_COVER);
  lv_style_set_outline_width(&styleCarteFocus, 0);       // Pas le contour du thème

  themeAppliquer(reglages.theme);
}

void themeAppliquer(uint8_t index) {
  if (index >= NB_PALETTES) index = 0;
  paletteIndex    = index;
  paletteCourante = palettes[index];
  if (accentApp) {                                 // Un peu éclaircie : lisible en texte sur le noir
    lv_color_t c = lv_color_mix(lv_color_white(), lv_color_hex(accentApp), 40);
    paletteCourante.accent = lv_color_to_u32(c) & 0xFFFFFF;
  }

  majStyles();

  // Thème de base LVGL (sliders, dropdowns, focus...) recoloré
  lv_display_t *disp = lv_display_get_default();
  lv_theme_t *theme = lv_theme_default_init(disp,
      lv_color_hex(COUL_ACCENT),
      lv_color_hex(COUL_VERT),
      true,                            // Mode sombre
      uiGabarit().texte);              // Police par défaut : suit la taille de l'écran
  lv_display_set_theme(disp, theme);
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
  static const char *EN[] = { "Blue", "Orange", "Mint", "Purple", "Pink", "Red", "Yellow",
                              "Green", "Indigo", "Cyan", "Graphite" };
  static char   options[192] = "";    // 11 noms et plus : de la marge
  static int8_t langueOptions = -1;   // Reconstruit quand la langue change
  if (langueOptions != reglages.langue) {
    langueOptions = reglages.langue;
    options[0] = '\0';
    for (uint8_t i = 0; i < NB_PALETTES; i++) {
      strcat(options, (langueAnglais() && i < 11) ? EN[i] : palettes[i].nom);
      if (i < NB_PALETTES - 1) strcat(options, "\n");
    }
  }
  return options;
}
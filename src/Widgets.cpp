#include <string.h>
#include "Widgets.h"
#include "Theme.h"
#include "Ui.h"
// ---------- Briques de base ----------
lv_obj_t *creerCarte(lv_obj_t *parent) {
  lv_obj_t *carte = lv_obj_create(parent);
  lv_obj_set_size(carte, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(carte);
  lv_obj_set_scrollable(carte, false);
  lv_obj_set_flex_flow(carte, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(carte, uiPx(6), 0);
  return carte;
}

// Rangée "Libellé ......... [widget]", en carte ou transparente.
// Rappel : un style local l'emporte TOUJOURS sur un style ajouté.
static lv_obj_t *creerRangee(lv_obj_t *parent, const char *nom, bool carte) {
  lv_obj_t *ligne = lv_obj_create(parent);
  lv_obj_set_size(ligne, lv_pct(100), LV_SIZE_CONTENT);

  if (carte) {
    themeCarte(ligne);
  } else {
    lv_obj_set_style_bg_opa(ligne, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ligne, 0, 0);
    lv_obj_set_style_pad_all(ligne, 0, 0);
  }

  lv_obj_set_scrollable(ligne, false);
  lv_obj_set_flex_flow(ligne, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(ligne, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(ligne, uiPx(8), 0);   // Écart minimum libellé ↔ widget

  lv_obj_t *label = lv_label_create(ligne);
  lv_label_set_text(label, nom);
  lv_obj_set_style_text_color(label, lv_color_hex(COUL_TEXTE), 0);
  return ligne;
}

lv_obj_t *creerLigne(lv_obj_t *parent, const char *nom) {
  lv_obj_t *ligne = creerRangee(parent, nom, true);
  themeLigneReglage(ligne);                    // Son widget sélectionné allume toute la ligne
  // Le libellé prend la place que lui laisse le widget, et se termine par "..." s'il n'en a
  // pas assez, au lieu de passer sous le widget (écran étroit, colonne en paysage)
  lv_obj_t *label = lv_obj_get_child(ligne, 0);
  lv_obj_set_flex_grow(label, 1);
  lv_obj_set_width(label, 1);
  lv_obj_set_height(label, lv_font_get_line_height(uiGabarit().texte));
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  return ligne;
}

lv_obj_t *creerBoutonPage(lv_obj_t *parent, const char *nom, lv_event_cb_t cb) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(btn);
  lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_label_set_text(lv_label_create(btn), nom);

  lv_obj_t *chevron = lv_label_create(btn);
  lv_label_set_text(chevron, LV_SYMBOL_RIGHT);
  lv_obj_set_style_text_color(chevron, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
  return btn;
}

// ---------- Slider composé ----------
static void majValeur(lv_obj_t *slider) {
  lv_obj_t *label = (lv_obj_t *)lv_obj_get_user_data(slider);
  int32_t v   = lv_slider_get_value(slider);
  int32_t max = lv_slider_get_max_value(slider);
  lv_label_set_text_fmt(label, "%d%%", (int)(v * 100 / max));
}

static void sliderValeurCb(lv_event_t *e) {
  majValeur((lv_obj_t *)lv_event_get_target(e));
}

static void sliderFocusCb(lv_event_t *e) {
  lv_obj_t *slider = (lv_obj_t *)lv_event_get_target(e);
  lv_obj_scroll_to_view(lv_obj_get_parent(slider), LV_ANIM_ON);
}

lv_obj_t *creerSlider(lv_obj_t *parent, const char *nom,
                      int32_t min, int32_t max, lv_event_cb_t cb) {
  lv_obj_t *bloc = creerCarte(parent);
  themeLigneReglage(bloc);
  lv_obj_set_style_pad_row(bloc, uiPx(12), 0);
  lv_obj_set_flex_align(bloc, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *entete = creerRangee(bloc, nom, false);
  lv_obj_t *valeur = lv_label_create(entete);
  lv_obj_set_style_text_color(valeur, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_t *slider = lv_slider_create(bloc);
  lv_obj_set_width(slider, lv_pct(90));
  lv_slider_set_range(slider, min, max);
  lv_obj_set_user_data(slider, valeur);

  lv_obj_add_event_cb(slider, sliderValeurCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_add_event_cb(slider, sliderFocusCb,  LV_EVENT_FOCUSED,       nullptr);
  if (cb) lv_obj_add_event_cb(slider, cb, LV_EVENT_VALUE_CHANGED, nullptr);

  majValeur(slider);
  return slider;
}

void sliderSetValeur(lv_obj_t *slider, int32_t valeur) {
  lv_slider_set_value(slider, valeur, LV_ANIM_OFF);
  majValeur(slider);
}

// ---------- Affichage d'informations ----------
lv_obj_t *creerInfo(lv_obj_t *parent, const char *titre) {
  lv_obj_t *carte = creerCarte(parent);
  lv_obj_set_style_pad_row(carte, uiPx(2), 0);

  lv_obj_t *t = lv_label_create(carte);
  lv_label_set_text(t, titre);
  lv_obj_set_style_text_color(t, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_t *valeur = lv_label_create(carte);
  lv_obj_set_width(valeur, lv_pct(100));      // Un texte trop long passe à la ligne au lieu de dépasser
  lv_label_set_text(valeur, "-");
  lv_obj_set_style_text_color(valeur, lv_color_hex(COUL_TEXTE), 0);
  return valeur;
}

lv_obj_t *creerJauge(lv_obj_t *parent, const char *nom, lv_obj_t **labelValeur) {
  lv_obj_t *carte = creerCarte(parent);
  lv_obj_set_style_pad_row(carte, uiPx(8), 0);

  lv_obj_t *entete = creerRangee(carte, nom, false);
  *labelValeur = lv_label_create(entete);
  lv_obj_set_style_text_color(*labelValeur, lv_color_hex(COUL_TEXTE_2), 0);
  // La valeur prend toute la place à droite du nom, alignée à droite :
  // si elle est trop longue, elle passe à la ligne au lieu de chevaucher le nom
  lv_obj_set_flex_grow(*labelValeur, 1);
  lv_obj_set_style_text_align(*labelValeur, LV_TEXT_ALIGN_RIGHT, 0);

  lv_obj_t *barre = lv_bar_create(carte);
  lv_obj_set_size(barre, lv_pct(100), uiPx(5));
  lv_obj_set_style_radius(barre, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_radius(barre, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(barre, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_bg_color(barre, lv_color_hex(COUL_ACCENT), LV_PART_INDICATOR);
  return barre;
}

// ---------- Dropdown composé ----------
// LVGL place lui-même le texte d'un dropdown et ignore text_align.
// On masque donc son texte et on pose notre propre label, centré.
static void majDropdown(lv_obj_t *dd) {
  lv_obj_t *label = (lv_obj_t *)lv_obj_get_user_data(dd);
  char texte[32];
  lv_dropdown_get_selected_str(dd, texte, sizeof(texte));
  lv_label_set_text(label, texte);
}

static void dropdownValeurCb(lv_event_t *e) {
  majDropdown((lv_obj_t *)lv_event_get_target(e));
}

// Largeur de la plus longue ligne de "Un\nDeux\nTrois" dans cette police : on la fait
// mesurer par un label provisoire (LVGL ne publie pas sa fonction de mesure de texte)
static int32_t largeurMax(lv_obj_t *parent, const char *options, const lv_font_t *police) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_add_flag(l, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_style_text_font(l, police, 0);
  lv_label_set_text(l, options);
  lv_obj_update_layout(l);
  int32_t largeur = lv_obj_get_width(l);
  lv_obj_delete(l);
  return largeur;
}

lv_obj_t *creerDropdown(lv_obj_t *parent, const char *nom,
                        const char *options, lv_event_cb_t cb) {
  lv_obj_t *ligne = creerLigne(parent, nom);
  lv_obj_t *dd = lv_dropdown_create(ligne);
  lv_dropdown_set_options(dd, options);

  // Style iOS : pas de flèche, pilule discrète
  lv_dropdown_set_symbol(dd, nullptr);
  lv_dropdown_set_text(dd, "");                 // Son texte à lui : vide
  // Assez large pour le plus long des choix ("Graphite", "Molette"...), 60 px au moins
  int32_t largeur = largeurMax(ligne, options, uiGabarit().texte) + 2 * uiPx(6) + uiPx(4);
  lv_obj_set_width(dd, largeur > uiPx(60) ? largeur : uiPx(60));
  lv_obj_set_scrollable(dd, false);
  lv_obj_set_style_bg_color(dd, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_border_width(dd, 0, 0);
  lv_obj_set_style_shadow_width(dd, 0, 0);
  lv_obj_set_style_radius(dd, LV_RADIUS_CIRCLE, 0);      // Pilule
  lv_obj_set_style_pad_hor(dd, uiPx(6), 0);
  lv_obj_set_style_pad_ver(dd, uiPx(4), 0);

  // La liste qui s'ouvre : une carte arrondie et ombrée, choix en pilule d'accent, texte noir
  lv_obj_t *liste = lv_dropdown_get_list(dd);
  lv_obj_set_style_bg_color(liste, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_opa(liste, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(liste, 1, 0);
  lv_obj_set_style_border_color(liste, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_radius(liste, uiPx(16), 0);
  lv_obj_set_style_shadow_width(liste, uiPx(18), 0);
  lv_obj_set_style_shadow_color(liste, lv_color_black(), 0);
  lv_obj_set_style_shadow_opa(liste, LV_OPA_70, 0);
  lv_obj_set_style_pad_hor(liste, uiPx(12), 0);
  lv_obj_set_style_pad_ver(liste, uiPx(8), 0);
  lv_obj_set_style_text_line_space(liste, uiPx(12), 0);
  lv_obj_set_style_text_color(liste, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_text_line_space(liste, uiPx(12), LV_PART_SELECTED);
  lv_obj_set_style_radius(liste, LV_RADIUS_CIRCLE, LV_PART_SELECTED);
  lv_obj_set_style_text_color(liste, lv_color_black(), LV_PART_SELECTED);
  lv_obj_set_style_text_color(liste, lv_color_black(), LV_PART_SELECTED | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(liste, lv_color_black(), LV_PART_SELECTED | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(liste, lv_color_hex(COUL_ACCENT), LV_PART_SELECTED | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(liste, lv_color_hex(COUL_ACCENT), LV_PART_SELECTED | LV_STATE_PRESSED);
  lv_obj_set_scrollbar_mode(liste, LV_SCROLLBAR_MODE_OFF);
  // Assez large pour un choix bien aéré dans sa pilule
  int32_t largeurListe = largeurMax(ligne, options, uiGabarit().texte) + 2 * uiPx(12) + 2;
  lv_obj_set_width(liste, largeurListe > lv_obj_get_width(dd) ? largeurListe : lv_obj_get_width(dd));

  // Notre label, parfaitement centré, en couleur d'accent
  lv_obj_t *valeur = lv_label_create(dd);
  lv_obj_set_style_text_color(valeur, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_center(valeur);
  lv_obj_set_user_data(dd, valeur);

  lv_obj_add_event_cb(dd, dropdownValeurCb, LV_EVENT_VALUE_CHANGED, nullptr);
  if (cb) lv_obj_add_event_cb(dd, cb, LV_EVENT_VALUE_CHANGED, nullptr);

  majDropdown(dd);
  return dd;
}

void dropdownSetValeur(lv_obj_t *dd, uint32_t index) {
  lv_dropdown_set_selected(dd, index);
  majDropdown(dd);           // Comme pour le slider : un changement par le code n'envoie pas d'événement
}

// ---------- Rangées et boutons d'action ----------
lv_obj_t *creerRangeeVide(lv_obj_t *parent) {
  lv_obj_t *r = lv_obj_create(parent);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(r, 0, 0);
  lv_obj_set_style_pad_all(r, uiPx(4), 0);
  lv_obj_set_style_pad_column(r, uiPx(8), 0);
  lv_obj_set_scrollable(r, false);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return r;
}

void boutonSetTexte(lv_obj_t *btn, const char *texte, uint32_t couleur) {
  lv_obj_t *label = lv_obj_get_child(btn, 0);     // Le label est le premier enfant
  lv_label_set_text(label, texte);
  lv_obj_set_style_text_color(label, lv_color_hex(couleur), 0);
}

lv_obj_t *creerBoutonAction(lv_obj_t *parent, const char *texte,
                            uint32_t couleurTexte, lv_event_cb_t cb) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_set_height(btn, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(btn, 1);                   // Largeur partagée avec ses voisins
  themeCarte(btn);
  lv_obj_set_style_pad_hor(btn, uiPx(4), 0);      // Local : gagne sur la marge de la carte

  lv_obj_t *label = lv_label_create(btn);
  lv_obj_set_style_text_font(label, uiGabarit().titre, 0);
  lv_obj_center(label);

  boutonSetTexte(btn, texte, couleurTexte);
  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
  return btn;
}

// ---------- Cadran ----------
lv_obj_t *creerCadran(lv_obj_t *parent) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_ver(c, uiPx(6), 0);
  lv_obj_set_style_pad_row(c, uiPx(4), 0);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  return c;
}

lv_obj_t *creerAnneau(lv_obj_t *parent, int32_t diametre, lv_obj_t **interieur) {
  lv_obj_t *arc = lv_arc_create(parent);
  lv_obj_set_size(arc, diametre, diametre);
  lv_arc_set_rotation(arc, 270);                     // Départ en haut, comme une aiguille
  lv_arc_set_bg_angles(arc, 0, 360);
  lv_arc_set_range(arc, 0, 1000);
  lv_arc_set_value(arc, 0);
  lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);    // Affichage seulement
  lv_group_remove_obj(arc);
  lv_obj_set_style_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
  lv_obj_set_style_pad_all(arc, 0, LV_PART_KNOB);
  int32_t ep = uiPx(6);
  lv_obj_set_style_arc_width(arc, ep, LV_PART_MAIN);
  lv_obj_set_style_arc_width(arc, ep, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arc, lv_color_hex(COUL_CARTE_FOCUS), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arc, lv_color_hex(COUL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
  lv_obj_set_style_anim_duration(arc, 0, 0);

  lv_obj_t *c = lv_obj_create(arc);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, diametre - 4 * ep, LV_SIZE_CONTENT);
  lv_obj_center(c);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  *interieur = c;
  return arc;
}

lv_obj_t *creerProgression(lv_obj_t *parent) {
  lv_obj_t *b = lv_bar_create(parent);
  lv_obj_set_size(b, lv_pct(100), uiPx(3));
  lv_bar_set_range(b, 0, 1000);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(COUL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_anim_duration(b, 0, 0);
  return b;
}

lv_obj_t *creerSection(lv_obj_t *parent, const char *titre) {
  lv_obj_t *l = lv_label_create(parent);
  lv_label_set_text(l, titre);
  lv_obj_set_width(l, lv_pct(100));
  lv_obj_set_style_text_font(l, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(COUL_ACCENT), 0);   // Comme sur une montre : l'accent
  lv_obj_set_style_pad_left(l, uiPx(8), 0);
  lv_obj_set_style_pad_top(l, uiPx(10), 0);
  lv_obj_set_style_margin_bottom(l, -uiPx(4), 0);   // Collé au groupe qu'il annonce
  return l;
}

lv_obj_t *creerRangeeBoutons(lv_obj_t *parent) {
  lv_obj_t *r = lv_obj_create(parent);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_ver(r, uiPx(6), 0);          // Place pour l'anneau de sélection
  // Bien séparés (pas de mauvais clic) ; en paysage la colonne de droite est étroite
  lv_obj_set_style_pad_column(r, uiPx(uiPaysage() ? 8 : 26), 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
  return r;
}

void boutonRondSet(lv_obj_t *btn, const char *texte, uint32_t couleur) {
  lv_color_t c = lv_color_hex(couleur);
  lv_obj_set_style_bg_color(btn, lv_color_mix(c, lv_color_hex(COUL_FOND), 56), 0);   // ~22 %
  lv_obj_set_style_bg_color(btn, lv_color_mix(c, lv_color_hex(COUL_FOND), 120), LV_STATE_PRESSED);
  lv_obj_set_style_outline_color(btn, c, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_color(btn, c, LV_STATE_FOCUSED);
  lv_obj_t *label = lv_obj_get_child(btn, 0);
  lv_label_set_text(label, texte);
  // Le triangle "lecture" est centré sur sa boîte, pas sur son centre visuel : on le pousse à droite
  lv_obj_set_style_translate_x(label, strcmp(texte, LV_SYMBOL_PLAY) == 0 ? uiPx(2) : 0, 0);
  lv_obj_set_style_text_color(label, c, 0);
}

lv_obj_t *creerBoutonRond(lv_obj_t *parent, const char *texte, uint32_t couleur, lv_event_cb_t cb) {
  int32_t d = uiPx(uiPaysage() ? 50 : 56);         // Paysage : deux boutons et leur anneau tiennent
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_remove_style_all(btn);                     // Ni ombre ni contour du thème
  lv_obj_set_size(btn, d, d);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  // Anneau de sélection, détaché du bouton (comme sur un chronomètre de téléphone)
  lv_obj_set_style_outline_width(btn, uiPx(2), LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_width(btn, uiPx(2), LV_STATE_FOCUSED);
  lv_obj_set_style_outline_pad(btn, uiPx(3), LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(btn, uiPx(3), LV_STATE_FOCUSED);
  lv_obj_set_style_outline_opa(btn, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_opa(btn, LV_OPA_COVER, LV_STATE_FOCUSED);

  lv_obj_t *label = lv_label_create(btn);
  lv_obj_set_style_text_font(label, uiGabarit().titre, 0);
  lv_obj_center(label);

  boutonRondSet(btn, texte, couleur);
  if (cb) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);
  return btn;
}

// ---------- Cartes consultables ----------
void rendreConsultable(lv_obj_t *obj) {
  lv_group_add_obj(lv_group_get_default(), obj);          // Atteignable par l'encodeur
  lv_obj_set_scroll_on_focus(obj, true);                  // ...et on défile jusqu'à elle

  // Sans surbrillance : filet gardé mais transparent, fond du repos
  const lv_style_selector_t etats[] = { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY };
  for (lv_style_selector_t s : etats) {
    lv_obj_set_style_border_opa(obj, LV_OPA_TRANSP, s);          // Pas d'anneau
    lv_obj_set_style_bg_color(obj, lv_color_hex(COUL_CARTE), s);
  }
}

// ---------- Mise en page paysage ----------
static lv_obj_t *creerColonne(lv_obj_t *parent, uint8_t poids) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_set_height(c, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(c, poids);              // La largeur se répartit selon les poids
  lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(c, 0, 0);
  lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_set_style_pad_row(c, uiPx(8), 0);
  lv_obj_set_scrollable(c, false);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return c;
}

void creerColonnes(lv_obj_t *contenu, lv_obj_t **gauche, lv_obj_t **droite) {
  if (!uiPaysage()) {
    *gauche = *droite = contenu;               // Portrait : une seule colonne, comme avant
    return;
  }

  lv_obj_set_flex_flow(contenu, LV_FLEX_FLOW_ROW);
  // Colonnes centrées l'une par rapport à l'autre : les boutons face au cadran
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(contenu, uiPx(6), 0);

  *gauche = creerColonne(contenu, 11);         // 11 / 20 ≈ 55 %
  *droite = creerColonne(contenu, 9);          //  9 / 20 ≈ 45 %
}

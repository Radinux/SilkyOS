#include <Arduino.h>
#include "KitJeu.h"
#include "Ui.h"
#include "Theme.h"
#include "Icones.h"

lv_color_t kitFonce(uint32_t couleur, uint8_t f) {
  return lv_color_mix(lv_color_hex(couleur), lv_color_black(), f);
}

uint16_t kitFonce16(uint32_t couleur, uint8_t f) {
  return lv_color_to_u16(kitFonce(couleur, f));
}

static lv_obj_t *boite(lv_obj_t *parent) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_scrollable(o, false);
  return o;
}

static lv_obj_t *texte(lv_obj_t *parent, const lv_font_t *police, lv_color_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, couleur, 0);
  return l;
}

static lv_obj_t *rangee(lv_obj_t *parent, int32_t ecart) {
  lv_obj_t *r = boite(parent);
  lv_obj_set_size(r, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r, ecart, 0);
  return r;
}

lv_obj_t *kitBarre(lv_obj_t *contenu, uint32_t couleur, const char *icone,
                   lv_obj_t **score, lv_obj_t **record) {
  const Gabarit &g = uiGabarit();
  if (g.paysage) {                        // Paysage : marges et écarts serrés, le plateau prend tout
    lv_obj_set_style_pad_ver(contenu, uiPx(4), 0);
    lv_obj_set_style_pad_row(contenu, uiPx(4), 0);
  }
  lv_obj_t *barre = boite(contenu);
  lv_obj_set_size(barre, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(barre, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(barre, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // Le score : une pastille pleine, à la couleur du jeu, texte noir
  lv_obj_t *pastille = rangee(barre, uiPx(5));
  lv_obj_set_style_bg_opa(pastille, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(pastille, lv_color_hex(couleur), 0);
  lv_obj_set_style_radius(pastille, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(pastille, uiPx(10), 0);
  lv_obj_set_style_pad_ver(pastille, uiPx(g.paysage ? 1 : 2), 0);
  lv_label_set_text(texte(pastille, g.icone, lv_color_black()), icone);
  *score = texte(pastille, g.paysage ? g.texte : g.titre, lv_color_black());   // Paysage : pastille moins haute
  lv_label_set_text(*score, "0");

  // Le record : étoile jaune et nombre, plus discret que le score
  lv_obj_t *droite = rangee(barre, uiPx(3));
  lv_obj_set_style_pad_right(droite, uiPx(4), 0);
  lv_label_set_text(texte(droite, g.icone, lv_color_hex(0xFFD60A)), ICO_ETOILE);
  *record = texte(droite, g.texte, lv_color_hex(COUL_TEXTE));   // Plus petit que le score : il cède la place
  lv_label_set_text(*record, "0");
  lv_obj_update_layout(contenu);          // Le jeu lit ensuite la largeur du contenu : elle doit être calculée
  return barre;
}

int32_t kitHauteurPlateau(lv_obj_t *contenu, lv_obj_t *barre) {
  // On mesure la place restante avec le moteur de mise en page lui-même : une sonde qui prend
  // tout l'espace libre sous la barre (flex_grow), comme le fera le plateau. Un calcul à la main
  // (hauteur du contenu - barre - écart) débordait en paysage.
  lv_obj_t *sonde = boite(contenu);
  lv_obj_set_width(sonde, 1);
  lv_obj_set_flex_grow(sonde, 1);
  lv_obj_update_layout(contenu);
  int32_t h = lv_obj_get_height(sonde);
  lv_obj_delete(sonde);
  return h > uiPx(40) ? h : uiPx(40);
}

lv_obj_t *kitPlateau(lv_obj_t *contenu, int32_t w, int32_t h, uint32_t fond) {
  lv_obj_t *p = boite(contenu);
  lv_obj_set_size(p, w, h);
  lv_obj_set_style_bg_color(p, lv_color_hex(fond), 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(p, uiPx(14), 0);
  lv_obj_set_style_clip_corner(p, true, 0);
  return p;
}

lv_obj_t *kitForme(lv_obj_t *parent, int32_t w, int32_t h, uint32_t couleur,
                   int32_t rayon, int32_t levre) {
  lv_obj_t *o = boite(parent);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(couleur), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, rayon, 0);
  if (levre > 0) {
    lv_obj_set_style_border_side(o, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(o, levre, 0);
    lv_obj_set_style_border_color(o, kitFonce(couleur, 150), 0);
  }
  return o;
}

lv_obj_t *kitMessage(lv_obj_t *plateau, uint32_t couleur) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *b = kitForme(plateau, lv_pct(88), LV_SIZE_CONTENT, couleur, uiPx(16), uiPx(4));
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(b, uiPx(8), 0);
  lv_obj_set_style_pad_top(b, uiPx(10), 0);
  lv_obj_set_style_pad_bottom(b, uiPx(12), 0);
  lv_obj_set_style_pad_row(b, uiPx(4), 0);
  for (int i = 0; i < 2; i++) {
    lv_obj_t *l = texte(b, i ? g.mini : g.titre, lv_color_black());
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    if (i) lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
  }
  lv_obj_center(b);
  return b;
}

void kitMessageTexte(lv_obj_t *b, const char *t) {
  if (!t) { lv_obj_set_hidden(b, true); return; }
  lv_obj_t *titre = lv_obj_get_child(b, 0), *suite = lv_obj_get_child(b, 1);
  const char *nl = strchr(t, '\n');
  if (nl) {
    char tete[48];
    size_t n = min<size_t>(nl - t, sizeof(tete) - 1);
    memcpy(tete, t, n);
    tete[n] = 0;
    lv_label_set_text(titre, tete);
    lv_label_set_text(suite, nl + 1);
  } else {
    lv_label_set_text(titre, t);
  }
  lv_obj_set_hidden(suite, !nl);
  lv_obj_set_hidden(b, false);
  lv_obj_move_foreground(b);
}

lv_obj_t *kitEtiquette(lv_obj_t *parent, const lv_font_t *police) {
  lv_obj_t *l = texte(parent, police, lv_color_white());
  lv_obj_set_style_bg_color(l, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(l, LV_OPA_40, 0);
  lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(l, uiPx(7), 0);
  lv_obj_set_style_pad_ver(l, uiPx(1), 0);
  return l;
}

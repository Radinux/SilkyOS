#include <Arduino.h>
#include <lvgl.h>
#include "../Ui.h"
#include "../Theme.h"
#include "../Langue.h"
#include "../Icones.h"
#include "../Musique.h"
#include "../Bluetooth.h"

// =====================================================================================
//  Musique : télécommande de la musique du téléphone (via l'app Compagnon).
//  Précédent / lecture-pause / suivant, puis volume - et +.
// =====================================================================================

static lv_obj_t   *lApp, *lTitre, *lArtiste, *icoLecture, *barreVol;
static lv_timer_t *minuteur = nullptr;
static EtatMusique affiche;               // Ce qui est à l'écran : on ne touche qu'aux changements
static int8_t      etatAffiche;           // 0 téléphone absent, 1 rien en lecture, 2 musique

static lv_obj_t *creerTexte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

static void boutonCb(lv_event_t *e) {
  musiqueCommande((MusiqueCmd)(uintptr_t)lv_event_get_user_data(e));
}

static lv_obj_t *creerBouton(lv_obj_t *parent, const char *symbole, int32_t cote, MusiqueCmd cmd, bool principal) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, cote, cote);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(principal ? COUL_ACCENT : COUL_CARTE), 0);
  if (!principal) lv_obj_set_style_bg_color(btn, themeTeinteFocus(), LV_STATE_FOCUSED);
  for (lv_state_t s : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {
    lv_obj_set_style_outline_width(btn, uiPx(3), s);
    lv_obj_set_style_outline_pad(btn, uiPx(2), s);
    lv_obj_set_style_outline_color(btn, lv_color_hex(principal ? COUL_TEXTE : COUL_ACCENT), s);
  }
  lv_obj_set_style_transform_scale(btn, 230, LV_STATE_PRESSED);
  lv_obj_set_style_transform_pivot_x(btn, cote / 2, 0);
  lv_obj_set_style_transform_pivot_y(btn, cote / 2, 0);

  lv_obj_t *ico = creerTexte(btn, principal ? uiGabarit().titre : uiGabarit().texte,
                             principal ? 0xFFFFFF : COUL_TEXTE);
  lv_label_set_text(ico, symbole);
  lv_obj_center(ico);
  lv_obj_add_event_cb(btn, boutonCb, LV_EVENT_CLICKED, (void *)(uintptr_t)cmd);
  return btn;
}

static lv_obj_t *creerZone(lv_obj_t *parent, lv_flex_flow_t sens) {
  lv_obj_t *z = lv_obj_create(parent);
  lv_obj_remove_style_all(z);
  lv_obj_set_flex_flow(z, sens);
  lv_obj_remove_flag(z, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(z, LV_OBJ_FLAG_SCROLLABLE);
  return z;
}

static void majTexte(lv_obj_t *l, const char *texte) {
  if (strcmp(lv_label_get_text(l), texte) != 0) lv_label_set_text(l, texte);   // Sans relancer le défilement
}

static void maj(lv_timer_t *) {
  EtatMusique m;
  musiqueEtat(m);
  int8_t etat = !btConnecte() ? 0 : !m.present ? 1 : 2;

  if (etat == 2) {
    majTexte(lApp, m.app[0] ? m.app : T("Musique", "Music"));
    majTexte(lTitre, m.titre[0] ? m.titre : T("Sans titre", "Untitled"));
    majTexte(lArtiste, m.artiste);
  } else {
    majTexte(lApp, T("Musique", "Music"));
    majTexte(lTitre, etat == 0 ? T("Telephone absent", "Phone not connected") : T("Rien en lecture", "Nothing playing"));
    majTexte(lArtiste, etat == 0 ? T("Ouvre l'app Compagnon", "Open the Companion app")
                                 : T("Lance une musique sur le telephone", "Play music on your phone"));
  }
  bool lecture = (etat == 2) && m.lecture;
  if (etatAffiche != etat || affiche.lecture != lecture)
    lv_label_set_text(icoLecture, lecture ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
  if (etatAffiche != etat || affiche.vol != m.vol)
    lv_bar_set_value(barreVol, etat == 2 ? m.vol : 0, LV_ANIM_ON);
  affiche = m;
  affiche.lecture = lecture;
  etatAffiche = etat;
}

void musiqueCreate(lv_obj_t *contenu) {
  bool paysage = uiPaysage();
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);

  lv_obj_t *zone = creerZone(contenu, paysage ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_size(zone, lv_pct(100), paysage ? lv_pct(100) : LV_SIZE_CONTENT);
  lv_obj_set_style_pad_gap(zone, uiPx(8), 0);
  lv_obj_set_flex_align(zone, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // ---- Carte du morceau : dégradé violet vers la carte ----
  lv_obj_t *carte = creerZone(zone, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_size(carte, paysage ? lv_pct(48) : lv_pct(100), paysage ? lv_pct(100) : LV_SIZE_CONTENT);
  lv_obj_set_style_radius(carte, uiPx(14), 0);
  lv_obj_set_style_bg_opa(carte, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(carte, lv_color_mix(lv_color_hex(0xBF5AF2), lv_color_hex(COUL_CARTE), 110), 0);
  lv_obj_set_style_bg_grad_color(carte, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_grad_dir(carte, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_pad_all(carte, uiPx(10), 0);
  lv_obj_set_style_pad_row(carte, uiPx(2), 0);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  lv_obj_t *note = creerTexte(carte, uiGabarit().iconeGrande, 0xFFFFFF);
  lv_label_set_text(note, ICO_MUSIQUE);
  lv_obj_set_style_margin_bottom(note, uiPx(4), 0);
  lApp = creerTexte(carte, uiGabarit().mini, COUL_ACCENT);
  lTitre = creerTexte(carte, uiGabarit().titre, COUL_TEXTE);
  lArtiste = creerTexte(carte, uiGabarit().texte, COUL_TEXTE_2);
  lv_obj_t *ls[] = { lApp, lTitre, lArtiste };
  for (lv_obj_t *l : ls) {
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, l == lTitre ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(l, "");
  }

  // ---- Commandes ----
  lv_obj_t *cmds = creerZone(zone, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_height(cmds, LV_SIZE_CONTENT);
  if (paysage) lv_obj_set_flex_grow(cmds, 1);
  else         lv_obj_set_width(cmds, lv_pct(100));
  lv_obj_set_style_pad_row(cmds, uiPx(12), 0);
  lv_obj_set_style_pad_ver(cmds, uiPx(6), 0);
  lv_obj_set_flex_align(cmds, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *transport = creerZone(cmds, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(transport, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(transport, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_ver(transport, uiPx(5), 0);           // Place pour le contour de focus
  creerBouton(transport, LV_SYMBOL_PREV, uiPx(40), MUS_PRECEDENT, false);
  lv_obj_t *lecture = creerBouton(transport, LV_SYMBOL_PLAY, uiPx(54), MUS_LECTURE, true);
  icoLecture = lv_obj_get_child(lecture, 0);
  creerBouton(transport, LV_SYMBOL_NEXT, uiPx(40), MUS_SUIVANT, false);

  lv_obj_t *volume = creerZone(cmds, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(volume, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(volume, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(volume, uiPx(8), 0);
  lv_obj_set_style_pad_ver(volume, uiPx(5), 0);
  creerBouton(volume, LV_SYMBOL_MINUS, uiPx(32), MUS_VOL_MOINS, false);
  barreVol = lv_bar_create(volume);
  lv_obj_set_height(barreVol, uiPx(6));
  lv_obj_set_flex_grow(barreVol, 1);
  lv_bar_set_range(barreVol, 0, 100);
  lv_obj_set_style_bg_color(barreVol, lv_color_hex(COUL_CARTE), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(barreVol, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(barreVol, lv_color_hex(COUL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_radius(barreVol, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_radius(barreVol, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_remove_flag(barreVol, LV_OBJ_FLAG_CLICKABLE);
  creerBouton(volume, LV_SYMBOL_PLUS, uiPx(32), MUS_VOL_PLUS, false);

  lv_group_focus_obj(lecture);

  etatAffiche = -1;
  memset(&affiche, 0, sizeof(affiche));
  maj(nullptr);
  minuteur = lv_timer_create(maj, 250, nullptr);
}

void musiqueExit() {
  if (minuteur) lv_timer_delete(minuteur);
  minuteur = nullptr;
}

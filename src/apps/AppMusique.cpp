#include <Arduino.h>
#include <lvgl.h>
#include "../Ui.h"
#include "../Theme.h"
#include "../Langue.h"
#include "../Icones.h"
#include "../Musique.h"
#include "../Bluetooth.h"
#include "../Widgets.h"
#include <LovyanGFX.hpp>
#include <src/misc/cache/instance/lv_image_cache.h>

// =====================================================================================
//  Musique : télécommande de la musique du téléphone (via l'app Compagnon).
//  Précédent / lecture-pause (dans l'anneau de progression du morceau) / suivant, puis volume.
// =====================================================================================

static lv_obj_t   *lTitre, *lArtiste, *icoLecture, *anneauTemps, *lVol, *fond;
static lv_timer_t *minuteur = nullptr;
static EtatMusique affiche;               // Ce qui est à l'écran : on ne touche qu'aux changements
static int8_t      etatAffiche;           // 0 téléphone absent, 1 rien en lecture, 2 musique

// Pochette : le JPEG reçu, décodé une fois en RGB565 pour LVGL (tampons en PSRAM, gardés)
static const int   COTE = MUSIQUE_POCHETTE_COTE;
static lv_obj_t   *cadre, *image, *noteDefaut;
static uint8_t    *jpeg    = nullptr;
static uint16_t   *pixels  = nullptr;
static lv_image_dsc_t dscPochette;
static uint32_t    versionPochette;
static bool        aPochette = false;
static lv_color_t  teintePochette;         // Couleur moyenne de la pochette : elle teinte le fond

static bool decoderPochette(const uint8_t *data, size_t taille) {
  static lgfx::LGFX_Sprite sprite;
  if (!sprite.getBuffer()) {
    sprite.setPsram(true);
    sprite.setColorDepth(16);
    if (!sprite.createSprite(COTE, COTE)) return false;
  }
  sprite.fillScreen(0);
  if (!sprite.drawJpg(data, taille, 0, 0, COTE, COTE)) return false;
  // LovyanGFX range ses pixels octets inversés (prêts pour l'écran) ; LVGL les veut dans l'ordre
  const uint16_t *src = (const uint16_t *)sprite.getBuffer();
  uint32_t r = 0, v = 0, b = 0;
  for (int i = 0; i < COTE * COTE; i++) {
    uint16_t p = __builtin_bswap16(src[i]);
    pixels[i] = p;
    r += p >> 11; v += (p >> 5) & 0x3F; b += p & 0x1F;
  }
  const int n = COTE * COTE;
  teintePochette = lv_color_make((r / n) << 3, (v / n) << 2, (b / n) << 3);
  return true;
}

static void majPochette(bool visible) {
  size_t taille = 0;
  if (jpeg && pixels && musiquePochette(versionPochette, jpeg, MUSIQUE_POCHETTE_MAX, taille)) {
    aPochette = taille > 0 && decoderPochette(jpeg, taille);
    if (aPochette) {
      lv_image_cache_drop(&dscPochette);
      lv_image_set_src(image, &dscPochette);
      lv_obj_invalidate(image);
    }
  }
  bool montre = visible && aPochette;
  lv_obj_set_hidden(image, !montre);
  lv_obj_set_hidden(noteDefaut, montre);
  lv_color_t t = montre ? teintePochette : lv_color_hex(COUL_ACCENT);
  lv_obj_set_style_bg_color(fond, lv_color_mix(t, lv_color_hex(COUL_FOND), montre ? 90 : 46), 0);
}

static lv_obj_t *creerTexte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

static void boutonCb(lv_event_t *e) {
  musiqueCommande((MusiqueCmd)(uintptr_t)lv_event_get_user_data(e));
}

// Bouton rond. Le principal est plein (accent) ; les autres n'ont qu'une icône, et un disque au focus
static lv_obj_t *creerBouton(lv_obj_t *parent, const char *symbole, int32_t cote, MusiqueCmd cmd, bool principal) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_remove_style_all(btn);
  lv_obj_set_size(btn, cote, cote);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(btn, principal ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_color(btn, lv_color_hex(COUL_ACCENT), 0);
  if (principal) {
    for (lv_state_t s : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {
      lv_obj_set_style_bg_color(btn, lv_color_white(), s);       // Focus : le disque devient blanc
    }
  } else {
    for (lv_state_t s : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {   // Focus : disque blanc, icône noire
      lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, s);
      lv_obj_set_style_bg_color(btn, lv_color_white(), s);
    }
  }
  // L'icône hérite sa couleur du bouton : elle passe au noir sur le disque blanc
  lv_obj_set_style_text_color(btn, lv_color_hex(principal ? 0x000000 : COUL_TEXTE), 0);
  for (lv_state_t s : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) lv_obj_set_style_text_color(btn, lv_color_black(), s);
  lv_obj_set_style_transform_scale(btn, 230, LV_STATE_PRESSED);
  lv_obj_set_style_transform_pivot_x(btn, cote / 2, 0);
  lv_obj_set_style_transform_pivot_y(btn, cote / 2, 0);

  lv_obj_t *ico = lv_label_create(btn);
  lv_obj_set_style_text_font(ico, uiGabarit().titre, 0);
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
    majTexte(lTitre, m.titre[0] ? m.titre : T("Sans titre", "Untitled"));
    majTexte(lArtiste, m.artiste);
  } else {
    majTexte(lTitre, etat == 0 ? T("Téléphone absent", "Phone not connected") : T("Rien en lecture", "Nothing playing"));
    majTexte(lArtiste, etat == 0 ? T("Ouvre l'app Compagnon", "Open the Companion app")
                                 : T("Lance une musique sur le téléphone", "Play music on your phone"));
  }
  bool lecture = (etat == 2) && m.lecture;
  if (etatAffiche != etat || affiche.lecture != lecture)
  {
    lv_label_set_text(icoLecture, lecture ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    lv_obj_set_style_translate_x(icoLecture, lecture ? 0 : uiPx(2), 0);   // Triangle recentré à l'œil
  }
  // L'anneau autour de lecture : où on en est dans le morceau (vide si sa durée est inconnue)
  int temps = (etat == 2 && m.duree) ? (int)((uint64_t)musiquePosition(m) * 1000 / m.duree) : 0;
  if (lv_arc_get_value(anneauTemps) != temps) lv_arc_set_value(anneauTemps, temps);
  if (etatAffiche != etat || affiche.vol != m.vol) {
    if (etat == 2) lv_label_set_text_fmt(lVol, LV_SYMBOL_VOLUME_MAX "  %u", m.vol);
    else           lv_label_set_text(lVol, LV_SYMBOL_VOLUME_MAX);
  }
  majPochette(etat == 2);
  affiche = m;
  affiche.lecture = lecture;
  etatAffiche = etat;
}

void musiqueCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  bool paysage = g.paysage;
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_pad_all(contenu, uiPx(4), 0);

  // Le fond : un aplat arrondi, teinté de la couleur de la pochette
  fond = creerZone(contenu, paysage ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_size(fond, lv_pct(100), lv_pct(100));
  lv_obj_set_style_radius(fond, uiPx(18), 0);
  lv_obj_set_style_bg_opa(fond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(fond, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_pad_all(fond, uiPx(8), 0);
  lv_obj_set_style_pad_hor(fond, uiPx(paysage ? 10 : 4), 0);
  lv_obj_set_style_pad_gap(fond, uiPx(paysage ? 12 : 4), 0);
  lv_obj_set_flex_align(fond, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // ---- Pochette (ou une note sur l'accent), coins arrondis ----
  int32_t cote = uiPx(paysage ? 108 : 104);
  cadre = creerZone(fond, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(cadre, cote, cote);
  lv_obj_set_style_radius(cadre, uiPx(14), 0);
  lv_obj_set_style_clip_corner(cadre, true, 0);
  lv_obj_set_style_bg_opa(cadre, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(cadre, lv_color_mix(lv_color_hex(COUL_ACCENT), lv_color_hex(COUL_FOND), 110), 0);

  noteDefaut = creerTexte(cadre, g.iconeGrande, COUL_TEXTE);
  lv_label_set_text(noteDefaut, ICO_MUSIQUE);
  lv_obj_add_flag(noteDefaut, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_center(noteDefaut);

  image = lv_image_create(cadre);
  lv_obj_add_flag(image, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_size(image, cote, cote);
  lv_image_set_inner_align(image, LV_IMAGE_ALIGN_STRETCH);    // 88 px reçus, mis à la taille du cadre
  lv_obj_set_hidden(image, true);

  if (!jpeg)   jpeg   = (uint8_t *)heap_caps_malloc(MUSIQUE_POCHETTE_MAX, MALLOC_CAP_SPIRAM);
  if (!pixels) pixels = (uint16_t *)heap_caps_malloc(COTE * COTE * 2, MALLOC_CAP_SPIRAM);
  memset(&dscPochette, 0, sizeof(dscPochette));
  dscPochette.header.magic  = LV_IMAGE_HEADER_MAGIC;
  dscPochette.header.cf     = LV_COLOR_FORMAT_RGB565;
  dscPochette.header.w      = COTE;
  dscPochette.header.h      = COTE;
  dscPochette.header.stride = COTE * 2;
  dscPochette.data          = (const uint8_t *)pixels;
  dscPochette.data_size     = COTE * COTE * 2;
  versionPochette = UINT32_MAX;                // Reprend la pochette actuelle à l'ouverture
  aPochette = false;

  // ---- À droite en paysage, dessous en portrait : titre, artiste, commandes ----
  lv_obj_t *col = creerZone(fond, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_size(col, paysage ? 0 : lv_pct(100), LV_SIZE_CONTENT);
  if (paysage) lv_obj_set_flex_grow(col, 1);
  lv_obj_set_style_pad_row(col, uiPx(paysage ? 0 : 2), 0);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lTitre   = creerTexte(col, g.titre, COUL_TEXTE);
  lArtiste = creerTexte(col, g.texte, COUL_TEXTE_2);
  lv_obj_t *ls[] = { lTitre, lArtiste };
  for (lv_obj_t *l : ls) {
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, l == lTitre ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(l, "");
  }
  lv_obj_set_height(lArtiste, lv_font_get_line_height(g.texte));   // Une ligne, "..." au bout

  // Précédent, lecture dans l'anneau du volume, suivant
  lv_obj_t *transport = creerZone(col, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(transport, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(transport, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_top(transport, uiPx(paysage ? 2 : 6), 0);
  creerBouton(transport, LV_SYMBOL_PREV, uiPx(36), MUS_PRECEDENT, false);

  lv_obj_t *dedans;
  anneauTemps = creerAnneau(transport, uiPx(paysage ? 58 : 66), &dedans);
  lv_obj_delete(dedans);
  lv_obj_set_style_arc_width(anneauTemps, uiPx(4), LV_PART_MAIN);
  lv_obj_set_style_arc_width(anneauTemps, uiPx(4), LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(anneauTemps, lv_color_mix(lv_color_white(), lv_color_hex(COUL_FOND), 40), LV_PART_MAIN);
  lv_obj_t *lecture = creerBouton(anneauTemps, LV_SYMBOL_PLAY, uiPx(paysage ? 44 : 50), MUS_LECTURE, true);
  lv_obj_center(lecture);
  icoLecture = lv_obj_get_child(lecture, 0);

  creerBouton(transport, LV_SYMBOL_NEXT, uiPx(36), MUS_SUIVANT, false);

  // Volume : -  [haut-parleur 60]  +
  lv_obj_t *volume = creerZone(col, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(volume, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(volume, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  creerBouton(volume, LV_SYMBOL_MINUS, uiPx(paysage ? 30 : 34), MUS_VOL_MOINS, false);
  lVol = creerTexte(volume, g.mini, COUL_TEXTE_2);
  lv_obj_set_width(lVol, uiPx(44));
  lv_obj_set_style_text_align(lVol, LV_TEXT_ALIGN_CENTER, 0);
  creerBouton(volume, LV_SYMBOL_PLUS, uiPx(paysage ? 30 : 34), MUS_VOL_PLUS, false);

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

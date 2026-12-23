#include <Arduino.h>
#include "../Langue.h"
#include "../App.h"
#include "../Ui.h"
#include "../Theme.h"
#include "../Widgets.h"
#include "../Icones.h"

// =====================================================================
//  App Jeux : la liste des jeux, chacun ouvert en sous-page.
//  Ajouter un jeu = une ligne dans "jeux" (le jeu gère lui-même l'encodeur).
// =====================================================================
void     snakeCreate(lv_obj_t *contenu);
void     snakeExit();
uint16_t snakeRecord();
void     casseCreate(lv_obj_t *contenu);
void     casseExit();
uint16_t casseRecord();
void     esquiveCreate(lv_obj_t *contenu);
void     esquiveExit();
uint16_t esquiveRecord();
void     duelCreate(lv_obj_t *contenu);
void     duelExit();
uint16_t duelRecord();
void     tanksCreate(lv_obj_t *contenu);
void     tanksExit();
uint16_t tanksRecord();
void     rallyeCreate(lv_obj_t *contenu);
void     rallyeExit();
uint16_t rallyeRecord();

struct Jeu {
  const char *nom;
  const char *icone;
  uint32_t    couleur;
  void      (*onCreate)(lv_obj_t *);
  void      (*onExit)();
  uint16_t  (*record)();                  // nullptr : le jeu n'a pas de record
};

static const Jeu jeux[] = {
  { "Snake", ICO_SERPENT, 0x30D158, snakeCreate, snakeExit, snakeRecord },
  { "Briques",       ICO_BRIQUES, 0xFF9F0A, casseCreate, casseExit, casseRecord },
  { "Esquive",       ICO_FUSEE,   0x64D2FF, esquiveCreate, esquiveExit, esquiveRecord },
  { "Duel",          ICO_RAQUETTE, 0xBF5AF2, duelCreate, duelExit, duelRecord },
  { "Tanks",         ICO_EXPLOSION, 0xFFD60A, tanksCreate, tanksExit, tanksRecord },
  { "Rallye",        ICO_VOITURE,  0xFF375F, rallyeCreate, rallyeExit, rallyeRecord },
};
static const uint8_t NB_JEUX = sizeof(jeux) / sizeof(jeux[0]);

static uint8_t   dernier = 0;             // Jeu à reprendre en focus au retour
static lv_obj_t *pages[NB_JEUX];
static lv_obj_t *points[NB_JEUX];

static void jeuCb(lv_event_t *e) {
  dernier = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  uiOuvrirPage(jeux[dernier].nom, jeux[dernier].onCreate, jeux[dernier].onExit);
}

// Repères de page : celui du jeu affiché est allongé, à sa couleur
static void majPoints(uint8_t actif) {
  for (uint8_t i = 0; i < NB_JEUX; i++) {
    bool a = i == actif;
    lv_obj_set_size(points[i], uiPx(4), uiPx(a ? 14 : 4));
    lv_obj_set_style_bg_color(points[i], lv_color_hex(a ? jeux[i].couleur : COUL_TEXTE_2), 0);
  }
}

static void focusCb(lv_event_t *e) {
  majPoints((uint8_t)(uintptr_t)lv_event_get_user_data(e));
}

static lv_obj_t *texte(lv_obj_t *parent, const lv_font_t *police, lv_color_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, couleur, 0);
  return l;
}

// Un jeu par écran, comme sur une montre : fond à sa couleur, grande pastille, nom, record
static lv_obj_t *creerPageJeu(lv_obj_t *parent, uint8_t i) {
  const Gabarit &g = uiGabarit();
  const Jeu &j = jeux[i];
  lv_color_t c = lv_color_hex(j.couleur);
  bool pay = g.paysage;

  lv_obj_t *p = lv_button_create(parent);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, lv_pct(100), lv_pct(100));
  lv_obj_set_style_radius(p, uiPx(18), 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, lv_color_mix(c, lv_color_hex(COUL_FOND), 40), 0);
  lv_obj_set_style_pad_all(p, uiPx(10), 0);
  lv_obj_set_flex_flow(p, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(p, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(p, jeuCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  lv_obj_add_event_cb(p, focusCb, LV_EVENT_FOCUSED, (void *)(uintptr_t)i);

  int32_t cote = uiPx(pay ? 76 : 88);
  lv_obj_t *rond = lv_obj_create(p);
  lv_obj_remove_style_all(rond);
  lv_obj_set_size(rond, cote, cote);
  lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rond, c, 0);
  lv_obj_remove_flag(rond, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *ico = texte(rond, g.iconeGrande, lv_color_white());
  lv_label_set_text(ico, j.icone);
  lv_obj_center(ico);

  lv_obj_t *col = lv_obj_create(p);
  lv_obj_remove_style_all(col);
  lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, uiPx(4), 0);
  lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(col, LV_OBJ_FLAG_SCROLLABLE);

  lv_label_set_text(texte(col, g.grande, lv_color_hex(COUL_TEXTE)), j.nom);

  if (j.record) {
    uint16_t r = j.record();
    lv_obj_t *ligne = lv_obj_create(col);          // "Record" en gris, le nombre en blanc
    lv_obj_remove_style_all(ligne);
    lv_obj_set_size(ligne, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(ligne, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ligne, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(ligne, uiPx(6), 0);
    lv_obj_remove_flag(ligne, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *rec = texte(ligne, g.texte, lv_color_hex(COUL_TEXTE_2));
    if (r) {
      lv_label_set_text(rec, T("Record", "Best"));
      lv_label_set_text_fmt(texte(ligne, g.titre, lv_color_hex(COUL_TEXTE)), "%u", r);
    } else {
      lv_label_set_text(rec, T("Aucun record", "No record yet"));
    }
  }

  // "Jouer" : une pilule à la couleur du jeu
  lv_obj_t *jouer = lv_obj_create(col);
  lv_obj_remove_style_all(jouer);
  lv_obj_set_size(jouer, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_radius(jouer, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(jouer, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(jouer, c, 0);
  lv_obj_set_style_pad_hor(jouer, uiPx(18), 0);
  lv_obj_set_style_pad_ver(jouer, uiPx(6), 0);
  lv_obj_set_style_margin_top(jouer, uiPx(8), 0);
  lv_obj_remove_flag(jouer, LV_OBJ_FLAG_CLICKABLE);
  lv_label_set_text_fmt(texte(jouer, g.texte, lv_color_black()), LV_SYMBOL_PLAY "  %s", T("Jouer", "Play"));
  return p;
}

void jeuxCreate(lv_obj_t *contenu) {
  lv_obj_set_style_pad_all(contenu, uiPx(4), 0);
  lv_obj_set_style_pad_right(contenu, uiPx(14), 0);   // Place pour les repères de page
  lv_obj_set_style_pad_row(contenu, uiPx(8), 0);
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);
  for (uint8_t i = 0; i < NB_JEUX; i++) pages[i] = creerPageJeu(contenu, i);

  lv_obj_t *ecran = lv_obj_get_parent(contenu);
  lv_obj_t *col = lv_obj_create(ecran);
  lv_obj_remove_style_all(col);
  lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, uiPx(4), 0);
  lv_obj_add_flag(col, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);
  for (uint8_t i = 0; i < NB_JEUX; i++) {
    points[i] = lv_obj_create(col);
    lv_obj_remove_style_all(points[i]);
    lv_obj_set_style_radius(points[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(points[i], LV_OPA_COVER, 0);
  }
  lv_obj_align(col, LV_ALIGN_RIGHT_MID, -uiPx(4), uiPx(10));

  if (dernier >= NB_JEUX) dernier = 0;
  lv_obj_update_layout(ecran);
  lv_obj_scroll_to_view(pages[dernier], LV_ANIM_OFF);
  lv_group_focus_obj(pages[dernier]);                 // Retour d'un jeu : on y revient
  majPoints(dernier);
}

void jeuxExit() {
  dernier = 0;                            // Nouvelle ouverture depuis le menu : en haut de la liste
}

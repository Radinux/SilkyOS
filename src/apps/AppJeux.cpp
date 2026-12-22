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
};
static const uint8_t NB_JEUX = sizeof(jeux) / sizeof(jeux[0]);

static uint8_t   dernier = 0;             // Jeu à reprendre en focus au retour
static lv_obj_t *boutons[NB_JEUX];

static void jeuCb(lv_event_t *e) {
  dernier = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  uiOuvrirPage(jeux[dernier].nom, jeux[dernier].onCreate, jeux[dernier].onExit);
}

// Une carte par jeu : pastille colorée, nom, record. Pas de chevron : en portrait il ne
// reste qu'environ 75 px pour le texte, on les garde pour le record
static lv_obj_t *creerCarteJeu(lv_obj_t *parent, uint8_t i) {
  const Jeu &j = jeux[i];
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(btn);
  lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(btn, uiPx(8), 0);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

  int32_t cote = uiPx(32);
  lv_obj_t *pastille = lv_obj_create(btn);
  lv_obj_remove_style_all(pastille);
  lv_obj_set_size(pastille, cote, cote);
  lv_obj_set_style_radius(pastille, cote * 30 / 100, 0);
  lv_obj_set_style_bg_color(pastille, lv_color_hex(j.couleur), 0);
  lv_obj_set_style_bg_opa(pastille, LV_OPA_COVER, 0);
  lv_obj_remove_flag(pastille, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *ico = lv_label_create(pastille);
  lv_label_set_text(ico, j.icone);
  lv_obj_set_style_text_font(ico, uiGabarit().icone, 0);
  lv_obj_set_style_text_color(ico, lv_color_white(), 0);
  lv_obj_center(ico);

  lv_obj_t *textes = lv_obj_create(btn);
  lv_obj_remove_style_all(textes);
  lv_obj_set_flex_grow(textes, 1);
  lv_obj_set_width(textes, 1);                    // La place qui reste, pas plus
  lv_obj_set_height(textes, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(textes, LV_FLEX_FLOW_COLUMN);
  lv_obj_remove_flag(textes, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t *nom = lv_label_create(textes);
  lv_label_set_text(nom, j.nom);
  lv_obj_set_width(nom, lv_pct(100));
  lv_label_set_long_mode(nom, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_font(nom, uiGabarit().titre, 0);

  if (j.record) {
    lv_obj_t *rec = lv_label_create(textes);
    uint16_t r = j.record();
    if (r) lv_label_set_text_fmt(rec, T("Record %u", "Best %u"), r);
    else   lv_label_set_text(rec, T("Aucun record", "No record yet"));
    lv_obj_set_width(rec, lv_pct(100));           // Passe à la ligne plutôt que d'être coupé
    lv_obj_set_style_text_font(rec, uiGabarit().mini, 0);
    lv_obj_set_style_text_color(rec, lv_color_hex(COUL_TEXTE_2), 0);
  }

  lv_obj_add_event_cb(btn, jeuCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  return btn;
}

void jeuxCreate(lv_obj_t *contenu) {
  for (uint8_t i = 0; i < NB_JEUX; i++) boutons[i] = creerCarteJeu(contenu, i);
  if (dernier < NB_JEUX) lv_group_focus_obj(boutons[dernier]);   // Retour d'un jeu
}

void jeuxExit() {
  dernier = 0;                            // Nouvelle ouverture depuis le menu : en haut de la liste
}

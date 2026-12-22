#include <Arduino.h>
#include "../Langue.h"
#include "../App.h"
#include "../Ui.h"
#include "../Display.h"
#include "../Lvgl.h"
#include "../Storage.h"

// ---------- Réglages de la lampe ----------
// Paliers de rétroéclairage (0-255) : la molette passe de l'un à l'autre
static const uint8_t NIVEAUX[]  = { 10, 20, 40, 70, 110, 160, 210, 255 };
static const uint8_t NB_NIVEAUX = sizeof(NIVEAUX) / sizeof(NIVEAUX[0]);

struct Mode {
  const char *nom;
  uint32_t    couleur;
};

static const Mode MODES[] = {
  { "Blanc", 0xFFFFFF },
  { "Chaud", 0xFFC98A },     // Blanc chaud, plus doux pour les yeux
  { "Rouge", 0xFF1A00 },     // Garde la vision de nuit
  { "SOS",   0xFFFFFF },     // Clignote en morse : ... --- ...
};

static const char *modeNom(uint8_t m) {
  static const char *EN[] = { "White", "Warm", "Red", "SOS" };
  return langueAnglais() ? EN[m] : MODES[m].nom;
}
static const uint8_t NB_MODES = sizeof(MODES) / sizeof(MODES[0]);
static const uint8_t MODE_SOS = 3;

// Morse SOS en "unités" : allumé, éteint, allumé, éteint... (on commence allumé)
// Point = 1 allumé, trait = 3 allumé, 1 éteint entre signes, 3 entre lettres, 7 à la fin
static const uint8_t  SOS[]     = { 1, 1, 1, 1, 1, 3,     // S  ...
                                    3, 1, 3, 1, 3, 3,     // O  ---
                                    1, 1, 1, 1, 1, 7 };   // S  ...
static const uint8_t  NB_SOS    = sizeof(SOS);
static const uint16_t UNITE_SOS = 200;                    // ms

// ---------- État : gardé d'une ouverture à l'autre ----------
static uint8_t niveau = NB_NIVEAUX - 1;    // Pleine puissance au premier lancement
static uint8_t mode   = 0;

// ---------- Affichage ----------
static lv_obj_t   *lampe = nullptr, *bulle;
static lv_timer_t *timerLampe = nullptr;
static uint8_t     etapeSos;
static uint32_t    debutEtape;

static void appliquerCouleur(bool allumee) {
  lv_obj_set_style_bg_color(lampe, lv_color_hex(allumee ? MODES[mode].couleur : 0x000000), 0);
}

// Petite bulle en bas : apparaît à chaque changement, puis s'efface toute seule
static void montrerBulle(const char *texte, uint32_t delaiMs) {
  lv_label_set_text(bulle, texte);
  lv_anim_delete(bulle, nullptr);            // Annule un effacement déjà en cours
  lv_obj_set_style_opa(bulle, LV_OPA_COVER, 0);
  lv_obj_fade_out(bulle, 400, delaiMs);
}

static void montrerEtat() {
  char texte[24];
  snprintf(texte, sizeof(texte), "%s  %d %%", modeNom(mode), NIVEAUX[niveau] * 100 / 255);
  montrerBulle(texte, 1200);
}

// ---------- Boucle : molette, clic et clignotement SOS ----------
static void boucle(lv_timer_t *) {
  // Molette : intensité
  int32_t r = lvglPopRotation();
  if (r != 0) {
    int32_t n = (int32_t)niveau + r;
    if (n < 0)               n = 0;
    if (n > NB_NIVEAUX - 1)  n = NB_NIVEAUX - 1;
    if (n != niveau) {
      niveau = n;
      displaySetBrightness(NIVEAUX[niveau]);
    }
    montrerEtat();                           // Même en butée : on voit qu'on est au max/min
  }

  // Clic : mode suivant
  if (lvglPopClic()) {
    mode       = (mode + 1) % NB_MODES;
    etapeSos   = 0;
    debutEtape = millis();
    appliquerCouleur(true);
    montrerEtat();
  }

  // SOS : on avance dans la séquence morse
  if (mode == MODE_SOS && millis() - debutEtape >= (uint32_t)SOS[etapeSos] * UNITE_SOS) {
    etapeSos   = (etapeSos + 1) % NB_SOS;
    debutEtape = millis();
    appliquerCouleur(etapeSos % 2 == 0);    // Étapes paires = allumé
  }

  lvglGarderEveille();                       // Une lampe ne s'éteint pas toute seule !
}

// ---------- API de l'app ----------
void lampeCreate(lv_obj_t *) {
  // Plein écran sur le calque supérieur, mais SOUS la barre d'état, la barre d'appui
  // et les alertes (index 0) : on voit toujours l'heure, la batterie et l'appui long.
  lampe = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(lampe);
  lv_obj_set_size(lampe, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_opa(lampe, LV_OPA_COVER, 0);
  lv_obj_remove_flag(lampe, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(lampe, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_move_to_index(lampe, 0);

  // Bulle d'information, lisible sur toutes les couleurs
  bulle = lv_label_create(lampe);
  lv_obj_set_style_text_font(bulle, uiGabarit().texte, 0);
  lv_obj_set_style_text_color(bulle, lv_color_white(), 0);
  lv_obj_set_style_text_align(bulle, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_bg_color(bulle, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(bulle, LV_OPA_60, 0);
  lv_obj_set_style_radius(bulle, uiPx(16), 0);
  lv_obj_set_style_pad_hor(bulle, uiPx(14), 0);
  lv_obj_set_style_pad_ver(bulle, uiPx(8), 0);
  lv_obj_align(bulle, LV_ALIGN_BOTTOM_MID, 0, -uiPx(24));

  etapeSos   = 0;
  debutEtape = millis();
  appliquerCouleur(true);
  displaySetBrightness(NIVEAUX[niveau]);
  montrerBulle(T("Molette : intensite\nClic : mode", "Wheel: brightness\nClick: mode"), 2500);

  lvglCaptureEncodeur(true);                 // Molette et clic sont à nous
  timerLampe = lv_timer_create(boucle, 20, nullptr);
}

void lampeExit() {
  lvglCaptureEncodeur(false);                // On rend l'encodeur à LVGL
  if (timerLampe) { lv_timer_delete(timerLampe); timerLampe = nullptr; }
  if (lampe)      { lv_obj_delete(lampe); lampe = nullptr; }   // Supprime aussi les animations
  displaySetBrightness(reglages.luminosite); // Retour à la luminosité choisie dans Réglages
}

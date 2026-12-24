#include <Arduino.h>
#include <lvgl.h>
#include <esp_heap_caps.h>
#include "Config.h"
#include "Display.h"
#include "Encoder.h"
#include "Button.h"
#include "Lvgl.h"
#include "Theme.h"
#include "Storage.h"

static const int LIGNES_BUFFER = 80;     // Bandes de 80 lignes (150 en portrait) : 120 laissait trop peu de RAM au WiFi
static lv_display_t *disp   = nullptr;
static lv_group_t   *groupe = nullptr;

// ---------- Horloge et affichage ----------
static uint32_t tickMillis() { return millis(); }

// Capture d'écran (outil de diagnostic) : pendant un rendu complet, chaque bande envoyée
// à l'écran est aussi recopiée dans une image entière, en PSRAM
static uint16_t *imageCapture = nullptr;

// La dalle ne tourne pas. Réglage 0 = portrait habituel (dalle vue à 180°) : miroir
// horizontal par la dalle + lignes rangées à l'envers ici, sans calcul. 1 et 3 = paysages,
// quart de tour calculé par LVGL. 2 = portrait retourné, la dalle telle quelle.
struct Orientation { lv_display_rotation_t rotation; bool miroir; };
static const Orientation ORIENTATIONS[4] = {
  { LV_DISPLAY_ROTATION_0,   true  },
  { LV_DISPLAY_ROTATION_90,  false },
  { LV_DISPLAY_ROTATION_0,   false },
  { LV_DISPLAY_ROTATION_270, false },
};
static bool lignesInversees = false;

static void appliquerOrientation(uint8_t rotation) {
  const Orientation &o = ORIENTATIONS[rotation & 3];
  displaySetMiroir(o.miroir);
  lignesInversees = o.miroir;
  lv_display_set_rotation(disp, o.rotation);
}

// Anti-tearing : LVGL rend par bandes, mais les bandes ne partent plus une à une vers la dalle
// (elle se rafraîchit pendant ce temps : image en escalier). Elles s'assemblent dans une image
// complète en PSRAM, dans le sens de la dalle, puis les lignes modifiées partent d'un seul coup,
// au moment où le balayage n'est pas sur elles : l'écriture (~17 µs/ligne) va plus vite que
// lui (~49 µs/ligne) et dans le même sens, elle ne le croise donc jamais.
static uint16_t *ombre = nullptr;
static int32_t   ombreW = 0, ombreH = 0, sale1 = INT32_MAX, sale2 = -1;

// Mesure (diag p) : temps de rendu, d'attente du balayage et d'envoi, cumulés
static uint32_t debutImage, cumRendu, cumAttente, cumEnvoi, nbImages, cumLignes;
static int lMin = 9999, lMax = -1, nbLect;
static uint32_t cumCopie;
static void debutRendu(lv_event_t *) { debutImage = micros(); }


static void flushCb(lv_display_t *d, const lv_area_t *area, uint8_t *px) {
  int32_t w = lv_area_get_width(area), h = lv_area_get_height(area);
  if (imageCapture) {                // La capture garde l'image telle que LVGL la voit
    int32_t largeur = lv_display_get_horizontal_resolution(d);
    for (int32_t y = 0; y < h; y++) {
      memcpy(imageCapture + (area->y1 + y) * largeur + area->x1, px + y * w * 2, w * 2);
    }
  }
  lv_display_rotation_t rot = lv_display_get_rotation(d);
  lv_area_t a = *area;               // Zone dans le repère de la dalle
  if (rot != LV_DISPLAY_ROTATION_0) lv_display_rotate_area(d, &a);
  if (lignesInversees) { int32_t y1 = a.y1; a.y1 = ombreH - 1 - a.y2; a.y2 = ombreH - 1 - y1; }

  if (!ombre) {                      // Pas de PSRAM : envoi direct, comme avant
    displayFlush(a.x1, a.y1, lv_area_get_width(&a), lv_area_get_height(&a), (uint16_t *)px);
    lv_display_flush_ready(d);
    return;
  }
  uint32_t tc = micros();
  uint16_t *dest = ombre + a.y1 * ombreW + a.x1;
  if (rot != LV_DISPLAY_ROTATION_0) {
    lv_draw_sw_rotate(px, dest, w, h, w * 2, ombreW * 2, rot, LV_COLOR_FORMAT_RGB565);
  } else if (lignesInversees) {      // Dernière ligne de la bande en haut de la zone
    for (int32_t y = 0; y < h; y++) memcpy(dest + (h - 1 - y) * ombreW, px + y * w * 2, w * 2);
  } else {
    for (int32_t y = 0; y < h; y++) memcpy(dest + y * ombreW, px + y * w * 2, w * 2);
  }
  cumCopie += micros() - tc;
  sale1 = min(sale1, (int32_t)a.y1);
  sale2 = max(sale2, (int32_t)a.y2);

  if (lv_display_flush_is_last(d)) { // Fin du rendu : les lignes touchées, en une rafale
    uint32_t t0 = micros();          // Attend que le balayage sorte de la zone (≤ 1 image)
    // On peut partir dès que le balayage est avant la zone, ou assez loin dedans pour que
    // l'écriture, plus rapide, ne le rattrape pas avant la fin : ~60 % de la zone, + marge.
    int32_t seuil = sale1 + (sale2 - sale1 + 1) * 2 / 3 + 6;
    while (micros() - t0 < 20000) {
      int l = displayLigneBalayage();
      lMin = min(lMin, l); lMax = max(lMax, l); nbLect++;
      if (l < sale1 || l > seuil) break;
    }
    uint32_t t1 = micros();
    displayFlush(0, sale1, ombreW, sale2 - sale1 + 1, ombre + sale1 * ombreW);
    uint32_t t2 = micros();
    cumRendu += t0 - debutImage; cumAttente += t1 - t0; cumEnvoi += t2 - t1;
    cumLignes += sale2 - sale1 + 1; nbImages++;
    sale1 = INT32_MAX;
    sale2 = -1;
  }
  lv_display_flush_ready(d);
}

// ---------- État des entrées ----------
static ButtonTracker bouton;

static bool     evtRetour        = false;
static bool     evtMenu          = false;
static int32_t  evtScroll        = 0;
static bool     presse           = false;
static uint32_t debutAppui       = 0;

static bool     enVeille         = false;
static bool     evtReveil        = false;
static uint32_t derniereActivite = 0;

static bool     capture          = false;

// Entrées simulées (outil de diagnostic, par le port série)
static volatile int32_t simRotation = 0;
static volatile bool    simClic     = false;
static int32_t  evtRotation      = 0;
static int32_t  evtRoue          = 0;
static bool     evtClic          = false;

// ---------- Outils de navigation ----------
// Un objet est-il caché, lui ou l'un de ses parents ?
static bool estCache(lv_obj_t *o) {
  for (; o; o = lv_obj_get_parent(o)) {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return true;
  }
  return false;
}

// Le focus est-il sur le premier (ou le dernier) widget VISIBLE du groupe ?
static bool focusAuBout(bool fin) {
  lv_obj_t *focus = lv_group_get_focused(groupe);
  uint32_t n = lv_group_get_obj_count(groupe);

  for (uint32_t k = 0; k < n; k++) {
    lv_obj_t *o = lv_group_get_obj_by_index(groupe, fin ? n - 1 - k : k);
    if (!estCache(o)) return o == focus;    // Premier widget visible depuis ce bout
  }
  return true;
}

// La page qui contient le focus peut-elle encore défiler dans ce sens ?
static bool peutDefiler(bool versBas) {
  lv_obj_t *focus = lv_group_get_focused(groupe);
  if (!focus) return false;

  // On remonte jusqu'au premier parent défilable : la zone de contenu de l'écran
  for (lv_obj_t *o = lv_obj_get_parent(focus); o; o = lv_obj_get_parent(o)) {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE)) {
      return versBas ? lv_obj_get_scroll_bottom(o) > 0 : lv_obj_get_scroll_top(o) > 0;
    }
  }
  return false;
}

// Le focus est-il dans une liste "aimantée" (molette du menu) ? Elle reçoit alors les crans
// bruts (lvglPopRoue) et fait défiler elle-même, selon la vitesse de rotation.
// Vitesse de rotation dans les listes à focus (Réglages...), en crans/s, lissée
static float    vitesseFocus = 0;
static uint32_t dernierCranFocus = 0;

// Une page qui défile ou un écran qui arrive : on attend. Les animations sans rapport
// (titre qui défile en boucle, barre de volume...) ne bloquent pas la molette.
static bool defilementEnCours() {
  lv_obj_t *focus = lv_group_get_focused(groupe);
  for (lv_obj_t *o = focus ? lv_obj_get_parent(focus) : nullptr; o; o = lv_obj_get_parent(o)) {
    if (lv_anim_get(o, nullptr)) return true;
  }
  return false;
}

static bool dansRoue() {
  lv_obj_t *focus = lv_group_get_focused(groupe);
  lv_obj_t *p = focus ? lv_obj_get_parent(focus) : nullptr;
  return p && (lv_obj_get_scroll_snap_y(p) == LV_SCROLL_SNAP_CENTER ||
               lv_obj_get_scroll_snap_x(p) == LV_SCROLL_SNAP_CENTER);
}

// ---------- Lecture de l'encodeur (appelée par LVGL) ----------
static void encoderReadCb(lv_indev_t *indev, lv_indev_data_t *data) {
  static bool relacherAuProchain = false;
  static bool longTraite = false;
  static bool avaler = false;      // Jette le geste qui a servi à réveiller l'écran

  int32_t diff = encoderGetDelta() + simRotation;
  simRotation = 0;
  bool enfonce = (digitalRead(ENCODER_PUSH_BUTTON) == LOW);
  ButtonTracker::State btn = bouton.update(enfonce);
  if (simClic) { btn.wasClicked = true; simClic = false; derniereActivite = millis(); }

  // ---- Activité : alimente le compteur de veille ----
  bool activite = (diff != 0) || btn.isPressed;
  if (activite) derniereActivite = millis();

  if (enVeille && activite) {
    evtReveil = true;
    avaler = true;
  }

  // ---- Geste de réveil : il rallume l'écran, et rien d'autre ----
  if (avaler) {
    data->enc_diff = 0;
    data->state = LV_INDEV_STATE_RELEASED;
    relacherAuProchain = false;
    presse = false;
    if (!btn.isPressed) avaler = false;   // Libéré seulement au relâchement du bouton
    return;
  }

  // ---- Rotation ----
  // Crans tournés pendant qu'une page défilait : gardés, et rejoués un par un à l'arrivée
  static int8_t    enAttente   = 0;
  lv_obj_t *focusActuel = lv_group_get_focused(groupe);
  if (enAttente && (capture || focusActuel == nullptr || lv_obj_get_screen(focusActuel) != lv_screen_active()))
    enAttente = 0;                            // Écran changé, jeu lancé : on oublie
  if (diff != 0 && enAttente != 0 && (diff > 0) != (enAttente > 0))
    enAttente = 0;                            // Changement de sens : on repart de zéro
  bool rejoue = false;
  if (diff == 0 && enAttente != 0 && !defilementEnCours()) {
    diff = enAttente > 0 ? 1 : -1;
    enAttente -= diff;
    rejoue = true;
  }

  if (capture) {
    // Un jeu a pris l'encodeur : les crans sont pour lui
    evtRotation += diff;
    diff = 0;
  } else if (dansRoue()) {
    // Molette du menu : elle gère elle-même les crans, selon la vitesse de rotation
    evtRoue += diff;
    diff = 0;
  } else if (lv_group_get_obj_count(groupe) == 0) {
    // Page sans widget focusable (Système, Infos WiFi...) : tout sert au défilement
    evtScroll += diff;
    diff = 0;
  } else if (diff != 0 && !lv_group_get_editing(groupe)) {
    // Tourner vite saute plusieurs widgets (jusqu'à 3 par cran), comme la molette du menu
    uint32_t maintenant = millis();
    uint32_t dt = maintenant - dernierCranFocus;
    float inst = (dt > 0 && dt < 300) ? 1000.0f * abs(diff) / dt : 0.0f;
    vitesseFocus = (dt >= 300) ? inst : vitesseFocus * 0.5f + inst * 0.5f;
    dernierCranFocus = maintenant;
    int gain = vitesseFocus > 25 ? 3 : vitesseFocus > 14 ? 2 : 1;

    // Un cran à la fois : ceux qui arrivent groupés attendent leur tour, comme pendant un défilement
    int32_t sens = (diff > 0) ? 1 : -1;
    if (gain == 1) enAttente = (int8_t)constrain(enAttente + diff - sens, -4, 4);
    diff = sens;
    bool versBas = (diff > 0);

    if (gain == 1 && defilementEnCours()) {
      // Pendant un défilement : le cran attend la fin (au plus 4 d'avance), puis il est rejoué
      enAttente = (int8_t)constrain(enAttente + diff, -4, 4);
      diff = 0;
    } else if (focusAuBout(versBas) && peutDefiler(versBas)) {
      // Au bout des widgets, mais il reste de la page à voir : on la fait défiler
      evtScroll += diff;
      diff = 0;
    } else if (gain > 1) {
      // Rapide : on avance nous-mêmes, sans reboucler au bout de la liste
      for (int i = 0; i < gain && !focusAuBout(versBas); i++) {
        if (versBas) lv_group_focus_next(groupe);
        else         lv_group_focus_prev(groupe);
      }
      diff = 0;
    } else if (rejoue && focusAuBout(versBas)) {
      diff = 0;                               // Un cran en attente ne fait pas reboucler la liste
      enAttente = 0;
    }
    // Sinon, LVGL déplace le focus, et reboucle au début ou à la fin si besoin
  }
  data->enc_diff = diff;

  // ---- Bouton ----
  if (btn.isPressed && !presse) debutAppui = millis();
  presse = btn.isPressed;

  // Moyen et long : pour notre framework, jamais transmis à LVGL
  if (btn.wasShortPressed) evtRetour = true;
  if (btn.isLongPressed && !longTraite) { longTraite = true; evtMenu = true; }
  if (!btn.isPressed) longTraite = false;

  // Clic court : pour le jeu qui a capturé l'encodeur, sinon clic synthétique pour LVGL
  if (capture) {
    if (btn.wasClicked) evtClic = true;
    data->state = LV_INDEV_STATE_RELEASED;
    relacherAuProchain = false;
  } else if (relacherAuProchain) {
    data->state = LV_INDEV_STATE_RELEASED;
    relacherAuProchain = false;
  } else if (btn.wasClicked) {
    data->state = LV_INDEV_STATE_PRESSED;
    relacherAuProchain = true;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

// ---------- Initialisation ----------
void lvglInit() {
  lv_init();
  lv_tick_set_cb(tickMillis);

  int32_t w = displayWidth();
  int32_t h = displayHeight();

  disp = lv_display_create(w, h);
  lv_display_set_flush_cb(disp, flushCb);
  lv_display_add_event_cb(disp, debutRendu, LV_EVENT_REFR_START, nullptr);

  // Buffer dimensionné sur le plus grand côté : valable en portrait ET en paysage
  int32_t cote  = (w > h) ? w : h;
  size_t taille = cote * LIGNES_BUFFER * sizeof(uint16_t);
  // Un seul tampon, envoi bloquant : l'envoi en DMA (deux tampons) figeait Silky
  void *buf = heap_caps_malloc(taille, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  lv_display_set_buffers(disp, buf, nullptr, taille, LV_DISPLAY_RENDER_MODE_PARTIAL);
  ombreW = w;
  ombreH = h;
  ombre = (uint16_t *)heap_caps_calloc(w * h, 2, MALLOC_CAP_SPIRAM);
  appliquerOrientation(reglages.rotation);

  themeInit();          // Palette sauvegardée + styles maison

  // Encodeur comme périphérique d'entrée, rattaché au groupe par défaut
  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_ENCODER);
  lv_indev_set_read_cb(indev, encoderReadCb);

  groupe = lv_group_create();
  lv_group_set_default(groupe);
  lv_group_set_focus_cb(groupe, themeFocusCb);
  lv_indev_set_group(indev, groupe);

  derniereActivite = millis();    // Le compte à rebours de veille démarre au boot
}

// ---------- API ----------
void lvglSetRotation(uint8_t rotation) {
  appliquerOrientation(rotation);    // Dalle (miroir) + LVGL (quart de tour), voir plus haut
  themeAdapter();                    // Marges et police du thème
}

bool     lvglPopRetour()    { bool e = evtRetour; evtRetour = false; return e; }
bool     lvglPopMenu()      { bool e = evtMenu;   evtMenu   = false; return e; }
int32_t  lvglPopScroll()    { int32_t d = evtScroll; evtScroll = 0; return d; }
bool     lvglBoutonPresse() { return presse; }
uint32_t lvglDebutAppui()   { return debutAppui; }

// ---------- Veille ----------
uint32_t lvglInactivite() { return millis() - derniereActivite; }

void lvglGarderEveille() { derniereActivite = millis(); }

void lvglSetVeille(bool v) {
  enVeille = v;
  if (!v) derniereActivite = millis();   // Au réveil, le compte à rebours repart de zéro
}

bool lvglPopReveil() { bool e = evtReveil; evtReveil = false; return e; }

// ---------- Capture (jeux) ----------
bool lvglCaptureActive() { return capture; }

void lvglCaptureEncodeur(bool active) {
  capture = active;
  evtRotation = 0;
  evtClic = false;
}

int32_t lvglPopRoue() { int32_t r = evtRoue; evtRoue = 0; return r; }
int32_t lvglPopRotation() { int32_t r = evtRotation; evtRotation = 0; return r; }
bool    lvglPopClic()     { bool c = evtClic; evtClic = false; return c; }

// ---------- Outil de diagnostic ----------
void lvglSimuler(int32_t crans, bool clic, bool retour, bool menu) {
  simRotation += crans;
  if (clic)   simClic   = true;
  if (retour) { evtRetour = true; derniereActivite = millis(); }
  if (menu)   { evtMenu   = true; derniereActivite = millis(); }
}

// Redessine tout l'écran en recopiant chaque bande, puis envoie l'image (RGB565) en hexadécimal :
// "CAPTURE largeur hauteur", des lignes "@@..." de 512 octets, puis "FIN CAPTURE".
// Chaque ligne part d'un seul Serial.write : les messages des autres tâches ne la coupent pas.
void lvglPerf() {
  if (nbImages) Serial.printf("[Perf] %lu images, rendu %lu us, attente %lu us, envoi %lu us, %lu lignes\n",
    (unsigned long)nbImages, (unsigned long)(cumRendu / nbImages), (unsigned long)(cumAttente / nbImages),
    (unsigned long)(cumEnvoi / nbImages), (unsigned long)(cumLignes / nbImages));
  Serial.printf("[Perf] RAM interne libre %u, plus grand bloc %u\n",
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  Serial.printf("[Perf] lignes lues %d..%d, %d lectures, copie %lu us/image\n", lMin, lMax, nbLect,
                (unsigned long)(nbImages ? cumCopie / nbImages : 0));
  cumCopie = 0;
  lMin = 9999; lMax = -1; nbLect = 0;
  cumRendu = cumAttente = cumEnvoi = nbImages = cumLignes = 0;
}

void lvglEnvoyerCapture() {
  int32_t w = lv_display_get_horizontal_resolution(disp);
  int32_t h = lv_display_get_vertical_resolution(disp);
  imageCapture = (uint16_t *)heap_caps_malloc(w * h * 2, MALLOC_CAP_SPIRAM);
  if (!imageCapture) { Serial.println("CAPTURE impossible (memoire)"); return; }

  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(disp);
  uint16_t *image = imageCapture;
  imageCapture = nullptr;

  Serial.printf("CAPTURE %ld %ld\n", (long)w, (long)h);
  static const char HEX_[] = "0123456789abcdef";
  const uint8_t *octets = (const uint8_t *)image;
  size_t total = w * h * 2;
  char ligne[2 + 1024 + 1];
  for (size_t i = 0; i < total; i += 512) {
    size_t n = (total - i < 512) ? total - i : 512;
    ligne[0] = '@'; ligne[1] = '@';
    for (size_t k = 0; k < n; k++) {
      ligne[2 + 2 * k]     = HEX_[octets[i + k] >> 4];
      ligne[2 + 2 * k + 1] = HEX_[octets[i + k] & 15];
    }
    ligne[2 + 2 * n] = '\n';
    Serial.write((const uint8_t *)ligne, 2 + 2 * n + 1);
  }
  Serial.println("FIN CAPTURE");
  heap_caps_free(image);
}

#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include <esp_heap_caps.h>
#include "../App.h"
#include "../Ui.h"
#include "../Widgets.h"
#include "../Lvgl.h"
#include "../Theme.h"
#include "../KitJeu.h"
#include "../Icones.h"

// ================= Plateau =================
static const int CASE_REF  = 8;           // Taille d'une case en pixels de référence (uiPx)
static const int MAX_COTE  = 40;          // Au plus 40 cases de côté
static const int MAX_CASES = MAX_COTE * MAX_COTE;

static int       tailleCase = CASE_REF;   // En pixels réels : suit la taille de l'écran
static size_t    tailleImage = 0;          // Octets alloués pour "pixels"
static int       cols, rows;              // Dimensions du plateau en cases
static int       largeurPx;               // Largeur de l'image en pixels
static uint16_t *pixels = nullptr;        // Image du plateau (RGB565), en PSRAM, allouée une fois
static const uint32_t COUL_JEU = 0x30D158;
static uint16_t  cFond[2], cCorps, cLevre, cTete, cFruit, cReflet, cTige, cOeil, cPupille;

// ================= Serpent =================
// File circulaire des cases occupées (une case = x + y * cols) : la tête avance, la queue suit
static uint16_t corps[MAX_CASES];
static uint16_t iTete, iQueue;
static uint8_t  occupe[MAX_CASES];        // 1 = case occupée par le serpent
static uint16_t fruit;
static uint8_t  dir;                      // 0 droite, 1 bas, 2 gauche, 3 haut
static int8_t   virages;                  // Virages demandés, pas encore appliqués

enum { PRET, JEU, PAUSE, PERDU };
static uint8_t  etat = PRET;
static uint16_t score, record;
static uint32_t periode, dernierPas;

static lv_obj_t   *canvas, *labelScore, *labelRecord, *boiteMessage;
static lv_timer_t *timerJeu = nullptr;

// ================= Record (espace NVS propre au jeu) =================
static void chargerRecord() {
  Preferences p;
  p.begin("snake", true);                 // true = lecture seule
  record = p.getUShort("record", 0);
  p.end();
}

static void sauverRecord() {
  Preferences p;
  p.begin("snake", false);
  p.putUShort("record", record);
  p.end();
}

// ================= Dessin =================
// Un rectangle de pixels [x0, x1[ × [y0, y1[
static void pave(int x0, int y0, int x1, int y1, uint16_t couleur) {
  for (int y = y0; y < y1; y++) {
    uint16_t *ligne = pixels + y * largeurPx;
    for (int x = x0; x < x1; x++) ligne[x] = couleur;
  }
}

// Le fond : un damier de deux verts sombres
static void fondCase(uint16_t c) {
  int cx = c % cols, cy = c / cols;
  pave(cx * tailleCase, cy * tailleCase, (cx + 1) * tailleCase, (cy + 1) * tailleCase, cFond[(cx + cy) & 1]);
}

// Un anneau du serpent : carré aux coins coupés, lèvre sombre en bas
static void segment(uint16_t c, uint16_t couleur) {
  int x0 = (c % cols) * tailleCase, y0 = (c / cols) * tailleCase, m = 1, T = tailleCase;
  for (int y = m; y < T - m; y++) {
    bool bordV = (y == m || y == T - m - 1);
    uint16_t col = (y == T - m - 1) ? cLevre : couleur;
    for (int x = m; x < T - m; x++) {
      if (bordV && (x == m || x == T - m - 1)) continue;
      pixels[(y0 + y) * largeurPx + x0 + x] = col;
    }
  }
}

// La jonction entre deux anneaux voisins : le serpent paraît d'un seul tenant
static void pont(uint16_t a, uint16_t b) {
  int ax = a % cols, ay = a / cols, bx = b % cols, by = b / cols, m = 1, T = tailleCase;
  if (ay == by) {                          // Côte à côte
    int x0 = min(ax, bx) * T + T / 2, x1 = max(ax, bx) * T + T / 2, y0 = ay * T;
    pave(x0, y0 + m, x1, y0 + T - m - 1, cCorps);
    pave(x0, y0 + T - m - 1, x1, y0 + T - m, cLevre);
  } else {                                 // L'un sur l'autre
    int y0 = min(ay, by) * T + T / 2, y1 = max(ay, by) * T + T / 2, x0 = ax * T;
    pave(x0 + m, y0, x0 + T - m, y1, cCorps);
  }
}

// La tête : plus claire, deux yeux tournés vers l'avant
static void tete(uint16_t c) {
  segment(c, cTete);
  int x0 = (c % cols) * tailleCase, y0 = (c / cols) * tailleCase, T = tailleCase, m = 1;
  int e = max(2, T / 4);
  auto px = [&](int u, int v, uint16_t col) {      // u vers l'avant, v en travers
    int x, y;
    switch (dir) {
      case 0:  x = u;         y = v;         break;
      case 1:  x = T - 1 - v; y = u;         break;
      case 2:  x = T - 1 - u; y = T - 1 - v; break;
      default: x = v;         y = T - 1 - u; break;
    }
    pixels[(y0 + y) * largeurPx + x0 + x] = col;
  };
  int u0 = T - m - e - 1;
  int vs[2] = { m, T - m - e };
  for (int v0 : vs) {
    for (int u = 0; u < e; u++) for (int v = 0; v < e; v++) px(u0 + u, v0 + v, cOeil);
    px(u0 + e - 1, v0 == m ? v0 + e - 1 : v0, cPupille);
  }
}

// Le fruit : un rond rouge, un reflet et une tige
static void dessinerFruit() {
  int x0 = (fruit % cols) * tailleCase, y0 = (fruit / cols) * tailleCase, T = tailleCase;
  float c = (T - 1) / 2.0f, r = T / 2.0f - 0.6f;
  for (int y = 1; y < T; y++)
    for (int x = 0; x < T; x++)
      if ((x - c) * (x - c) + (y - c - 0.5f) * (y - c - 0.5f) <= r * r) pixels[(y0 + y) * largeurPx + x0 + x] = cFruit;
  pixels[(y0 + T / 3 + 1) * largeurPx + x0 + T / 3] = cReflet;
  pixels[y0 * largeurPx + x0 + T / 2] = cTige;
  pixels[(y0 + 1) * largeurPx + x0 + T / 2 + 1] = cTige;
}

static void majScore() {
  lv_label_set_text_fmt(labelScore, "%u", score);
  lv_label_set_text_fmt(labelRecord, "%u", record);
}

static void afficherMessage(const char *texte) {
  kitMessageTexte(boiteMessage, texte);
}

// ================= Logique du jeu =================
static void placerFruit() {
  if (score + 3 >= (uint16_t)(cols * rows)) return;     // Plateau plein : partie gagnée !
  do { fruit = random(cols * rows); } while (occupe[fruit]);
  dessinerFruit();
}

static void nouvellePartie() {
  memset(occupe, 0, sizeof(occupe));
  for (int c = 0; c < cols * rows; c++) fondCase(c);

  // Un serpent de 3 cases au milieu, tourné vers la droite
  int cx = cols / 2, cy = rows / 2;
  iQueue = 0;
  iTete  = 2;
  for (int i = 0; i < 3; i++) {
    uint16_t c = (cx - 2 + i) + cy * cols;
    corps[i] = c;
    occupe[c] = 1;
  }
  dir = 0;
  segment(corps[0], cCorps);
  segment(corps[1], cCorps);
  pont(corps[0], corps[1]);
  pont(corps[1], corps[2]);
  tete(corps[2]);

  virages = 0;
  score = 0;
  periode = 160;                          // ms entre deux pas : ça accélérera
  placerFruit();
  majScore();
  lv_obj_invalidate(canvas);
}

// Avance d'une case. Renvoie false si le serpent meurt.
static bool avancer() {
  // Un seul virage par pas : impossible de faire demi-tour d'un coup
  if (virages > 0)      { dir = (dir + 1) % 4; virages--; }
  else if (virages < 0) { dir = (dir + 3) % 4; virages++; }

  uint16_t t = corps[iTete];
  int x = t % cols, y = t / cols;
  switch (dir) {
    case 0:  x++; break;
    case 1:  y++; break;
    case 2:  x--; break;
    default: y--; break;
  }
  if (x < 0 || y < 0 || x >= cols || y >= rows) return false;    // Mur !

  uint16_t n = x + y * cols;
  bool mange = (n == fruit);

  // La queue avance AVANT le test de collision : on a le droit d'entrer
  // dans la case qu'elle est en train de libérer
  if (!mange) {
    uint16_t q = corps[iQueue];
    occupe[q] = 0;
    fondCase(q);
    iQueue = (iQueue + 1) % MAX_CASES;
    uint16_t nq = corps[iQueue];           // La nouvelle queue, sans le bout de jonction
    fondCase(nq);
    segment(nq, cCorps);
    pont(nq, corps[(iQueue + 1) % MAX_CASES]);
  }
  if (occupe[n]) return false;                                  // Il se mord la queue !
  if (mange) fondCase(n);                 // Le fruit déborde un peu de la tête : on l'efface en entier

  uint16_t avant = corps[(iTete + MAX_CASES - 1) % MAX_CASES];
  segment(t, cCorps);                     // L'ancienne tête devient du corps
  if (avant != t && occupe[avant]) pont(avant, t);
  pont(t, n);
  iTete = (iTete + 1) % MAX_CASES;
  corps[iTete] = n;
  occupe[n] = 1;
  tete(n);

  if (mange) {
    score++;
    if (periode > 70) periode -= 4;       // Chaque fruit accélère le jeu
    majScore();
    placerFruit();
  }

  lv_obj_invalidate(canvas);              // Le canvas sera renvoyé à l'écran
  return true;
}

// Boucle du jeu : lit les entrées toutes les 20 ms, avance au rythme de "periode"
static void boucle(lv_timer_t *) {
  int32_t r = lvglPopRotation();
  if (etat == JEU && r != 0) {
    virages += r;                         // Chaque cran = un quart de tour
    if (virages > 2)  virages = 2;
    if (virages < -2) virages = -2;
  }

  if (lvglPopClic()) {
    switch (etat) {
      case PRET:
      case PERDU:
        nouvellePartie();
        etat = JEU;
        afficherMessage(nullptr);
        dernierPas = millis();
        break;
      case JEU:
        etat = PAUSE;
        afficherMessage(T("Pause\nClic pour reprendre", "Pause\nClick to resume"));
        break;
      case PAUSE:
        etat = JEU;
        afficherMessage(nullptr);
        dernierPas = millis();
        break;
    }
  }

  if (etat == JEU && millis() - dernierPas >= periode) {
    dernierPas = millis();
    if (!avancer()) {
      etat = PERDU;
      if (score > record) {
        record = score;
        sauverRecord();
        majScore();
        afficherMessage(T("Nouveau record !\nClic pour rejouer", "New record!\nClick to replay"));
      } else {
        afficherMessage(T("Perdu !\nClic pour rejouer", "Game over!\nClick to replay"));
      }
    }
  }
}

// ================= API du jeu (ouvert depuis l'app Jeux) =================
uint16_t snakeRecord() {
  chargerRecord();
  return record;
}

void snakeCreate(lv_obj_t *contenu) {
  cFond[0] = lv_color_to_u16(lv_color_hex(0x163A22));
  cFond[1] = lv_color_to_u16(lv_color_hex(0x1B4429));
  cCorps   = lv_color_to_u16(lv_color_hex(COUL_JEU));
  cLevre   = kitFonce16(COUL_JEU, 150);
  cTete    = lv_color_to_u16(lv_color_hex(0x7EEA98));
  cFruit   = lv_color_to_u16(lv_color_hex(0xFF453A));
  cReflet  = lv_color_to_u16(lv_color_hex(0xFFB3AD));
  cTige    = lv_color_to_u16(lv_color_hex(0xA2E05A));
  cOeil    = lv_color_to_u16(lv_color_white());
  cPupille = lv_color_to_u16(lv_color_hex(0x10301B));

  chargerRecord();
  lv_obj_t *barre = kitBarre(contenu, COUL_JEU, ICO_SERPENT, &labelScore, &labelRecord);

  // Taille du plateau : tout l'espace restant, en nombre entier de cases, avec un cadre
  int32_t w = lv_obj_get_content_width(contenu);
  int32_t h = kitHauteurPlateau(contenu, barre);
  int32_t cadre = uiPx(6);
  tailleCase = uiPx(CASE_REF);
  cols = min((int)((w - 2 * cadre) / tailleCase), MAX_COTE);
  rows = min((int)((h - 2 * cadre) / tailleCase), MAX_COTE);
  largeurPx = cols * tailleCase;

  // Image du plateau en PSRAM, allouée une seule fois pour la taille max.
  // On ne la libère jamais : l'écran de l'app reste affiché pendant l'animation
  // de sortie, et lirait sinon de la mémoire déjà rendue.
  size_t besoin = (size_t)MAX_COTE * tailleCase * MAX_COTE * tailleCase * sizeof(uint16_t);
  if (!pixels || besoin > tailleImage) {
    pixels = (uint16_t *)heap_caps_malloc(besoin, MALLOC_CAP_SPIRAM);
    tailleImage = besoin;
  }

  lv_obj_t *plateau = kitPlateau(contenu, w, h, 0x0F2A18);
  canvas = lv_canvas_create(plateau);
  lv_canvas_set_buffer(canvas, pixels, largeurPx, rows * tailleCase, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_style_radius(canvas, uiPx(6), 0);
  lv_obj_set_style_clip_corner(canvas, true, 0);
  lv_obj_center(canvas);

  boiteMessage = kitMessage(plateau, COUL_JEU);

  lvglCaptureEncodeur(true);              // L'encodeur est à nous !
  nouvellePartie();
  etat = PRET;
  afficherMessage(T("Snake\nMolette : tourner\nClic pour jouer", "Snake\nWheel: turn\nClick to play"));

  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void snakeExit() {
  lvglCaptureEncodeur(false);             // On rend l'encodeur à LVGL
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = PRET;
}
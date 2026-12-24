#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include <math.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "../Ui.h"
#include "../Widgets.h"
#include "../Lvgl.h"
#include "../Theme.h"
#include "../KitJeu.h"
#include "../Icones.h"

// =====================================================================
//  Tanks : duel d'artillerie au tour par tour contre Silky.
//  Molette : l'angle du canon, clic, molette : la puissance, clic : feu.
//  Le vent change à chaque tour, les obus creusent le terrain.
//  Silky vise de mieux en mieux ; chaque manche gagnée enchaîne la suivante.
// =====================================================================
static const uint32_t COUL_JEU  = 0xFFD60A;   // Nous (et la couleur du jeu)
static const uint32_t COUL_CPU  = 0xFF453A;   // Silky
static const uint32_t COUL_HERBE = 0x7BC86C;

enum { MESSAGE, ANGLE, PUISSANCE, VOL, CPU_VISE, EXPLOSION };
static uint8_t  etat = MESSAGE;
static uint16_t victoires, record;
static bool     partieFinie = true;           // Le prochain clic relance tout (sinon : manche suivante)

struct Tank {
  float     x;
  int       pv;
  float     angle;                            // Degrés : 0 = vers la droite, 180 = vers la gauche
  int       puissance;                        // 5 à 100
  uint32_t  couleur;
  lv_obj_t *corps, *dome, *canon, *barre;
  lv_point_precise_t pts[2];
};
static Tank tanks[2];
static uint8_t tireur = 0;                    // 0 : nous, 1 : Silky

static lv_obj_t   *plateau, *toile, *obus, *boum, *repere;
static int         luneX, luneY, luneR;
static uint16_t    couleurLune;
static lv_obj_t   *labelScore, *labelRecord, *boiteMessage, *labelVent, *labelAngle, *labelPuissance;
static lv_timer_t *timerJeu = nullptr;
static uint16_t   *pixels = nullptr;          // Le décor (ciel + terrain), en PSRAM
static int16_t    *sol = nullptr;             // Hauteur du terrain, colonne par colonne (y du dessus)
static uint16_t   *couleurCiel = nullptr, *couleurTerre = nullptr;

static int   W, H, tw, th, rayon;             // Plateau, taille d'un tank, rayon d'explosion
static float gravite, vMax, vent;             // Physique (en px par pas de jeu)
static float ox, oy, ovx, ovy;                // L'obus
static int   boumX, boumY;                    // Centre de l'explosion
static int   tailleW = 0, tailleH = 0;        // Taille pour laquelle les tampons sont alloués
static int   pasEtat;                         // Pas écoulés dans l'état courant
static float cibleAngleCpu, ciblePuissanceCpu;
static uint8_t tirsCpu;                       // Dans la manche : il corrige à chaque tir

// ---------- Record (NVS) ----------
static void chargerRecord() {
  Preferences p;
  p.begin("tanks", true);
  record = p.getUShort("record", 0);
  p.end();
}

static void sauverRecord() {
  Preferences p;
  p.begin("tanks", false);
  p.putUShort("record", record);
  p.end();
}

uint16_t tanksRecord() {
  chargerRecord();
  return record;
}

// ---------- Affichage ----------
static void majScore() {
  lv_label_set_text_fmt(labelScore, "%u", victoires);
  lv_label_set_text_fmt(labelRecord, "%u", record);
}

static void message(const char *texte) {
  kitMessageTexte(boiteMessage, texte);
}

static void majReglages() {
  Tank &t = tanks[0];
  lv_label_set_text_fmt(labelAngle, "Angle %d°", (int)lroundf(t.angle));
  lv_label_set_text_fmt(labelPuissance, T("Puissance %d", "Power %d"), t.puissance);
  // Le réglage en cours s'allume : pastille jaune, texte noir
  lv_obj_t *l[2] = { labelAngle, labelPuissance };
  for (int i = 0; i < 2; i++) {
    bool actif = etat == (i ? PUISSANCE : ANGLE);
    lv_obj_set_style_bg_color(l[i], actif ? lv_color_hex(COUL_JEU) : lv_color_black(), 0);
    lv_obj_set_style_bg_opa(l[i], actif ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_text_color(l[i], actif ? lv_color_black() : lv_color_white(), 0);
  }
  int v = (int)lroundf(vent * 10);
  if (v == 0)     lv_label_set_text(labelVent, T("Pas de vent", "No wind"));
  else if (v > 0) lv_label_set_text_fmt(labelVent, "%d " LV_SYMBOL_RIGHT, v);
  else            lv_label_set_text_fmt(labelVent, LV_SYMBOL_LEFT " %d", -v);
}

// Le décor : une colonne de pixels, ciel (et lune) au-dessus du sol, herbe puis terre en dessous
static void dessinerColonnes(int x0, int x1) {
  if (x0 < 0) x0 = 0;
  if (x1 > W - 1) x1 = W - 1;
  for (int x = x0; x <= x1; x++) {
    int s = sol[x];
    int dx = x - luneX;
    for (int y = 0; y < H; y++) {
      uint16_t c;
      if (y >= s) c = couleurTerre[y - s];
      else if (dx * dx + (y - luneY) * (y - luneY) < luneR * luneR) c = couleurLune;
      else c = couleurCiel[y];
      pixels[y * W + x] = c;
    }
  }
  lv_image_cache_drop(lv_canvas_get_draw_buf(toile));
  lv_obj_invalidate(toile);
}

static int solSous(float x) {
  int i = (int)x;
  if (i < 0) i = 0;
  if (i > W - 1) i = W - 1;
  return sol[i];
}

// Le canon part du dôme ; un tank posé sur le sol, à sa couleur
static void placerTank(Tank &t) {
  int y = solSous(t.x);
  lv_obj_set_pos(t.corps, (int)(t.x - tw / 2.0f), y - th);
  int d = lv_obj_get_width(t.dome);
  lv_obj_set_pos(t.dome, (int)(t.x - d / 2.0f), y - th - d / 2);
  float a = t.angle * (float)M_PI / 180.0f, L = uiPx(10);
  t.pts[0] = { (lv_value_precise_t)t.x, (lv_value_precise_t)(y - th) };
  t.pts[1] = { (lv_value_precise_t)(t.x + L * cosf(a)), (lv_value_precise_t)(y - th - L * sinf(a)) };
  lv_line_set_points(t.canon, t.pts, 2);
  lv_bar_set_value(t.barre, t.pv > 0 ? t.pv : 0, LV_ANIM_ON);
}

// ---------- Terrain ----------
static void nouveauTerrain() {
  float p1 = random(0, 628) / 100.0f, p2 = random(0, 628) / 100.0f, p3 = random(0, 628) / 100.0f;
  float k = 2 * (float)M_PI / W;
  for (int x = 0; x < W; x++) {
    float y = H * 0.64f + H * 0.11f * sinf(x * k * 0.9f + p1) + H * 0.05f * sinf(x * k * 2.3f + p2)
            + H * 0.02f * sinf(x * k * 5.1f + p3);
    sol[x] = (int16_t)constrain((int)y, (int)(H * 0.36f), H - uiPx(8));
  }
  // Un replat sous chaque tank
  for (Tank &t : tanks) {
    int c = (int)t.x, y = sol[c];
    for (int x = c - tw; x <= c + tw; x++) if (x >= 0 && x < W) sol[x] = y;
  }
  dessinerColonnes(0, W - 1);
}

static void nouvelleManche() {
  tanks[0].x = W * 0.12f;
  tanks[1].x = W * 0.88f;
  for (Tank &t : tanks) t.pv = 100;
  tanks[0].angle = 50; tanks[0].puissance = 60;
  tanks[1].angle = 130; tanks[1].puissance = 60;
  nouveauTerrain();
  for (Tank &t : tanks) placerTank(t);
  vent = random(-8, 9) / 10.0f;
  tirsCpu = 0;
  tireur = 0;
  lv_obj_set_hidden(repere, true);
  etat = ANGLE;
  message(nullptr);
  majReglages();
}

// ---------- Vol de l'obus ----------
// Un pas de physique ; renvoie 0 en vol, 1 au sol ou sur un tank, 2 hors du plateau
static int pasObus(float &x, float &y, float &vx, float &vy) {
  const int SOUS = 3;                         // Sous-pas : on ne traverse pas une crête fine
  for (int i = 0; i < SOUS; i++) {
    vx += vent * gravite * 0.25f / SOUS;
    vy += gravite / SOUS;
    x += vx / SOUS;
    y += vy / SOUS;
    if (x < -uiPx(20) || x > W + uiPx(20) || y > H) return 2;
    if (x >= 0 && x < W && y >= sol[(int)x]) return 1;
    for (Tank &t : tanks) {
      float cy = solSous(t.x) - th / 2.0f;
      if (fabsf(x - t.x) < tw / 2.0f && fabsf(y - cy) < th) return 1;
    }
  }
  return 0;
}

static void departObus(const Tank &t, float &x, float &y, float &vx, float &vy) {
  float a = t.angle * (float)M_PI / 180.0f, v = vMax * t.puissance / 100.0f, L = uiPx(10);
  x = t.x + L * cosf(a);
  y = solSous(t.x) - th - L * sinf(a);
  vx = v * cosf(a);
  vy = -v * sinf(a);
}

static void tirer() {
  departObus(tanks[tireur], ox, oy, ovx, ovy);
  lv_obj_set_hidden(obus, false);
  etat = VOL;
  pasEtat = 0;
  majReglages();
}

// Silky cherche le meilleur tir (en simulant), puis se trompe un peu : de moins en moins
static void viserCpu() {
  Tank &c = tanks[1];
  float meilleur = 1e9f, bonAngle = 135, bonnePuissance = 60;
  float angle0 = c.angle; int puissance0 = c.puissance;
  for (int a = 95; a <= 170; a += 3) {
    for (int p = 25; p <= 100; p += 3) {
      c.angle = a; c.puissance = p;
      float x, y, vx, vy;
      departObus(c, x, y, vx, vy);
      int r = 0;
      for (int n = 0; n < 600 && r == 0; n++) r = pasObus(x, y, vx, vy);
      if (r != 1) continue;
      float e = fabsf(x - tanks[0].x);
      if (e < meilleur) { meilleur = e; bonAngle = a; bonnePuissance = p; }
    }
  }
  c.angle = angle0; c.puissance = puissance0;
  int erreur = max(2, 16 - 5 * tirsCpu - 2 * min<int>(victoires, 5));
  cibleAngleCpu = bonAngle;
  ciblePuissanceCpu = constrain(bonnePuissance + random(-erreur, erreur + 1), 10, 100);
  tirsCpu++;
}

static void finTour();

static void exploser(float x, float y) {
  // Le cratère : la terre au-dessus s'effondre dans le trou
  for (int c = (int)(x - rayon); c <= (int)(x + rayon); c++) {
    if (c < 0 || c >= W) continue;
    float dx = c - x, dy = sqrtf(fmaxf(0, rayon * rayon - dx * dx));
    float haut = fmaxf(y - dy, sol[c]), bas = fminf(y + dy, (float)H);
    if (bas > haut) sol[c] = (int16_t)min<int>(H, sol[c] + (int)(bas - haut));
  }
  dessinerColonnes((int)(x - rayon), (int)(x + rayon));

  // Les dégâts : plein pot au centre, rien à 1,6 rayon
  for (Tank &t : tanks) {
    float d = hypotf(x - t.x, y - (solSous(t.x) - th / 2.0f));
    if (d < rayon * 1.6f) t.pv -= (int)(8 + 47 * (1 - d / (rayon * 1.6f)));
    placerTank(t);                            // Il retombe au fond du cratère
  }
  boumX = (int)x;
  boumY = (int)y;
  lv_obj_set_size(boum, 0, 0);
  lv_obj_set_style_opa(boum, LV_OPA_COVER, 0);
  lv_obj_set_hidden(boum, false);
  etat = EXPLOSION;
  pasEtat = 0;
}

static void finTour() {
  lv_obj_set_hidden(boum, true);
  bool moiMort = tanks[0].pv <= 0, luiMort = tanks[1].pv <= 0;
  if (moiMort) {
    partieFinie = true;
    etat = MESSAGE;
    if (victoires > record) { record = victoires; sauverRecord(); }
    majScore();
    message(T("Détruit !\nClic pour rejouer", "Destroyed!\nClick to replay"));
    return;
  }
  if (luiMort) {
    victoires++;
    if (victoires > record) { record = victoires; sauverRecord(); }
    majScore();
    partieFinie = false;
    etat = MESSAGE;
    message(T("Victoire !\nClic : manche suivante", "Victory!\nClick: next round"));
    return;
  }
  if (tireur == 0) {                          // À Silky
    tireur = 1;
    viserCpu();
    etat = CPU_VISE;
    pasEtat = 0;
  } else {                                    // À nous, avec un nouveau vent
    tireur = 0;
    vent = random(-8, 9) / 10.0f;
    etat = ANGLE;
  }
  majReglages();
}

// ---------- Boucle : 50 fois par seconde ----------
static void boucle(lv_timer_t *) {
  int32_t r = lvglPopRotation();
  bool clic = lvglPopClic();
  Tank &moi = tanks[0];

  switch (etat) {
    case MESSAGE:
      if (clic) {
        if (partieFinie) { victoires = 0; majScore(); partieFinie = false; }
        nouvelleManche();
      }
      return;

    case ANGLE:
      if (r) { moi.angle = constrain(moi.angle - r * 2, 0.0f, 180.0f); placerTank(moi); majReglages(); }
      if (clic) { etat = PUISSANCE; majReglages(); }
      break;

    case PUISSANCE:
      if (r) { moi.puissance = constrain(moi.puissance + (int)r * 2, 5, 100); majReglages(); }
      if (clic) tirer();
      break;

    case CPU_VISE: {                          // Il tourne son canon vers sa cible, puis tire
      Tank &c = tanks[1];
      c.angle += (cibleAngleCpu - c.angle) * 0.12f;
      placerTank(c);
      if (++pasEtat > 45) {
        c.angle = cibleAngleCpu;
        c.puissance = (int)ciblePuissanceCpu;
        placerTank(c);
        tirer();
      }
      break;
    }

    case VOL: {
      int res = pasObus(ox, oy, ovx, ovy);
      lv_obj_set_pos(obus, (int)ox - uiPx(3), (int)oy - uiPx(3));
      if (res == 0) break;
      lv_obj_set_hidden(obus, true);
      if (tireur == 0) {                      // Où est tombé notre obus : pour corriger le suivant
        lv_obj_set_pos(repere, constrain((int)ox, 0, W - 1) - uiPx(4), uiPx(54));
        lv_obj_set_hidden(repere, false);
      }
      if (res == 1) exploser(ox, oy);
      else          finTour();                // Raté, hors du plateau
      break;
    }

    case EXPLOSION: {                         // Un disque orange qui grandit et s'efface
      pasEtat++;
      int d = (int)(rayon * 2 * (0.4f + 0.6f * pasEtat / 16.0f));
      lv_obj_set_size(boum, d, d);
      lv_obj_set_pos(boum, boumX - d / 2, boumY - d / 2);
      lv_obj_set_style_opa(boum, (lv_opa_t)(255 * (16 - min(pasEtat, 16)) / 16), 0);
      if (pasEtat >= 16) finTour();
      break;
    }
  }
  lvglGarderEveille();
}

// ---------- Création ----------
void tanksCreate(lv_obj_t *contenu) {
  chargerRecord();

  lv_obj_t *haut = kitBarre(contenu, COUL_JEU, ICO_EXPLOSION, &labelScore, &labelRecord);
  W = lv_obj_get_content_width(contenu);
  H = kitHauteurPlateau(contenu, haut);
  tw = uiPx(16);
  th = uiPx(8);
  rayon = uiPx(12);
  gravite = uiPx(1) * 0.12f;
  vMax = sqrtf(1.25f * W * gravite);          // Toute puissance : un peu plus que la largeur

  plateau = kitPlateau(contenu, W, H, 0x1B2550);

  // Le décor dans une toile : le terrain se creuse pixel par pixel. Tampons gardés d'une partie
  // à l'autre (la toile peut encore se dessiner juste après la sortie du jeu)
  if (W != tailleW || H != tailleH) {
    heap_caps_free(pixels); heap_caps_free(sol); heap_caps_free(couleurCiel); heap_caps_free(couleurTerre);
    pixels       = (uint16_t *)heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
    sol          = (int16_t *)heap_caps_malloc(W * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    couleurCiel  = (uint16_t *)heap_caps_malloc(H * 2, MALLOC_CAP_SPIRAM);
    couleurTerre = (uint16_t *)heap_caps_malloc((H + 1) * 2, MALLOC_CAP_SPIRAM);
    tailleW = W;
    tailleH = H;
  }
  if (!pixels || !sol || !couleurCiel || !couleurTerre) return;

  // Ciel de nuit en bandes franches, plus clair vers l'horizon, et une lune
  static const uint32_t CIEL[] = { 0x1B2550, 0x223064, 0x2A3B78, 0x34488C };
  for (int y = 0; y < H; y++) couleurCiel[y] = lv_color_to_u16(lv_color_hex(CIEL[min(3, y * 6 / H)]));
  couleurLune = lv_color_to_u16(lv_color_hex(0xF5E6B8));
  luneX = W * 3 / 4;
  luneY = H / 5 + uiPx(10);
  luneR = uiPx(11);

  // Herbe vive et sa lèvre, puis la terre en strates de plus en plus sombres
  static const uint32_t STRATES[] = { 0x9A6440, 0x845535, 0x6E462C, 0x5A3924 };
  for (int d = 0; d <= H; d++) {
    uint32_t c = d < uiPx(4) ? COUL_HERBE : d < uiPx(6) ? 0x4E9A45 : STRATES[min(3, (d - uiPx(6)) / uiPx(12))];
    couleurTerre[d] = lv_color_to_u16(lv_color_hex(c));
  }
  toile = lv_canvas_create(plateau);
  lv_canvas_set_buffer(toile, pixels, W, H, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_pos(toile, 0, 0);

  // Les tanks : canon, dôme, caisse sur ses chenilles sombres
  uint32_t coul[2] = { COUL_JEU, COUL_CPU };
  for (int i = 0; i < 2; i++) {
    Tank &t = tanks[i];
    t.couleur = coul[i];
    t.canon = lv_line_create(plateau);
    lv_obj_set_style_line_width(t.canon, uiPx(3), 0);
    lv_obj_set_style_line_color(t.canon, kitFonce(coul[i], 190), 0);
    lv_obj_set_style_line_rounded(t.canon, true, 0);
    t.dome  = kitForme(plateau, uiPx(10), uiPx(10), coul[i], LV_RADIUS_CIRCLE, 0);
    t.corps = kitForme(plateau, tw, th, coul[i], uiPx(3), uiPx(3));
    lv_obj_set_style_border_color(t.corps, lv_color_hex(0x2C2C2E), 0);

    t.barre = lv_bar_create(plateau);         // Points de vie, en haut de son côté
    lv_obj_set_size(t.barre, W * 3 / 10, uiPx(6));
    lv_bar_set_range(t.barre, 0, 100);
    lv_obj_set_style_bg_color(t.barre, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(t.barre, LV_OPA_40, 0);
    lv_obj_set_style_radius(t.barre, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_radius(t.barre, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(t.barre, lv_color_hex(coul[i]), LV_PART_INDICATOR);
    lv_obj_align(t.barre, i == 0 ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, i == 0 ? uiPx(8) : -uiPx(8), uiPx(8));
  }
  const lv_font_t *mini = uiGabarit().mini;
  labelVent = kitEtiquette(plateau, mini);
  lv_obj_align(labelVent, LV_ALIGN_TOP_MID, 0, uiPx(4));
  int hl = lv_font_get_line_height(mini) + uiPx(4);
  labelAngle = kitEtiquette(plateau, mini);
  lv_obj_set_pos(labelAngle, uiPx(6), uiPx(18));
  labelPuissance = kitEtiquette(plateau, mini);
  lv_obj_set_pos(labelPuissance, uiPx(6), uiPx(18) + hl);

  obus = kitForme(plateau, uiPx(6), uiPx(6), 0xFFFFFF, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_hidden(obus, true);
  boum = kitForme(plateau, rayon, rayon, 0xFF9F0A, LV_RADIUS_CIRCLE, 0);  // Explosion : orange, cœur jaune
  lv_obj_t *coeur = kitForme(boum, lv_pct(55), lv_pct(55), 0xFFD60A, LV_RADIUS_CIRCLE, 0);
  lv_obj_center(coeur);
  lv_obj_set_hidden(boum, true);
  repere = kitForme(plateau, uiPx(8), uiPx(8), COUL_JEU, LV_RADIUS_CIRCLE, 0);   // Notre dernier impact
  lv_obj_set_style_bg_opa(repere, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(repere, lv_color_hex(COUL_JEU), 0);
  lv_obj_set_style_border_width(repere, uiPx(2), 0);
  lv_obj_set_hidden(repere, true);

  boiteMessage = kitMessage(plateau, COUL_JEU);

  victoires = 0;
  majScore();
  nouvelleManche();
  etat = MESSAGE;                             // Le décor est là ; on attend le premier clic
  partieFinie = true;
  message(T("Tanks\nMolette : angle\nClic, molette : puissance\nClic : feu !",
            "Tanks\nWheel: angle\nClick, wheel: power\nClick: fire!"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void tanksExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = MESSAGE;
}

#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include <math.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "../Ui.h"
#include "../Widgets.h"
#include "../Lvgl.h"
#include "../Theme.h"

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
static lv_obj_t   *labelScore, *labelRecord, *labelMessage, *labelVent, *labelAngle, *labelPuissance;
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
  lv_label_set_text_fmt(labelScore, T("Victoires %u", "Wins %u"), victoires);
  lv_label_set_text_fmt(labelRecord, T("Record %u", "Best %u"), record);
}

static void message(const char *texte) {
  if (!texte) { lv_obj_set_hidden(labelMessage, true); return; }
  lv_label_set_text(labelMessage, texte);
  lv_obj_set_hidden(labelMessage, false);
}

static void majReglages() {
  Tank &t = tanks[0];
  lv_label_set_text_fmt(labelAngle, "Angle %d°", (int)lroundf(t.angle));
  lv_label_set_text_fmt(labelPuissance, T("Puissance %d", "Power %d"), t.puissance);
  lv_obj_set_style_text_color(labelAngle, lv_color_hex(etat == ANGLE ? COUL_JEU : COUL_TEXTE), 0);
  lv_obj_set_style_text_color(labelPuissance, lv_color_hex(etat == PUISSANCE ? COUL_JEU : COUL_TEXTE), 0);
  int v = (int)lroundf(vent * 10);
  if (v == 0)     lv_label_set_text(labelVent, T("Pas de vent", "No wind"));
  else if (v > 0) lv_label_set_text_fmt(labelVent, "%d " LV_SYMBOL_RIGHT, v);
  else            lv_label_set_text_fmt(labelVent, LV_SYMBOL_LEFT " %d", -v);
}

// Le décor : une colonne de pixels, ciel au-dessus du sol, herbe puis terre en dessous
static void dessinerColonnes(int x0, int x1) {
  if (x0 < 0) x0 = 0;
  if (x1 > W - 1) x1 = W - 1;
  for (int x = x0; x <= x1; x++) {
    int s = sol[x];
    for (int y = 0; y < H; y++) pixels[y * W + x] = y < s ? couleurCiel[y] : couleurTerre[y - s];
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
      lv_obj_set_pos(obus, (int)ox - uiPx(2), (int)oy - uiPx(2));
      if (res == 0) break;
      lv_obj_set_hidden(obus, true);
      if (tireur == 0) {                      // Où est tombé notre obus : pour corriger le suivant
        lv_obj_set_pos(repere, constrain((int)ox, 0, W - 1) - uiPx(3), uiPx(28));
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
static lv_obj_t *rect(lv_obj_t *parent, int w, int h, uint32_t couleur, int rayonCoin) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(couleur), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, rayonCoin, 0);
  lv_obj_set_clickable(o, false);
  return o;
}

static lv_obj_t *texte(lv_obj_t *parent, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

void tanksCreate(lv_obj_t *contenu) {
  chargerRecord();

  lv_obj_t *haut = lv_obj_create(contenu);
  lv_obj_remove_style_all(haut);
  lv_obj_set_size(haut, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(haut, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(haut, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  labelScore  = texte(haut, COUL_TEXTE_2);
  labelRecord = texte(haut, COUL_TEXTE_2);

  lv_obj_update_layout(contenu);
  W = lv_obj_get_content_width(contenu);
  H = lv_obj_get_content_height(contenu) - lv_obj_get_height(haut) - uiPx(8);
  tw = uiPx(14);
  th = uiPx(6);
  rayon = uiPx(12);
  gravite = uiPx(1) * 0.12f;
  vMax = sqrtf(1.25f * W * gravite);          // Toute puissance : un peu plus que la largeur

  plateau = lv_obj_create(contenu);
  lv_obj_remove_style_all(plateau);
  lv_obj_set_size(plateau, W, H);
  lv_obj_set_style_radius(plateau, uiPx(6), 0);
  lv_obj_set_style_clip_corner(plateau, true, 0);
  lv_obj_set_scrollable(plateau, false);
  lv_obj_set_clickable(plateau, false);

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
  for (int y = 0; y < H; y++) {               // Ciel de nuit, plus clair à l'horizon
    couleurCiel[y] = lv_color_to_u16(lv_color_mix(lv_color_hex(0x24365A), lv_color_hex(0x0A1020), 255 * y / H));
  }
  for (int d = 0; d <= H; d++) {              // Herbe, puis terre de plus en plus sombre
    lv_color_t c = d < uiPx(3) ? lv_color_hex(COUL_HERBE)
                               : lv_color_mix(lv_color_hex(0x2E2218), lv_color_hex(0x6B5034), 255 * min(d, H / 2) / (H / 2));
    couleurTerre[d] = lv_color_to_u16(c);
  }
  toile = lv_canvas_create(plateau);
  lv_canvas_set_buffer(toile, pixels, W, H, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_pos(toile, 0, 0);

  // Les tanks : caisse arrondie, dôme et canon
  uint32_t coul[2] = { COUL_JEU, COUL_CPU };
  for (int i = 0; i < 2; i++) {
    Tank &t = tanks[i];
    t.couleur = coul[i];
    t.canon = lv_line_create(plateau);
    lv_obj_set_style_line_width(t.canon, uiPx(2), 0);
    lv_obj_set_style_line_color(t.canon, lv_color_hex(coul[i]), 0);
    lv_obj_set_style_line_rounded(t.canon, true, 0);
    t.dome  = rect(plateau, uiPx(8), uiPx(8), coul[i], LV_RADIUS_CIRCLE);
    t.corps = rect(plateau, tw, th, coul[i], uiPx(2));

    t.barre = lv_bar_create(plateau);         // Points de vie, en haut de son côté
    lv_obj_set_size(t.barre, W * 3 / 10, uiPx(4));
    lv_bar_set_range(t.barre, 0, 100);
    lv_obj_set_style_bg_color(t.barre, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(t.barre, LV_OPA_50, 0);
    lv_obj_set_style_bg_color(t.barre, lv_color_hex(coul[i]), LV_PART_INDICATOR);
    lv_obj_align(t.barre, i == 0 ? LV_ALIGN_TOP_LEFT : LV_ALIGN_TOP_RIGHT, i == 0 ? uiPx(5) : -uiPx(5), uiPx(5));
  }
  labelVent = texte(plateau, COUL_TEXTE);
  lv_obj_align(labelVent, LV_ALIGN_TOP_MID, 0, uiPx(1));
  labelAngle = texte(plateau, COUL_TEXTE);
  lv_obj_set_pos(labelAngle, uiPx(5), uiPx(12));
  labelPuissance = texte(plateau, COUL_TEXTE);
  lv_obj_set_pos(labelPuissance, uiPx(5), uiPx(12) + lv_font_get_line_height(uiGabarit().mini));

  obus = rect(plateau, uiPx(4), uiPx(4), 0xFFFFFF, LV_RADIUS_CIRCLE);
  lv_obj_set_hidden(obus, true);
  boum = rect(plateau, rayon, rayon, 0xFF9F0A, LV_RADIUS_CIRCLE);
  lv_obj_set_hidden(boum, true);
  repere = rect(plateau, uiPx(6), uiPx(6), COUL_JEU, LV_RADIUS_CIRCLE);   // Notre dernier impact
  lv_obj_set_style_bg_opa(repere, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(repere, lv_color_hex(COUL_JEU), 0);
  lv_obj_set_style_border_width(repere, 1, 0);
  lv_obj_set_hidden(repere, true);

  labelMessage = lv_label_create(plateau);
  styleMessageJeu(labelMessage, COUL_JEU);
  lv_obj_center(labelMessage);

  victoires = 0;
  majScore();
  nouvelleManche();
  etat = MESSAGE;                             // Le décor est là ; on attend le premier clic
  partieFinie = true;
  message(T("Molette : angle\nClic, molette : puissance\nClic : feu !",
            "Wheel: angle\nClick, wheel: power\nClick: fire!"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void tanksExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = MESSAGE;
}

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
//  Rallye : course en perspective au crépuscule, la molette est le volant.
//  Les virages poussent vers l'extérieur ; l'herbe ralentit, un choc fait caler.
//  Le chrono descend ; chaque arche franchie redonne du temps.
//  Score : la distance parcourue. Un clic met en pause (ou relance).
//
//  Rendu : une toile redessinée à chaque image, ligne par ligne. Chaque ligne
//  sous l'horizon voit la route à une distance z ; plus z est grand, plus la
//  route est étroite et noyée dans la brume.
// =====================================================================
static const uint32_t COUL_JEU = 0xFF375F;
static const int   MAX_H   = 340;
static const int   NB_RIVAUX = 3;
static const float Z0      = 3.0f;            // Distance (m) vue par la ligne du bas
static const float SEG     = 5.0f;            // Longueur d'une bande (bordures, herbe)
static const float DEMI_ROUTE = 1.0f;         // Unité latérale : la demi-largeur de route
static const float MI_VOITURE = 0.31f;        // Demi-largeur d'une voiture
static const float ECART_ARCHES = 1200;

enum { JEU, PAUSE, PERDU };
static uint8_t  etat = PERDU;
static uint16_t score, record;                // En mètres

struct Rival { float dist, file, vitesse; uint32_t couleur; bool actif; };
static Rival rivaux[NB_RIVAUX];

static lv_obj_t   *plateau, *toile, *voiture, *labelScore, *labelRecord, *boiteMessage, *labelTemps, *labelBonus, *labelVitesse;
static lv_timer_t *timerJeu = nullptr;
static uint16_t   *pixels = nullptr, *panorama = nullptr;   // Toile, et ciel + montagnes (3 largeurs) en PSRAM
static int         tailleW = 0, tailleH = 0;

static int   W, H, horizon, P;                // Plateau, ligne d'horizon, largeur du panorama
static float K;                               // Pixels par unité latérale, en bas
static float zLigne[MAX_H], kLigne[MAX_H];    // Par ligne sous l'horizon : distance, échelle
static uint16_t palette[MAX_H][7];            // Par ligne : herbe ×2, bordure ×2, route ×2, tiret (embrumés)

static float d, v;                            // Distance (m), vitesse (m/s)
static float decal, cible;                    // Place sur la route (0 = milieu), où le volant l'emmène
static float temps, prochaineArche, prochainRival;
static float ph1, ph2, choc, bonus;           // Tracé ; secondes restantes de clignotement et de "+N s"
static uint8_t  arches;
static uint32_t dernier;

// ---------- Record (NVS) ----------
static void chargerRecord() {
  Preferences p;
  p.begin("rallye", true);
  record = p.getUShort("record", 0);
  p.end();
}

static void sauverRecord() {
  Preferences p;
  p.begin("rallye", false);
  p.putUShort("record", record);
  p.end();
}

uint16_t rallyeRecord() {
  chargerRecord();
  return record;
}

// ---------- Le tracé : des virages de plus en plus marqués ----------
static const float W1 = 2 * (float)M_PI / 700, W2 = 2 * (float)M_PI / 260;

static float amplitude() { return 4.5f * fminf(1.0f, 0.35f + d / 4000.0f); }
static float trace(float s, float a)     { return a * (0.7f * sinf(s * W1 + ph1) + 0.3f * sinf(s * W2 + ph2)); }
static float pente(float s, float a)     { return a * (0.7f * W1 * cosf(s * W1 + ph1) + 0.3f * W2 * cosf(s * W2 + ph2)); }
static float courbure(float s, float a)  { return -a * (0.7f * W1 * W1 * sinf(s * W1 + ph1) + 0.3f * W2 * W2 * sinf(s * W2 + ph2)); }

// ---------- Dessin dans la toile ----------
static inline void remplir(uint16_t *ligne, int a, int b, uint16_t c) {
  if (a < 0) a = 0;
  if (b > W) b = W;
  for (int x = a; x < b; x++) ligne[x] = c;
}

static void rectangle(float x, float y, float w, float h, uint16_t c) {
  int x0 = (int)lroundf(x), y0 = (int)lroundf(y);
  int x1 = max(x0 + 1, (int)lroundf(x + w)), y1 = max(y0 + 1, (int)lroundf(y + h));
  if (y0 < 0) y0 = 0;
  if (y1 > H) y1 = H;
  for (int yy = y0; yy < y1; yy++) remplir(pixels + yy * W, x0, x1, c);
}

static inline uint16_t rgb(uint32_t c) { return lv_color_to_u16(lv_color_hex(c)); }

static const uint32_t BRUME = 0xBFE4F2;             // La brume prend la couleur du bas du ciel
static uint16_t melange(uint32_t a, uint32_t b, float t) {   // t = 0 : a, t = 1 : b
  return lv_color_to_u16(lv_color_mix(lv_color_hex(b), lv_color_hex(a), (uint8_t)(255 * fminf(fmaxf(t, 0), 1))));
}


static void disque(float cx, float cy, float r, uint16_t c) {
  int y0 = max(0, (int)(cy - r)), y1 = min(H - 1, (int)(cy + r));
  for (int y = y0; y <= y1; y++) {
    float dy = y + 0.5f - cy, dx = sqrtf(fmaxf(0, r * r - dy * dy));
    remplir(pixels + y * W, (int)lroundf(cx - dx), (int)lroundf(cx + dx), c);
  }
}

// Sapin : un triangle en deux tons (la moitié droite à l'ombre)
static void sapin(float cx, float bas, float largeur, float haut, uint16_t clair, uint16_t sombre) {
  int y0 = max(0, (int)(bas - haut)), y1 = min(H, (int)bas);
  for (int y = y0; y < y1; y++) {
    float demi = largeur / 2 * (y - (bas - haut)) / haut;
    remplir(pixels + y * W, (int)lroundf(cx - demi), (int)lroundf(cx), clair);
    remplir(pixels + y * W, (int)lroundf(cx), (int)lroundf(cx + demi), sombre);
  }
}

// Ligne d'écran et échelle d'un objet à la distance z devant nous
static bool projeter(float z, float &y, float &k) {
  if (z < 0.5f) return false;
  float s = Z0 / z;
  y = horizon - 1 + s * (H - horizon);
  k = K * s;
  return y < H + k;
}

// Une voiture vue de derrière, posée sur la route en (x, y), à l'échelle k
static void dessinerRival(float x, float y, float k, uint32_t couleur) {
  float w = 2 * MI_VOITURE * k, hc = 0.2f * k, garde = 0.05f * k;
  rectangle(x - w * 0.53f, y - 0.04f * k, w * 1.06f, 0.04f * k, rgb(0x1C1C1E));          // Ombre
  rectangle(x - w / 2, y - 0.1f * k, 0.12f * k, 0.1f * k, rgb(0x0A0A0A));                // Roues
  rectangle(x + w / 2 - 0.12f * k, y - 0.1f * k, 0.12f * k, 0.1f * k, rgb(0x0A0A0A));
  rectangle(x - w / 2, y - garde - hc, w, hc, rgb(couleur));                             // Caisse
  rectangle(x - w / 2, y - garde - fmaxf(1, 0.05f * k), w, fmaxf(1, 0.05f * k), kitFonce16(couleur, 140));   // Bas de caisse
  rectangle(x - 0.22f * k, y - garde - hc - 0.14f * k, 0.44f * k, 0.14f * k, rgb(couleur)); // Toit
  rectangle(x - 0.18f * k, y - garde - hc - 0.11f * k, 0.36f * k, 0.09f * k, rgb(0x15161C)); // Lunette
  rectangle(x - w / 2 + 0.03f * k, y - garde - hc + 0.04f * k, 0.12f * k, 0.05f * k, rgb(0xFF2D2D)); // Feux
  rectangle(x + w / 2 - 0.15f * k, y - garde - hc + 0.04f * k, 0.12f * k, 0.05f * k, rgb(0xFF2D2D));
}

// L'arche d'un point de contrôle : deux poteaux et une banderole en damier
static void dessinerArche(float cx, float y, float k) {
  float demi = (DEMI_ROUTE + 0.25f) * k, poteau = fmaxf(1, 0.06f * k), haut = 1.3f * k, bande = fmaxf(2, 0.22f * k);
  rectangle(cx - demi - poteau, y - haut, poteau, haut, rgb(0xE5E5EA));
  rectangle(cx + demi, y - haut, poteau, haut, rgb(0xE5E5EA));
  int n = max(2, (int)(2 * demi / bande));
  float pas = 2 * demi / n;
  for (int i = 0; i < n; i++) {
    for (int r = 0; r < 2; r++) {
      rectangle(cx - demi + i * pas, y - haut + r * bande / 2, pas, bande / 2,
                ((i + r) & 1) ? rgb(0x1C1C1E) : rgb(0xFFFFFF));
    }
  }
}

// Le bord de route : un arbre tous les ECART_ARBRES mètres, côté et espèce tirés de son numéro
static const float ECART_ARBRES = 18;
static uint32_t hacher(uint32_t n) { n ^= n >> 16; n *= 0x7FEB352D; n ^= n >> 15; n *= 0x846CA68B; return n ^ (n >> 16); }
static float  brumeObjet(float z) { return 0.75f * powf(fminf(1.0f, z / 420.0f), 0.8f); }

static void dessinerArbre(uint32_t n, float x, float y, float k, float z) {
  float f = brumeObjet(z);
  uint16_t tronc = melange(0x7A4A2A, BRUME, f);
  if (hacher(n) & 4) {                                   // Sapin
    rectangle(x - 0.05f * k, y - 0.25f * k, 0.1f * k, 0.25f * k, tronc);
    sapin(x, y - 0.18f * k, 0.9f * k, 1.5f * k, melange(0x2FA35A, BRUME, f), melange(0x1E7A42, BRUME, f));
  } else {                                               // Arbre rond, un reflet en haut à gauche
    rectangle(x - 0.06f * k, y - 0.5f * k, 0.12f * k, 0.5f * k, tronc);
    float r = 0.5f * k;
    disque(x, y - 0.5f * k - r * 0.8f, r, melange(0x4CC764, BRUME, f));
    disque(x - r * 0.3f, y - 0.5f * k - r * 1.1f, r * 0.45f, melange(0x7EDD8A, BRUME, f));
  }
}

static void rendre() {
  float a = amplitude(), base = trace(d, a), p = pente(d, a);

  // Le ciel glisse quand la route tourne
  int dec = ((int)(atanf(p) * W * 8) % P + P) % P;
  for (int y = 0; y < horizon; y++) {
    const uint16_t *src = panorama + y * P;
    uint16_t *dst = pixels + y * W;
    int n1 = min(W, P - dec);
    memcpy(dst, src + dec, n1 * 2);
    if (n1 < W) memcpy(dst + n1, src, (W - n1) * 2);
  }

  // La route, du haut (loin) vers le bas (près)
  for (int y = horizon; y < H; y++) {
    int i = y - horizon;
    float z = zLigne[i], k = kLigne[i];
    float ecart = trace(d + z, a) - base - z * p;           // Le virage, vu depuis notre direction
    float cx = W / 2.0f + (ecart - decal) * k, demi = DEMI_ROUTE * k, bord = fmaxf(1, 0.16f * k);
    int bande = (int)floorf((d + z) / SEG) & 1;
    const uint16_t *pal = palette[i];
    uint16_t *ligne = pixels + y * W;
    int g = (int)(cx - demi - bord), b = (int)(cx - demi), c = (int)(cx + demi), e = (int)(cx + demi + bord);
    remplir(ligne, 0, g, pal[bande]);
    remplir(ligne, g, b, pal[2 + bande]);
    remplir(ligne, b, c, pal[4 + bande]);
    remplir(ligne, c, e, pal[2 + bande]);
    remplir(ligne, e, W, pal[bande]);
    if (bande == 0) {
      int t = max(1, (int)(0.05f * k));
      remplir(ligne, (int)cx - t / 2, (int)cx - t / 2 + t, pal[6]);
    }
  }

  // Les objets, du plus loin au plus proche
  struct Objet { float z, file; int quoi; };   // quoi : indice de rival, -1 l'arche, sinon 100 + n° d'arbre
  Objet objs[NB_RIVAUX + 1 + 24];
  int n = 0;
  for (uint32_t a = (uint32_t)(d / ECART_ARBRES) + 1; n < 24; a++) {
    float z = a * ECART_ARBRES - d;
    if (z > 320) break;
    uint32_t h = hacher(a);
    float cote = (h & 1) ? 1 : -1;
    objs[n++] = { z, cote * (DEMI_ROUTE + 0.7f + (h >> 8 & 255) / 255.0f * 1.6f), (int)(100 + a) };
  }
  if (prochaineArche - d < 450) objs[n++] = { prochaineArche - d, 0, -1 };
  for (int r = 0; r < NB_RIVAUX; r++) if (rivaux[r].actif) objs[n++] = { rivaux[r].dist - d, rivaux[r].file, r };
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && objs[j].z > objs[j - 1].z; j--) { Objet t = objs[j]; objs[j] = objs[j - 1]; objs[j - 1] = t; }
  for (int i = 0; i < n; i++) {
    float y, k, z = objs[i].z;
    if (!projeter(z, y, k)) continue;
    float cx = W / 2.0f + (trace(d + z, a) - base - z * p + objs[i].file - decal) * k;
    if (objs[i].quoi < 0)          dessinerArche(cx, y, k);
    else if (objs[i].quoi >= 100)  { if (k > 4) dessinerArbre(objs[i].quoi - 100, cx, y, k, z); }
    else                           dessinerRival(cx, y, k, rivaux[objs[i].quoi].couleur);
  }

  lv_image_cache_drop(lv_canvas_get_draw_buf(toile));
  lv_obj_invalidate(toile);
}

// ---------- Préparation (une fois par taille d'écran) ----------
static void preparer() {
  // Ciel de fin d'après-midi en bandes franches, du bleu profond au bleu pâle de l'horizon
  static const uint32_t CIEL[] = { 0x2F6FD0, 0x3F86DE, 0x55A0E8, 0x72B8EE, 0x96CEF2, 0xBFE4F2 };

  // Par ligne de route : distance, échelle, couleurs embrumées
  const uint32_t base[7] = { 0x5CC45E, 0x4DB052, 0xF2F2F7, 0xFF453A, 0x5A5B66, 0x52535E, 0xFFFFFF };
  for (int y = horizon; y < H; y++) {
    int i = y - horizon;
    float s = (float)(y - horizon + 1) / (H - horizon);
    zLigne[i] = Z0 / s;
    kLigne[i] = K * s;
    float f = brumeObjet(zLigne[i]);
    for (int c = 0; c < 7; c++) palette[i][c] = melange(base[c], BRUME, f);
  }

  // Panorama : ciel en bandes, soleil, nuages plats, montagnes bleutées et collines vertes
  float sx = P * 0.3f, sy = horizon * 0.35f, R = fminf(W, H) * 0.09f;
  struct Nuage { float x, y, r; } nuages[6];
  for (int i = 0; i < 6; i++) nuages[i] = { P * (i + 0.5f) / 6 + (i * 37 % 23) * P / 200.0f, horizon * (0.2f + 0.12f * (i % 3)), fminf(W, H) * (0.05f + 0.012f * (i % 2)) };
  for (int x = 0; x < P; x++) {
    float t = 2 * (float)M_PI * x / P;
    float loin = H * (0.09f + 0.04f * sinf(2 * t + 0.7f) + 0.02f * sinf(5 * t + 2.1f) + 0.008f * sinf(13 * t));
    float pres = H * (0.035f + 0.015f * sinf(3 * t + 4.0f) + 0.01f * sinf(7 * t + 1.3f));
    for (int y = 0; y < horizon; y++) {
      float u = (float)y / horizon;
      uint16_t c = rgb(CIEL[min(5, (int)(u * 6))]);
      float dx = x - sx, dy = y - sy;
      if (dx * dx + dy * dy < R * R) c = rgb(0xFFE066);
      for (const Nuage &n : nuages) {                 // Un nuage : trois bulles, le dessous aplati
        if (y > n.y + n.r * 0.35f) continue;
        for (int b = -1; b <= 1; b++) {
          float bx = x - (n.x + b * n.r * 1.1f), by = y - (n.y + (b ? n.r * 0.25f : 0)), r = n.r * (b ? 0.8f : 1.0f);
          if (bx * bx + by * by < r * r) c = rgb(y > n.y ? 0xE3F1FA : 0xFFFFFF);
        }
      }
      if (y >= horizon - loin) c = rgb(y >= horizon - loin * 0.45f ? 0x6F95C4 : 0x84A8D4);
      if (y >= horizon - pres) c = rgb(0x3E9A5A);
      panorama[y * P + x] = c;
    }
  }
}

// ---------- Affichage ----------
static void majScore() {
  lv_label_set_text_fmt(labelScore, "%u m", score);
  lv_label_set_text_fmt(labelRecord, "%u", record);
}

static void message(const char *texte) {
  kitMessageTexte(boiteMessage, texte);
}

static void majCompteurs() {
  int s = (int)ceilf(fmaxf(temps, 0));
  lv_label_set_text_fmt(labelTemps, "%d", s);
  lv_obj_set_style_bg_color(labelTemps, s <= 5 ? lv_color_hex(0xFF453A) : lv_color_black(), 0);
  lv_obj_set_style_bg_opa(labelTemps, s <= 5 ? LV_OPA_COVER : LV_OPA_40, 0);
  lv_label_set_text_fmt(labelVitesse, "%d km/h", (int)(v * 3.6f));
}

// ---------- Partie ----------
static void depart() {
  d = 0;
  v = 0;
  decal = cible = 0;
  ph1 = random(0, 628) / 100.0f;
  ph2 = random(0, 628) / 100.0f;
  temps = 45;
  prochaineArche = 1000;
  prochainRival = 250;
  arches = 0;
  choc = bonus = 0;
  for (Rival &r : rivaux) r.actif = false;
  lv_obj_set_hidden(labelBonus, true);
  lv_obj_set_style_opa(voiture, LV_OPA_COVER, 0);
  score = 0;
}

static void perdu() {
  etat = PERDU;
  if (score > record) {
    record = score;
    sauverRecord();
    majScore();
    message(T("Nouveau record !\nClic pour rejouer", "New record!\nClick to replay"));
  } else {
    message(T("Temps écoulé !\nClic pour rejouer", "Time's up!\nClick to replay"));
  }
}

static void avancer(float dt) {
  float a = amplitude();

  // Les virages poussent vers l'extérieur, plus fort avec la vitesse
  float pousse = courbure(d, a) * v * v * 0.25f * dt;
  decal -= pousse;
  cible -= pousse;
  cible = constrain(cible, -2.4f, 2.4f);
  decal += (cible - decal) * fminf(1.0f, 12 * dt);

  bool herbe = fabsf(decal) > DEMI_ROUTE - 0.12f;
  float vMax = 42 + fminf(d / 300.0f, 23);                  // 150 km/h, jusqu'à 235
  if (herbe) vMax *= 0.42f;
  v += (vMax - v) * fminf(1.0f, (v < vMax ? 0.6f : 2.5f) * dt);
  d += v * dt;

  temps -= dt;
  if (temps <= 0) { temps = 0; majCompteurs(); perdu(); return; }

  uint16_t s = (uint16_t)fminf(65535, d);
  if (s != score) { score = s; majScore(); }

  // Arche franchie : du temps en plus, de moins en moins
  if (d > prochaineArche) {
    int plus = max(10, 20 - arches);
    arches++;
    temps += plus;
    prochaineArche += ECART_ARCHES;
    lv_label_set_text_fmt(labelBonus, "+%d s", plus);
    lv_obj_set_hidden(labelBonus, false);
    bonus = 1.2f;
  }
  if (bonus > 0 && (bonus -= dt) <= 0) lv_obj_set_hidden(labelBonus, true);

  // Les autres voitures, plus lentes, chacune sur sa file
  if (d > prochainRival) {
    static const uint32_t couleurs[] = { 0x64D2FF, 0xFFD60A, 0xBF5AF2, 0x30D158, 0xF2F2F7 };
    for (Rival &r : rivaux) {
      if (r.actif) continue;
      r = { d + 250, random(-60, 61) / 100.0f, 22.0f + random(0, 140) / 10.0f, couleurs[random(0, 5)], true };
      break;
    }
    prochainRival = d + random(250, 500) * fmaxf(0.45f, 1.0f - d / 12000.0f);
  }
  for (Rival &r : rivaux) {
    if (!r.actif) continue;
    r.dist += r.vitesse * dt;
    float z = r.dist - d;
    if (z < -5 || z > 600) { r.actif = false; continue; }
    if (choc <= 0 && z > 2.2f && z < 3.8f && fabsf(r.file - decal) < 1.7f * MI_VOITURE) {   // Au contact visible
      v *= 0.35f;                             // Le choc : on cale presque
      choc = 1.0f;
      r.dist += 4;
    }
  }

  // Après un choc la voiture clignote ; sur l'herbe elle tremble
  if (choc > 0) choc -= dt;
  lv_obj_set_style_opa(voiture, choc > 0 && ((int)(choc * 10) & 1) ? LV_OPA_40 : LV_OPA_COVER, 0);
  int tremble = herbe && v > 5 ? (int)random(-1, 2) * uiPx(1) : 0;
  lv_obj_align(voiture, LV_ALIGN_BOTTOM_MID, tremble, -uiPx(4) + (herbe ? (int)random(0, 2) : 0));
  majCompteurs();
}

// ---------- Boucle : 50 fois par seconde ----------
static void boucle(lv_timer_t *) {
  uint32_t m = millis();
  float dt = fminf((m - dernier) / 1000.0f, 0.05f);
  dernier = m;

  int32_t r = lvglPopRotation();
  if (r != 0 && etat == JEU) cible += r * 0.12f;

  if (lvglPopClic()) {
    switch (etat) {
      case PERDU: depart(); majScore(); message(nullptr); etat = JEU; break;
      case JEU:   etat = PAUSE; message(T("Pause\nClic pour reprendre", "Pause\nClick to resume")); break;
      case PAUSE: etat = JEU; message(nullptr); break;
    }
  }
  if (etat == JEU) {
    avancer(dt);
    rendre();
    lvglGarderEveille();
  }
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
  lv_obj_set_scrollable(o, false);
  return o;
}

// Notre voiture, vue de derrière : aplats arrondis, aileron, lunette avec reflet, feux
static lv_obj_t *creerVoiture(lv_obj_t *parent) {
  float k = K * 0.95f;
  int w = (int)(2 * MI_VOITURE * k), hc = (int)(0.24f * k), toit = (int)(0.17f * k), aileron = max(3, (int)(0.05f * k));
  int hTot = aileron + toit + hc + uiPx(3);
  lv_obj_t *c = rect(parent, w + uiPx(6), hTot, 0, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);

  lv_obj_t *ombre = rect(c, w + uiPx(6), uiPx(5), 0x000000, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_opa(ombre, LV_OPA_30, 0);
  lv_obj_align(ombre, LV_ALIGN_BOTTOM_MID, 0, 0);
  int rw = (int)(0.15f * k), rh = (int)(0.14f * k);
  lv_obj_align(kitForme(c, rw, rh, 0x2C2C2E, uiPx(3), 0), LV_ALIGN_BOTTOM_LEFT, uiPx(3), -uiPx(1));
  lv_obj_align(kitForme(c, rw, rh, 0x2C2C2E, uiPx(3), 0), LV_ALIGN_BOTTOM_RIGHT, -uiPx(3), -uiPx(1));

  lv_obj_t *cabine = kitForme(c, (int)(0.5f * k), toit + uiPx(6), 0xD92B4D, uiPx(6), 0);
  lv_obj_align(cabine, LV_ALIGN_TOP_MID, 0, aileron);
  lv_obj_t *lunette = kitForme(cabine, (int)(0.4f * k), toit - uiPx(1), 0x24304A, uiPx(4), 0);
  lv_obj_align(lunette, LV_ALIGN_TOP_MID, 0, uiPx(3));
  lv_obj_t *reflet = kitForme(lunette, max(2, (int)(0.06f * k)), toit - uiPx(5), 0x5A6E96, uiPx(2), 0);
  lv_obj_align(reflet, LV_ALIGN_LEFT_MID, uiPx(4), 0);

  lv_obj_t *caisse = kitForme(c, w, hc, COUL_JEU, uiPx(6), max(2, (int)(0.04f * k)));
  lv_obj_align(caisse, LV_ALIGN_TOP_MID, 0, aileron + toit);
  lv_obj_t *plaque = kitForme(caisse, (int)(0.18f * k), max(3, (int)(0.07f * k)), 0xFFD60A, uiPx(1), 0);
  lv_obj_align(plaque, LV_ALIGN_BOTTOM_MID, 0, -uiPx(2));
  for (int i = 0; i < 2; i++) {
    lv_obj_t *feu = kitForme(caisse, (int)(0.15f * k), max(3, (int)(0.07f * k)), 0xFFE5E5, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(feu, max(1, (int)(0.025f * k)), 0);
    lv_obj_set_style_border_color(feu, lv_color_hex(0x8E0F25), 0);
    lv_obj_align(feu, i ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, i ? -uiPx(3) : uiPx(3), uiPx(3));
  }

  // L'aileron : une lame sombre sur deux pieds, au-dessus de la cabine
  lv_obj_t *lame = kitForme(c, w - uiPx(4), aileron, 0x2C2C2E, uiPx(2), 0);
  lv_obj_align(lame, LV_ALIGN_TOP_MID, 0, 0);
  return c;
}

void rallyeCreate(lv_obj_t *contenu) {
  chargerRecord();

  lv_obj_t *haut = kitBarre(contenu, COUL_JEU, ICO_VOITURE, &labelScore, &labelRecord);
  W = lv_obj_get_content_width(contenu);
  H = min(MAX_H, (int)kitHauteurPlateau(contenu, haut));
  horizon = (int)(H * 0.4f);
  K = fminf(W * 0.5f, H * 0.8f);
  P = W * 3;

  plateau = kitPlateau(contenu, W, H, 0x000000);

  // Tampons gardés d'une partie à l'autre (la toile peut encore se dessiner après la sortie)
  if (W != tailleW || H != tailleH) {
    heap_caps_free(pixels);
    heap_caps_free(panorama);
    pixels   = (uint16_t *)heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
    panorama = (uint16_t *)heap_caps_malloc(P * horizon * 2, MALLOC_CAP_SPIRAM);
    tailleW = tailleH = 0;
    if (!pixels || !panorama) return;
    preparer();
    tailleW = W;
    tailleH = H;
  }
  toile = lv_canvas_create(plateau);
  lv_canvas_set_buffer(toile, pixels, W, H, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_pos(toile, 0, 0);

  voiture = creerVoiture(plateau);
  lv_obj_align(voiture, LV_ALIGN_BOTTOM_MID, 0, -uiPx(4));

  // Le chrono en haut, le bonus dessous ; la vitesse en haut à gauche, en pastilles
  const Gabarit &g = uiGabarit();
  labelTemps = kitEtiquette(plateau, g.titre);
  lv_obj_set_style_pad_hor(labelTemps, uiPx(12), 0);
  lv_obj_align(labelTemps, LV_ALIGN_TOP_MID, 0, uiPx(6));
  labelBonus = kitEtiquette(plateau, g.texte);
  lv_obj_set_style_bg_color(labelBonus, lv_color_hex(0x30D158), 0);
  lv_obj_set_style_bg_opa(labelBonus, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(labelBonus, lv_color_black(), 0);
  lv_obj_align(labelBonus, LV_ALIGN_TOP_MID, 0, uiPx(12) + lv_font_get_line_height(g.titre));
  lv_obj_set_hidden(labelBonus, true);
  labelVitesse = kitEtiquette(plateau, g.mini);
  lv_obj_align(labelVitesse, LV_ALIGN_BOTTOM_LEFT, uiPx(6), -uiPx(6));

  boiteMessage = kitMessage(plateau, COUL_JEU);

  // Première image, à l'arrêt ; on attend le clic
  depart();
  rendre();
  majScore();
  majCompteurs();
  etat = PERDU;
  message(T("Rallye\nMolette : volant\nClic pour partir", "Rally\nWheel: steer\nClick to start"));

  dernier = millis();
  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void rallyeExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = PERDU;
}

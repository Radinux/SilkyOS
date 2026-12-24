#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include "../Ui.h"
#include "../Widgets.h"
#include "../Lvgl.h"
#include "../Theme.h"
#include "../KitJeu.h"
#include "../Icones.h"

// =====================================================================
//  Esquive : la molette déplace le vaisseau en bas, des blocs tombent.
//  Chaque bloc évité rapporte un point, et la pluie s'accélère.
//  Un clic met en pause (ou relance après une partie perdue).
// =====================================================================
static const int MAX_BLOCS = 12;
static const int NB_ETOILES = 18;
static const uint32_t COUL_JEU = 0x64D2FF;
static const uint32_t COULEURS_BLOCS[] = { 0xFF453A, 0xFF9F0A, 0xFF375F, 0xFFD60A };

enum { JEU, PAUSE, PERDU };
static uint8_t  etat = PERDU;
static uint16_t score, record;

struct Bloc {
  lv_obj_t *obj;
  float     x, y, v;     // Position (coin haut gauche) et vitesse en px par pas
  int       w;
  bool      actif;
};
static Bloc blocs[MAX_BLOCS];

static lv_obj_t   *plateau, *vaisseau, *flamme, *labelScore, *labelRecord, *boiteMessage;

struct Etoile { lv_obj_t *obj; float y, v; };
static Etoile etoiles[NB_ETOILES];
static lv_timer_t *timerJeu = nullptr;

static int   W, H, vw, vh, vy, bh;        // Plateau ; vaisseau (largeur, hauteur, y)
static float vx, cibleX;              // Centre du vaisseau et où la molette l'envoie
static uint32_t prochainBloc;          // Pas restants avant le prochain bloc
static uint32_t pas;                   // Pas de jeu depuis le début de la partie

// ---------- Record (NVS) ----------
static void chargerRecord() {
  Preferences p;
  p.begin("esquive", true);
  record = p.getUShort("record", 0);
  p.end();
}

static void sauverRecord() {
  Preferences p;
  p.begin("esquive", false);
  p.putUShort("record", record);
  p.end();
}

uint16_t esquiveRecord() {
  chargerRecord();
  return record;
}

// ---------- Affichage ----------
static void majScore() {
  lv_label_set_text_fmt(labelScore, "%u", score);
  lv_label_set_text_fmt(labelRecord, "%u", record);
}

static void message(const char *texte) {
  kitMessageTexte(boiteMessage, texte);
}

static void placerVaisseau() { lv_obj_set_x(vaisseau, (int)(vx - vw / 2.0f)); }

// ---------- Partie ----------
static void nouvellePartie() {
  for (Bloc &b : blocs) {
    b.actif = false;
    lv_obj_set_hidden(b.obj, true);
  }
  score = 0;
  pas = 0;
  prochainBloc = 20;
  vx = cibleX = W / 2.0f;
  placerVaisseau();
  majScore();
  message(nullptr);
  etat = JEU;
}

static void lacherBloc() {
  for (Bloc &b : blocs) {
    if (b.actif) continue;
    float difficulte = pas / 1500.0f;               // Monte doucement pendant ~30 s par cran
    b.w = uiPx(random(12, 30));
    b.x = random(0, W - b.w);
    b.y = -bh;
    b.v = uiPx(1) * (1.2f + difficulte + random(0, 100) / 100.0f);
    b.actif = true;
    uint32_t c = COULEURS_BLOCS[random(0, 4)];
    lv_obj_set_style_bg_color(b.obj, lv_color_hex(c), 0);
    lv_obj_set_style_border_color(b.obj, kitFonce(c, 150), 0);
    lv_obj_set_width(b.obj, b.w);
    lv_obj_set_pos(b.obj, (int)b.x, (int)b.y);
    lv_obj_set_hidden(b.obj, false);
    return;
  }
}

static void perdu() {
  etat = PERDU;
  if (score > record) {
    record = score;
    sauverRecord();
    majScore();
    message(T("Nouveau record !\nClic pour rejouer", "New record!\nClick to replay"));
  } else {
    message(T("Touché !\nClic pour rejouer", "Hit!\nClick to replay"));
  }
}

// Le ciel défile : les étoiles proches (grosses) vont plus vite que les lointaines
static void defilerEtoiles(float vitesse) {
  for (Etoile &e : etoiles) {
    e.y += e.v * vitesse;
    if (e.y > H) e.y -= H + uiPx(4);
    lv_obj_set_y(e.obj, (int)e.y);
  }
}

static void avancer() {
  pas++;
  defilerEtoiles(1.0f + pas / 3000.0f);
  // La flamme du réacteur vacille
  int f = uiPx(5) + (int)random(0, uiPx(4) + 1);
  lv_obj_set_height(flamme, f);

  // De plus en plus de blocs : un toutes les ~40 pas au début, ~12 au bout d'un moment
  if (prochainBloc-- == 0) {
    lacherBloc();
    uint32_t ecart = 40 - min<uint32_t>(pas / 60, 28);
    prochainBloc = ecart / 2 + random(0, ecart);
  }

  // Le vaisseau est un peu plus petit pour les collisions que pour l'œil : c'est plus juste
  float gx0 = vx - vw / 2.0f + 2, gx1 = vx + vw / 2.0f - 2;
  float gy0 = vy + 2,             gy1 = vy + vh;

  for (Bloc &b : blocs) {
    if (!b.actif) continue;
    b.y += b.v;
    if (b.y > H) {                                  // Évité !
      b.actif = false;
      lv_obj_set_hidden(b.obj, true);
      score++;
      majScore();
      continue;
    }
    lv_obj_set_y(b.obj, (int)b.y);
    if (b.x < gx1 && b.x + b.w > gx0 && b.y < gy1 && b.y + bh > gy0) {
      perdu();
      return;
    }
  }
}

// ---------- Boucle : 50 fois par seconde ----------
static void boucle(lv_timer_t *) {
  int32_t r = lvglPopRotation();
  if (r != 0 && etat == JEU) {
    cibleX += r * uiPx(12);
    if (cibleX < vw / 2.0f)     cibleX = vw / 2.0f;
    if (cibleX > W - vw / 2.0f) cibleX = W - vw / 2.0f;
  }
  if (etat == JEU && fabsf(cibleX - vx) > 0.5f) {
    vx += (cibleX - vx) * 0.45f;
    placerVaisseau();
  }

  if (lvglPopClic()) {
    switch (etat) {
      case PERDU: nouvellePartie(); break;
      case JEU:   etat = PAUSE; message(T("Pause\nClic pour reprendre", "Pause\nClick to resume")); break;
      case PAUSE: etat = JEU; message(nullptr); break;
    }
  }

  if (etat == JEU) {
    avancer();
    lvglGarderEveille();
  }
}

// ---------- API du jeu (ouvert depuis l'app Jeux) ----------
void esquiveCreate(lv_obj_t *contenu) {
  chargerRecord();

  lv_obj_t *haut = kitBarre(contenu, COUL_JEU, ICO_FUSEE, &labelScore, &labelRecord);
  W = lv_obj_get_content_width(contenu);
  H = kitHauteurPlateau(contenu, haut);
  plateau = kitPlateau(contenu, W, H, 0x0E1F3D);

  // Les étoiles, derrière tout le reste
  for (Etoile &e : etoiles) {
    int t = random(0, 3) == 0 ? uiPx(3) : uiPx(2);
    e.obj = kitForme(plateau, t, t, 0xFFFFFF, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(e.obj, t > uiPx(2) ? LV_OPA_60 : LV_OPA_30, 0);
    e.y = random(0, H);
    e.v = uiPx(1) * (t > uiPx(2) ? 0.9f : 0.4f);
    lv_obj_set_pos(e.obj, random(0, W), (int)e.y);
  }

  bh = uiPx(12);
  for (Bloc &b : blocs) {
    b.obj = kitForme(plateau, uiPx(16), bh, COULEURS_BLOCS[0], uiPx(4), uiPx(3));
    lv_obj_set_hidden(b.obj, true);
    b.actif = false;
  }

  // La fusée : flamme, ailerons, fuselage clair et hublot
  vw = uiPx(22);
  vh = uiPx(20);
  vy = H - vh - uiPx(8);
  vaisseau = lv_obj_create(plateau);
  lv_obj_remove_style_all(vaisseau);
  lv_obj_set_size(vaisseau, vw, vh + uiPx(9));
  lv_obj_set_y(vaisseau, vy);
  lv_obj_set_clickable(vaisseau, false);

  flamme = kitForme(vaisseau, uiPx(6), uiPx(7), 0xFF9F0A, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_side(flamme, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(flamme, uiPx(2), 0);
  lv_obj_set_style_border_color(flamme, lv_color_hex(0xFFD60A), 0);
  lv_obj_align(flamme, LV_ALIGN_TOP_MID, 0, vh - uiPx(3));
  for (int i = 0; i < 2; i++) {
    lv_obj_t *aile = kitForme(vaisseau, uiPx(7), uiPx(9), COUL_JEU, uiPx(3), uiPx(2));
    lv_obj_align(aile, i ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, 0, vh - uiPx(10));
  }
  lv_obj_t *corps = kitForme(vaisseau, uiPx(12), vh, 0xF2F2F7, uiPx(6), uiPx(3));
  lv_obj_set_style_border_color(corps, lv_color_hex(0xA9B4C2), 0);
  lv_obj_align(corps, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_t *hublot = kitForme(corps, uiPx(6), uiPx(6), COUL_JEU, LV_RADIUS_CIRCLE, 0);
  lv_obj_align(hublot, LV_ALIGN_TOP_MID, 0, uiPx(5));

  boiteMessage = kitMessage(plateau, COUL_JEU);

  vx = cibleX = W / 2.0f;
  placerVaisseau();
  score = 0;
  majScore();
  etat = PERDU;                          // Attente du premier clic
  message(T("Esquive\nMolette : esquive\nClic pour jouer", "Dodge\nWheel: dodge\nClick to play"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void esquiveExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = PERDU;
}

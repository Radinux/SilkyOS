#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include "../Ui.h"
#include "../Lvgl.h"
#include "../Theme.h"

// =====================================================================
//  Esquive : la molette déplace le vaisseau en bas, des blocs tombent.
//  Chaque bloc évité rapporte un point, et la pluie s'accélère.
//  Un clic met en pause (ou relance après une partie perdue).
// =====================================================================
static const int MAX_BLOCS = 12;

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

static lv_obj_t   *plateau, *vaisseau, *labelScore, *labelRecord, *labelMessage;
static lv_timer_t *timerJeu = nullptr;

static int   W, H, vw, vh, vy;        // Plateau ; vaisseau (largeur, hauteur, y)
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
  lv_label_set_text_fmt(labelScore, "Score %u", score);
  lv_label_set_text_fmt(labelRecord, T("Record %u", "Best %u"), record);
}

static void message(const char *texte) {
  if (!texte) { lv_obj_set_hidden(labelMessage, true); return; }
  lv_label_set_text(labelMessage, texte);
  lv_obj_set_hidden(labelMessage, false);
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
    b.y = -uiPx(10);
    b.v = uiPx(1) * (1.2f + difficulte + random(0, 100) / 100.0f);
    b.actif = true;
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
    message(T("Touche !\nClic pour rejouer", "Hit!\nClick to replay"));
  }
}

static void avancer() {
  pas++;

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
    if (b.x < gx1 && b.x + b.w > gx0 && b.y < gy1 && b.y + uiPx(10) > gy0) {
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
      case JEU:   etat = PAUSE; message("Pause"); break;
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

  lv_obj_t *haut = lv_obj_create(contenu);
  lv_obj_remove_style_all(haut);
  lv_obj_set_size(haut, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(haut, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(haut, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  labelScore  = lv_label_create(haut);
  labelRecord = lv_label_create(haut);
  lv_obj_t *labels[] = { labelScore, labelRecord };
  for (lv_obj_t *l : labels) {
    lv_obj_set_style_text_font(l, uiGabarit().mini, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COUL_TEXTE_2), 0);
  }

  lv_obj_update_layout(contenu);
  W = lv_obj_get_content_width(contenu);
  H = lv_obj_get_content_height(contenu) - lv_obj_get_height(haut) - uiPx(8);

  plateau = lv_obj_create(contenu);
  lv_obj_remove_style_all(plateau);
  lv_obj_set_size(plateau, W, H);
  lv_obj_set_style_bg_color(plateau, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_opa(plateau, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(plateau, uiPx(6), 0);
  lv_obj_set_style_clip_corner(plateau, true, 0);
  lv_obj_set_scrollable(plateau, false);
  lv_obj_set_clickable(plateau, false);

  for (Bloc &b : blocs) {
    b.obj = lv_obj_create(plateau);
    lv_obj_remove_style_all(b.obj);
    lv_obj_set_size(b.obj, uiPx(16), uiPx(10));
    lv_obj_set_style_bg_color(b.obj, lv_color_hex(0xFF453A), 0);
    lv_obj_set_style_bg_opa(b.obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b.obj, uiPx(3), 0);
    lv_obj_set_hidden(b.obj, true);
    b.actif = false;
  }

  // Le vaisseau : un petit trapèze (deux rectangles empilés) couleur accent
  vw = uiPx(22);
  vh = uiPx(10);
  vy = H - vh - uiPx(6);
  vaisseau = lv_obj_create(plateau);
  lv_obj_remove_style_all(vaisseau);
  lv_obj_set_size(vaisseau, vw, vh);
  lv_obj_set_y(vaisseau, vy);
  lv_obj_t *corps = lv_obj_create(vaisseau);
  lv_obj_remove_style_all(corps);
  lv_obj_set_size(corps, vw, vh / 2);
  lv_obj_align(corps, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_t *nez = lv_obj_create(vaisseau);
  lv_obj_remove_style_all(nez);
  lv_obj_set_size(nez, vw / 3, vh);
  lv_obj_align(nez, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_t *parties[] = { corps, nez };
  for (lv_obj_t *o : parties) {
    lv_obj_set_style_bg_color(o, lv_color_hex(COUL_ACCENT), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, uiPx(2), 0);
  }

  labelMessage = lv_label_create(plateau);
  lv_obj_set_style_text_align(labelMessage, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(labelMessage, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_bg_color(labelMessage, lv_color_hex(COUL_FOND), 0);
  lv_obj_set_style_bg_opa(labelMessage, LV_OPA_80, 0);
  lv_obj_set_style_pad_all(labelMessage, uiPx(8), 0);
  lv_obj_set_style_radius(labelMessage, uiPx(8), 0);
  lv_obj_center(labelMessage);

  vx = cibleX = W / 2.0f;
  placerVaisseau();
  score = 0;
  majScore();
  etat = PERDU;                          // Attente du premier clic
  message(T("Molette : esquive\nClic pour jouer", "Wheel: dodge\nClick to play"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void esquiveExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = PERDU;
}

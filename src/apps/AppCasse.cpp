#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include <math.h>
#include "../App.h"
#include "../Ui.h"
#include "../Lvgl.h"
#include "../Theme.h"

// =====================================================================
//  Casse-briques : la molette déplace la raquette, un clic lance la balle
//  (et met en pause pendant la partie). 3 vies ; un mur cassé = niveau suivant.
// =====================================================================
static const int      LIGNES     = 5;
static const int      MAX_COLS   = 10;
static const uint32_t COULEURS[LIGNES] = { 0xFF453A, 0xFF9F0A, 0xFFD60A, 0x30D158, 0x64D2FF };

enum { PRET, JEU, PAUSE, PERDU };
static uint8_t  etat = PRET;
static uint16_t score, record;
static uint8_t  vies, niveau, restantes;

static lv_obj_t   *plateau, *raquette, *balle, *labelScore, *labelVies, *labelMessage;
static lv_obj_t   *briques[LIGNES * MAX_COLS];
static lv_timer_t *timerJeu = nullptr;

static int   W, H, cols;                 // Plateau, en pixels ; colonnes de briques
static int   bw, bh, ecart, hautMur;     // Briques
static int   pw, ph, py, d;              // Raquette (largeur, hauteur, y) ; diamètre de la balle
static float px, cibleX;                 // Centre de la raquette, et où la molette l'envoie
static float bx, by, vx, vy, vitesse;    // Balle (coin haut gauche) et vitesse en px par pas

// ---------- Record (NVS) ----------
static void chargerRecord() {
  Preferences p;
  p.begin("casse", true);
  record = p.getUShort("record", 0);
  p.end();
}

static void sauverRecord() {
  Preferences p;
  p.begin("casse", false);
  p.putUShort("record", record);
  p.end();
}

uint16_t casseRecord() {
  chargerRecord();
  return record;
}

// ---------- Affichage ----------
static void majScore() {
  lv_label_set_text_fmt(labelScore, "Score %u", score);
  lv_label_set_text_fmt(labelVies, T("Vies %u", "Lives %u"), vies);
}

static void message(const char *texte) {
  if (!texte) { lv_obj_set_hidden(labelMessage, true); return; }
  lv_label_set_text(labelMessage, texte);
  lv_obj_set_hidden(labelMessage, false);
}

static void placerRaquette() { lv_obj_set_x(raquette, (int)(px - pw / 2)); }
static void placerBalle()    { lv_obj_set_pos(balle, (int)bx, (int)by); }

// La balle attend sur la raquette (avant le lancement)
static void balleSurRaquette() {
  bx = px - d / 2.0f;
  by = py - d - 1;
  placerBalle();
}

static void nouveauMur() {
  restantes = 0;
  for (int l = 0; l < LIGNES; l++) {
    for (int c = 0; c < cols; c++) {
      lv_obj_set_hidden(briques[l * MAX_COLS + c], false);
      restantes++;
    }
  }
}

static void nouvellePartie() {
  score = 0;
  vies = 3;
  niveau = 1;
  nouveauMur();
  px = cibleX = W / 2.0f;
  placerRaquette();
  balleSurRaquette();
  majScore();
}

static void lancer() {
  vitesse = 2.2f + 0.3f * (niveau - 1);
  float angle = random(-35, 36) * (float)M_PI / 180.0f;   // Un peu de hasard au départ
  vx = vitesse * sinf(angle);
  vy = -vitesse * cosf(angle);
}

// ---------- Physique ----------
// Rebond sur la raquette : plus on tape au bord, plus la balle part en biais (60° max)
static void rebondRaquette() {
  float rel = ((bx + d / 2.0f) - px) / (pw / 2.0f);
  if (rel < -1) rel = -1;
  if (rel > 1)  rel = 1;
  float angle = rel * 60.0f * (float)M_PI / 180.0f;
  vx = vitesse * sinf(angle);
  vy = -vitesse * cosf(angle);
  by = py - d;
}

// Une brique touchée ? On rebondit sur le côté le moins enfoncé
static bool toucherBrique() {
  int cx = (int)(bx + d / 2.0f), cy = (int)(by + d / 2.0f);
  if (cy > hautMur + bh) return false;      // Loin du mur : rien à tester

  for (int l = 0; l < LIGNES; l++) {
    for (int c = 0; c < cols; c++) {
      lv_obj_t *b = briques[l * MAX_COLS + c];
      if (lv_obj_is_hidden(b)) continue;
      int x0 = ecart + c * (bw + ecart), y0 = hautMur - (LIGNES - l) * (bh + ecart);
      int x1 = x0 + bw, y1 = y0 + bh;
      if (bx + d <= x0 || bx >= x1 || by + d <= y0 || by >= y1) continue;

      float ox = fminf(bx + d - x0, x1 - bx);
      float oy = fminf(by + d - y0, y1 - by);
      if (ox < oy) vx = -vx; else vy = -vy;
      (void)cx; (void)cy;

      lv_obj_set_hidden(b, true);
      restantes--;
      score += LIGNES - l;                  // Les rangées du haut rapportent plus
      if (vitesse < 4.5f) {                 // Chaque brique accélère un peu
        vitesse += 0.03f;
        float n = sqrtf(vx * vx + vy * vy);
        vx *= vitesse / n;
        vy *= vitesse / n;
      }
      majScore();
      return true;
    }
  }
  return false;
}

// Avance la balle d'un pas (découpé en petits morceaux : elle ne traverse jamais une brique)
static void avancer() {
  int morceaux = (int)ceilf(vitesse / (d / 2.0f));
  for (int i = 0; i < morceaux; i++) {
    bx += vx / morceaux;
    by += vy / morceaux;

    if (bx < 0)      { bx = 0;     vx = fabsf(vx); }
    if (bx > W - d)  { bx = W - d; vx = -fabsf(vx); }
    if (by < 0)      { by = 0;     vy = fabsf(vy); }

    if (vy > 0 && by + d >= py && by + d <= py + ph + vitesse &&
        bx + d >= px - pw / 2.0f && bx <= px + pw / 2.0f) {
      rebondRaquette();
    }

    if (toucherBrique()) break;

    if (by > H) {                           // Ratée !
      vies--;
      majScore();
      if (vies == 0) {
        etat = PERDU;
        if (score > record) {
          record = score;
          sauverRecord();
          message(T("Nouveau record !\nClic pour rejouer", "New record!\nClick to replay"));
        } else {
          char t[48];
          snprintf(t, sizeof(t), T("Perdu ! Record %u\nClic pour rejouer", "Game over! Best %u\nClick to replay"), record);
          message(t);
        }
      } else {
        etat = PRET;
        balleSurRaquette();
        message(T("Clic pour relancer", "Click to serve"));
      }
      return;
    }
  }

  if (restantes == 0) {                     // Mur cassé : niveau suivant, un peu plus rapide
    niveau++;
    nouveauMur();
    etat = PRET;
    balleSurRaquette();
    char t[32];
    snprintf(t, sizeof(t), T("Niveau %u !\nClic pour lancer", "Level %u!\nClick to launch"), niveau);
    message(t);
    return;
  }
  placerBalle();
}

// ---------- Boucle : 50 fois par seconde ----------
static void boucle(lv_timer_t *) {
  // Molette : la raquette glisse vers sa cible (mouvement doux, même par grands crans)
  int32_t r = lvglPopRotation();
  if (r != 0 && etat != PAUSE && etat != PERDU) {
    cibleX += r * uiPx(14);
    if (cibleX < pw / 2.0f)     cibleX = pw / 2.0f;
    if (cibleX > W - pw / 2.0f) cibleX = W - pw / 2.0f;
  }
  if (fabsf(cibleX - px) > 0.5f && etat != PAUSE) {
    px += (cibleX - px) * 0.45f;
    placerRaquette();
    if (etat == PRET) balleSurRaquette();
  }

  if (lvglPopClic()) {
    switch (etat) {
      case PERDU: nouvellePartie(); etat = PRET; message(T("Clic pour lancer", "Click to launch")); break;
      case PRET:  lancer(); etat = JEU; message(nullptr); break;
      case JEU:   etat = PAUSE; message("Pause"); break;
      case PAUSE: etat = JEU; message(nullptr); break;
    }
  }

  if (etat == JEU) {
    avancer();
    lvglGarderEveille();                    // Pas de mise en veille en pleine partie
  }
}

// ---------- API du jeu (ouvert depuis l'app Jeux) ----------
void casseCreate(lv_obj_t *contenu) {
  chargerRecord();

  // Score et vies au-dessus du plateau
  lv_obj_t *haut = lv_obj_create(contenu);
  lv_obj_remove_style_all(haut);
  lv_obj_set_size(haut, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(haut, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(haut, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  labelScore = lv_label_create(haut);
  labelVies  = lv_label_create(haut);
  lv_obj_t *labels[] = { labelScore, labelVies };
  for (lv_obj_t *l : labels) {
    lv_obj_set_style_text_font(l, uiGabarit().mini, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COUL_TEXTE_2), 0);
  }

  // Plateau : tout l'espace restant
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
  lv_obj_remove_flag(plateau, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(plateau, LV_OBJ_FLAG_CLICKABLE);

  // Le mur
  cols    = W >= uiPx(240) ? MAX_COLS : 6;
  ecart   = uiPx(2);
  bw      = (W - ecart * (cols + 1)) / cols;
  bh      = uiPx(7);
  hautMur = uiPx(12) + LIGNES * (bh + ecart);   // Bas du mur
  for (int l = 0; l < LIGNES; l++) {
    for (int c = 0; c < MAX_COLS; c++) {
      lv_obj_t *b = lv_obj_create(plateau);
      lv_obj_remove_style_all(b);
      lv_obj_set_size(b, bw, bh);
      lv_obj_set_pos(b, ecart + c * (bw + ecart), hautMur - (LIGNES - l) * (bh + ecart));
      lv_obj_set_style_bg_color(b, lv_color_hex(COULEURS[l]), 0);
      lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(b, uiPx(2), 0);
      lv_obj_set_hidden(b, c >= cols);
      briques[l * MAX_COLS + c] = b;
    }
  }

  // La raquette et la balle
  pw = W >= uiPx(240) ? uiPx(50) : uiPx(36);
  ph = uiPx(5);
  py = H - uiPx(10);
  raquette = lv_obj_create(plateau);
  lv_obj_remove_style_all(raquette);
  lv_obj_set_size(raquette, pw, ph);
  lv_obj_set_y(raquette, py);
  lv_obj_set_style_bg_color(raquette, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_bg_opa(raquette, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(raquette, LV_RADIUS_CIRCLE, 0);

  d = uiPx(6);
  balle = lv_obj_create(plateau);
  lv_obj_remove_style_all(balle);
  lv_obj_set_size(balle, d, d);
  lv_obj_set_style_bg_color(balle, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_bg_opa(balle, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(balle, LV_RADIUS_CIRCLE, 0);

  labelMessage = lv_label_create(plateau);
  lv_obj_set_style_text_align(labelMessage, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(labelMessage, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_bg_color(labelMessage, lv_color_hex(COUL_FOND), 0);
  lv_obj_set_style_bg_opa(labelMessage, LV_OPA_80, 0);
  lv_obj_set_style_pad_all(labelMessage, uiPx(8), 0);
  lv_obj_set_style_radius(labelMessage, uiPx(8), 0);
  lv_obj_align(labelMessage, LV_ALIGN_CENTER, 0, uiPx(16));

  nouvellePartie();
  etat = PRET;
  message(T("Molette : raquette\nClic pour lancer", "Wheel: paddle\nClick to launch"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void casseExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = PRET;
}

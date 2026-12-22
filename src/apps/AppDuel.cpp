#include <Arduino.h>
#include "../Langue.h"
#include <Preferences.h>
#include <math.h>
#include "../Ui.h"
#include "../Lvgl.h"
#include "../Theme.h"

// =====================================================================
//  Duel : deux raquettes face à face, toi contre Silky. Premier à 7.
//  Le terrain suit l'écran : vertical en portrait (toi en bas),
//  horizontal en paysage (toi à droite). La molette déplace ta raquette,
//  un clic engage ou met en pause. Le record : victoires d'affilée.
//
//  Tout est calculé dans un repère "terrain" : l = axe du jeu (0 = Silky,
//  L = toi), s = axe des raquettes (0..S). On ne passe en pixels écran
//  qu'au moment de placer les objets.
// =====================================================================
static const uint8_t POINTS_GAGNANTS = 7;

enum { SERVICE, JEU, PAUSE, POINT, FIN };
static uint8_t  etat = FIN;
static uint8_t  scoreMoi, scoreSilky;
static uint16_t serie, record;
static uint16_t attente;                 // Pas avant l'engagement suivant (après un point)
static bool     versMoi;                 // Sens du prochain engagement

static lv_obj_t   *plateau, *raqMoi, *raqSilky, *balle, *ligne;
static lv_obj_t   *labelMoi, *labelSilky, *labelMessage, *labelSerie;
static lv_timer_t *timerJeu = nullptr;

static bool  vertical;                   // Terrain vertical (portrait)
static int   L, S, t, p, d, marge;       // Longueur, largeur, épaisseur et longueur des raquettes, balle
static float echelle;                    // uiPx() en flottant
static float sMoi, cibleMoi, sSilky;     // Centres des raquettes sur l'axe s
static float bl, bs, vl, vs, vitesse;    // Balle (coin) et vitesse
static float erreurSilky;                // Décalage de visée de Silky : c'est ce qui le rend battable

// ---------- Record (NVS) ----------
static void chargerRecord() {
  Preferences pr;
  pr.begin("duel", true);
  record = pr.getUShort("record", 0);
  pr.end();
}

static void sauverRecord() {
  Preferences pr;
  pr.begin("duel", false);
  pr.putUShort("record", record);
  pr.end();
}

uint16_t duelRecord() {
  chargerRecord();
  return record;
}

// ---------- Du terrain à l'écran ----------
static void placer(lv_obj_t *o, float l, float s, int lenL, int lenS) {
  if (vertical) {
    lv_obj_set_pos(o, (int)s, (int)l);
    lv_obj_set_size(o, lenS, lenL);
  } else {
    lv_obj_set_pos(o, (int)l, (int)s);
    lv_obj_set_size(o, lenL, lenS);
  }
}

static float faceMoi()   { return L - marge - t; }      // Face avant de ma raquette
static float faceSilky() { return marge + t; }

static void dessiner() {
  placer(raqMoi,   faceMoi(),   sMoi - p / 2.0f,   t, p);
  placer(raqSilky, marge,       sSilky - p / 2.0f, t, p);
  placer(balle,    bl,          bs,                d, d);
}

static void majScores() {
  lv_label_set_text_fmt(labelMoi,   "%u", scoreMoi);
  lv_label_set_text_fmt(labelSilky, "%u", scoreSilky);
  lv_label_set_text_fmt(labelSerie, T("Serie %u   Record %u", "Streak %u   Best %u"), serie, record);
}

static void message(const char *texte) {
  if (!texte) { lv_obj_set_hidden(labelMessage, true); return; }
  lv_label_set_text(labelMessage, texte);
  lv_obj_set_hidden(labelMessage, false);
}

// ---------- Partie ----------
static void balleAuCentre() {
  bl = (L - d) / 2.0f;
  bs = (S - d) / 2.0f;
  vl = vs = 0;
}

static void engager() {
  vitesse = 2.0f * echelle;
  float angle = random(-30, 31) * (float)M_PI / 180.0f;
  vl = (versMoi ? 1 : -1) * vitesse * cosf(angle);
  vs = vitesse * sinf(angle);
  erreurSilky = random(-40, 41) / 100.0f * p;
}

static void nouvellePartie() {
  scoreMoi = scoreSilky = 0;
  sMoi = cibleMoi = sSilky = S / 2.0f;
  versMoi = true;
  balleAuCentre();
  majScores();
  dessiner();
}

static void marquer(bool pourMoi) {
  if (pourMoi) scoreMoi++; else scoreSilky++;
  versMoi = !pourMoi;                    // Celui qui a perdu le point reçoit l'engagement
  majScores();
  balleAuCentre();

  if (scoreMoi >= POINTS_GAGNANTS || scoreSilky >= POINTS_GAGNANTS) {
    etat = FIN;
    char txt[56];
    if (scoreMoi > scoreSilky) {
      serie++;
      if (serie > record) { record = serie; sauverRecord(); }
      snprintf(txt, sizeof(txt), T("Gagne %u-%u !\nClic pour rejouer", "You win %u-%u!\nClick to replay"), scoreMoi, scoreSilky);
    } else {
      serie = 0;
      snprintf(txt, sizeof(txt), T("Perdu %u-%u\nClic pour rejouer", "You lose %u-%u\nClick to replay"), scoreMoi, scoreSilky);
    }
    majScores();
    message(txt);
  } else {
    etat = POINT;
    attente = 50;                        // Une seconde de répit avant l'engagement
  }
}

// La balle repart selon l'endroit où elle touche : au bord, elle part en biais (55° max)
static void renvoyer(float centre, int sens) {
  float rel = ((bs + d / 2.0f) - centre) / (p / 2.0f);
  if (rel < -1) rel = -1;
  if (rel > 1)  rel = 1;
  if (vitesse < 4.5f * echelle) vitesse += 0.12f * echelle;   // Chaque échange accélère
  float angle = rel * 55.0f * (float)M_PI / 180.0f;
  vl = sens * vitesse * cosf(angle);
  vs = vitesse * sinf(angle);
}

static bool touche(float centre) {
  return bs + d >= centre - p / 2.0f && bs <= centre + p / 2.0f;
}

static void avancer() {
  // Silky suit la balle quand elle vient vers lui, sinon il revient au milieu
  float cible = vl < 0 ? bs + d / 2.0f + erreurSilky : S / 2.0f;
  float maxV  = 1.5f * echelle + 0.06f * echelle * (scoreMoi + scoreSilky);
  float ecart = cible - sSilky;
  if (ecart >  maxV) ecart =  maxV;
  if (ecart < -maxV) ecart = -maxV;
  sSilky += ecart;
  if (sSilky < p / 2.0f)     sSilky = p / 2.0f;
  if (sSilky > S - p / 2.0f) sSilky = S - p / 2.0f;

  // La balle, en petits morceaux : elle ne traverse jamais une raquette
  int morceaux = (int)ceilf(vitesse / (d / 2.0f));
  for (int i = 0; i < morceaux; i++) {
    bl += vl / morceaux;
    bs += vs / morceaux;

    if (bs < 0)     { bs = 0;     vs = fabsf(vs); }
    if (bs > S - d) { bs = S - d; vs = -fabsf(vs); }

    if (vl > 0 && bl + d >= faceMoi() && bl + d <= faceMoi() + t + vitesse && touche(sMoi)) {
      bl = faceMoi() - d;
      renvoyer(sMoi, -1);
      erreurSilky = random(-45, 46) / 100.0f * p;   // Nouvelle visée de Silky à chaque renvoi
    }
    if (vl < 0 && bl <= faceSilky() && bl >= faceSilky() - t - vitesse && touche(sSilky)) {
      bl = faceSilky();
      renvoyer(sSilky, 1);
    }

    if (bl > L)      { marquer(false); return; }
    if (bl + d < 0)  { marquer(true);  return; }
  }
}

// ---------- Boucle : 50 fois par seconde ----------
static void boucle(lv_timer_t *) {
  int32_t r = lvglPopRotation();
  if (r != 0 && etat != PAUSE && etat != FIN) {
    // En paysage, tourner à droite descend la raquette ; en portrait, la pousse à droite
    cibleMoi += r * 12 * echelle;
    if (cibleMoi < p / 2.0f)     cibleMoi = p / 2.0f;
    if (cibleMoi > S - p / 2.0f) cibleMoi = S - p / 2.0f;
  }
  if (etat != PAUSE && fabsf(cibleMoi - sMoi) > 0.5f) sMoi += (cibleMoi - sMoi) * 0.45f;

  if (lvglPopClic()) {
    switch (etat) {
      case FIN:     nouvellePartie(); etat = SERVICE; message(T("Clic pour engager", "Click to serve")); break;
      case SERVICE: engager(); etat = JEU; message(nullptr); break;
      case JEU:
      case POINT:   etat = PAUSE; message("Pause"); break;
      case PAUSE:   etat = (vl == 0 && vs == 0) ? POINT : JEU; message(nullptr); break;
    }
  }

  if (etat == POINT && attente-- == 0) { engager(); etat = JEU; }
  if (etat == JEU) avancer();
  if (etat == JEU || etat == POINT) lvglGarderEveille();
  dessiner();
}

// ---------- API du jeu (ouvert depuis l'app Jeux) ----------
static lv_obj_t *creerBloc(uint32_t couleur, bool rond) {
  lv_obj_t *o = lv_obj_create(plateau);
  lv_obj_remove_style_all(o);
  lv_obj_set_style_bg_color(o, lv_color_hex(couleur), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, rond ? LV_RADIUS_CIRCLE : uiPx(2), 0);
  return o;
}

static lv_obj_t *creerScore(int decalage) {
  lv_obj_t *l = lv_label_create(plateau);
  lv_obj_set_style_text_font(l, uiGabarit().geante, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_text_opa(l, LV_OPA_20, 0);
  if (vertical) lv_obj_align(l, LV_ALIGN_CENTER, 0, decalage);
  else          lv_obj_align(l, LV_ALIGN_CENTER, decalage, 0);
  return l;
}

void duelCreate(lv_obj_t *contenu) {
  chargerRecord();
  echelle = uiPx(100) / 100.0f;

  labelSerie = lv_label_create(contenu);
  lv_obj_set_style_text_font(labelSerie, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelSerie, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_update_layout(contenu);
  int W = lv_obj_get_content_width(contenu);
  int H = lv_obj_get_content_height(contenu) - lv_obj_get_height(labelSerie) - uiPx(8);
  vertical = H >= W;
  L = vertical ? H : W;
  S = vertical ? W : H;

  plateau = lv_obj_create(contenu);
  lv_obj_remove_style_all(plateau);
  lv_obj_set_size(plateau, W, H);
  lv_obj_set_style_bg_color(plateau, lv_color_hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_opa(plateau, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(plateau, uiPx(6), 0);
  lv_obj_set_style_clip_corner(plateau, true, 0);
  lv_obj_set_scrollable(plateau, false);
  lv_obj_set_clickable(plateau, false);

  // Les scores en grand et en filigrane, chacun dans sa moitié ; le filet au milieu
  labelSilky = creerScore(-L / 4);
  labelMoi   = creerScore(L / 4);
  ligne = creerBloc(COUL_TEXTE_2, false);
  lv_obj_set_style_bg_opa(ligne, LV_OPA_30, 0);
  placer(ligne, L / 2.0f - 1, 0, 2, S);

  t     = uiPx(5);
  p     = (int)(S * 0.26f);
  d     = uiPx(6);
  marge = uiPx(6);
  raqSilky = creerBloc(0xFF453A, false);
  raqMoi   = creerBloc(COUL_ACCENT, false);
  balle    = creerBloc(COUL_TEXTE, true);

  labelMessage = lv_label_create(plateau);
  lv_obj_set_style_text_align(labelMessage, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(labelMessage, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_bg_color(labelMessage, lv_color_hex(COUL_FOND), 0);
  lv_obj_set_style_bg_opa(labelMessage, LV_OPA_80, 0);
  lv_obj_set_style_pad_all(labelMessage, uiPx(8), 0);
  lv_obj_set_style_radius(labelMessage, uiPx(8), 0);
  lv_obj_center(labelMessage);

  serie = 0;
  nouvellePartie();
  etat = FIN;
  message(T("Toi contre Silky\nPremier a 7\nClic pour jouer", "You vs Silky\nFirst to 7\nClick to play"));

  lvglCaptureEncodeur(true);
  timerJeu = lv_timer_create(boucle, 20, nullptr);
}

void duelExit() {
  lvglCaptureEncodeur(false);
  if (timerJeu) { lv_timer_delete(timerJeu); timerJeu = nullptr; }
  etat = FIN;
}

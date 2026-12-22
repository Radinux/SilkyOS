#include <Arduino.h>
#include "../Langue.h"
#include <lvgl.h>
#include "../Display.h"
#include "../Fota.h"
#include "../Lvgl.h"
#include "../Network.h"
#include "../Storage.h"
#include "../Theme.h"
#include "../Ui.h"
#include "UiInterne.h"

static lv_obj_t *creerTexte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

// ================= Écran de mise à jour =================
static lv_obj_t *voileMaj, *titreMaj, *arcMaj, *pctArc, *barreMaj, *pctBarre, *etatMaj;

static void creerEcranMaj() {
  voileMaj = uiCreerVoile();

  // Polices et tailles : posées quand l'écran apparaît (l'écran a pu tourner depuis le démarrage)
  titreMaj = creerTexte(voileMaj, LV_FONT_DEFAULT, 0xFFFFFF);
  lv_label_set_text(titreMaj, T("Mise a jour", "Update"));

  // Portrait : anneau façon montre, pourcentage au centre
  arcMaj = lv_arc_create(voileMaj);
  lv_arc_set_rotation(arcMaj, 270);
  lv_arc_set_bg_angles(arcMaj, 0, 360);
  lv_arc_set_range(arcMaj, 0, 100);
  lv_obj_remove_style(arcMaj, nullptr, LV_PART_KNOB);
  lv_group_remove_obj(arcMaj);

  pctArc = creerTexte(arcMaj, LV_FONT_DEFAULT, 0xFFFFFF);
  lv_obj_center(pctArc);

  // Paysage : fine barre, pourcentage en dessous
  barreMaj = lv_bar_create(voileMaj);
  lv_obj_set_width(barreMaj, lv_pct(60));
  lv_bar_set_range(barreMaj, 0, 100);
  pctBarre = creerTexte(voileMaj, LV_FONT_DEFAULT, 0xFFFFFF);

  etatMaj = lv_label_create(voileMaj);
  lv_obj_set_hidden(voileMaj, true);
}

// Lit l'état écrit par la tâche réseau : SEULE l'UI touche LVGL
static void majEcranMaj() {
  static bool     visible     = false;
  static uint8_t  dernierEtat = OTA_AUCUN;
  static uint8_t  dernierPct  = 255;
  static uint32_t debutEchec  = 0;

  uint8_t etat = netOtaEtat();

  if (etat == OTA_AUCUN) {
    if (visible) {
      lv_obj_set_hidden(voileMaj, true);
      displaySetBrightness(reglages.luminosite);   // Luminosité normale (après un échec)
      visible = false;
    }
    dernierEtat = OTA_AUCUN;
    return;
  }

  if (!visible) {
    // Variante et couleurs choisies au moment où l'écran apparaît
    bool pay = uiPaysage();
    lv_obj_set_hidden(arcMaj,   pay);
    lv_obj_set_hidden(barreMaj, !pay);
    lv_obj_set_hidden(pctBarre, !pay);
    lv_obj_set_style_pad_row(voileMaj, uiPx(pay ? 8 : 14), 0);
    const Gabarit &g = uiGabarit();
    lv_obj_set_style_text_font(titreMaj, g.titre, 0);
    lv_obj_set_style_text_font(pctArc,   g.titre, 0);
    lv_obj_set_style_text_font(pctBarre, g.titre, 0);
    lv_obj_set_style_text_font(etatMaj,  g.texte, 0);
    int32_t anneau = g.court * 65 / 100;             // L'anneau occupe ~65 % de la largeur
    lv_obj_set_size(arcMaj, anneau, anneau);
    lv_obj_set_style_arc_width(arcMaj, uiPx(10), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arcMaj, uiPx(10), LV_PART_INDICATOR);
    lv_obj_set_height(barreMaj, uiPx(6));
    lv_obj_set_style_bg_color(voileMaj, lv_color_hex(COUL_FOND), 0);
    lv_obj_set_style_arc_color(arcMaj, lv_color_hex(COUL_CARTE_FOCUS), LV_PART_MAIN);
    lv_obj_set_style_bg_color(barreMaj, lv_color_hex(COUL_CARTE_FOCUS), 0);

    displaySetBrightness(50);          // Écran atténué : moins de courant pendant l'écriture flash
    lv_obj_set_hidden(voileMaj, false);
    visible = true;
    dernierPct = 255;
  }

  uint8_t p = netOtaPourcent();
  if (p != dernierPct) {
    dernierPct = p;
    lv_arc_set_value(arcMaj, p);
    lv_bar_set_value(barreMaj, p, LV_ANIM_ON);
    lv_label_set_text_fmt(pctArc,   "%d%%", p);
    lv_label_set_text_fmt(pctBarre, "%d%%", p);
  }

  if (etat != dernierEtat) {
    dernierEtat = etat;
    uint32_t c, cTexte;
    switch (etat) {
      case OTA_EN_COURS:
        lv_label_set_text(etatMaj, T("Ne pas eteindre", "Do not turn off"));
        c = COUL_ACCENT;  cTexte = COUL_TEXTE_2;
        break;
      case OTA_REUSSI:
        lv_label_set_text(etatMaj, T("Redemarrage...", "Restarting..."));
        c = cTexte = COUL_VERT;
        break;
      default:
        lv_label_set_text(etatMaj, T("Echec", "Failed"));
        c = cTexte = COUL_ROUGE;
        debutEchec = millis();
        break;
    }
    lv_obj_set_style_text_color(etatMaj, lv_color_hex(cTexte), 0);
    lv_obj_set_style_arc_color(arcMaj, lv_color_hex(c), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(barreMaj, lv_color_hex(c), LV_PART_INDICATOR);
  }

  // Après un échec, on laisse le message 3 s puis on rend la main
  if (etat == OTA_ECHEC && millis() - debutEchec > 3000) netOtaAcquitter();
}

// ================= Alertes =================
static lv_obj_t   *voileAlerte   = nullptr;
static lv_obj_t   *titreAlerte   = nullptr;
static lv_obj_t   *btnOkAlerte   = nullptr;
static lv_obj_t   *focusAvant    = nullptr;
static lv_timer_t *timerClignote = nullptr;
static lv_obj_t   *texteAlerte   = nullptr;
static bool        flashAlerte   = false;

static void clignoteCb(lv_timer_t *) {
  static bool allume = true;
  allume = !allume;
  if (!flashAlerte) {
    lv_obj_set_style_opa(titreAlerte, allume ? LV_OPA_COVER : LV_OPA_30, 0);
    return;
  }
  // Alarme : tout l'écran passe à la couleur d'accent, et les textes s'inversent
  lv_obj_set_style_bg_color(voileAlerte, lv_color_hex(allume ? COUL_FOND : COUL_ACCENT), 0);
  lv_obj_set_style_text_color(titreAlerte, lv_color_hex(allume ? COUL_ACCENT : COUL_FOND), 0);
  lv_obj_set_style_text_color(texteAlerte, lv_color_hex(allume ? COUL_TEXTE_2 : COUL_FOND), 0);
}

static void fermerAlerteCb(lv_event_t *) {
  lv_group_focus_freeze(lv_group_get_default(), false);   // On rend la navigation

  lv_timer_delete(timerClignote);
  timerClignote = nullptr;

  // "async" : on ne supprime pas un objet pendant qu'il est en train de nous appeler
  lv_obj_delete_async(voileAlerte);
  voileAlerte = nullptr;
  btnOkAlerte = nullptr;

  if (focusAvant) lv_group_focus_obj(focusAvant);
  focusAvant = nullptr;
}

// Texte d'alerte : jamais plus large que l'écran, il passe à la ligne et reste centré
static lv_obj_t *creerTexteAlerte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = creerTexte(parent, police, couleur);
  lv_obj_set_width(l, lv_pct(90));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  return l;
}

void uiAlerte(const char *titre, const char *texte, bool flash) {
  if (voileAlerte) return;                        // Une seule alerte à la fois
  veilleReveiller();

  lv_group_t *g = lv_group_get_default();
  focusAvant = lv_group_get_focused(g);

  voileAlerte = uiCreerVoile();

  titreAlerte = creerTexteAlerte(voileAlerte, uiGabarit().grande, COUL_ACCENT);
  lv_label_set_text(titreAlerte, titre);

  lv_obj_t *sousTitre = creerTexteAlerte(voileAlerte, uiGabarit().texte, COUL_TEXTE_2);
  texteAlerte = sousTitre;
  flashAlerte = flash;
  lv_label_set_text(sousTitre, texte);

  btnOkAlerte = lv_button_create(voileAlerte);    // Ajouté tout seul au groupe
  lv_obj_set_size(btnOkAlerte, lv_pct(60), LV_SIZE_CONTENT);
  themeCarte(btnOkAlerte);
  lv_obj_t *ok = lv_label_create(btnOkAlerte);
  lv_obj_set_style_text_font(ok, uiGabarit().texte, 0);
  lv_label_set_text(ok, "OK");
  lv_obj_center(ok);
  lv_obj_add_event_cb(btnOkAlerte, fermerAlerteCb, LV_EVENT_CLICKED, nullptr);

  // Focus verrouillé sur OK : tourner l'encodeur ne peut plus rien sélectionner d'autre
  lv_group_focus_obj(btnOkAlerte);
  lv_group_focus_freeze(g, true);

  timerClignote = lv_timer_create(clignoteCb, flash ? 350 : 500, nullptr);
}

// Un nouvel écran vient de vider le groupe de focus (et l'ancien écran va disparaître)
void superpositionsNouvelEcran() {
  if (!voileAlerte || !btnOkAlerte) return;

  focusAvant = nullptr;                           // Il appartenait à l'ancien écran : il va être détruit !

  // Le groupe est gelé : on dégèle le temps de remettre OK dedans et de lui rendre le focus
  lv_group_t *g = lv_group_get_default();
  lv_group_focus_freeze(g, false);
  lv_group_add_obj(g, btnOkAlerte);
  lv_group_focus_obj(btnOkAlerte);
  lv_group_focus_freeze(g, true);
}

// ================= Question : installer la mise à jour ? =================
// La molette passe d'un bouton à l'autre, le clic choisit. On lit l'encodeur
// nous-mêmes (capture) : le groupe de focus de l'écran en dessous n'est pas touché.
static lv_obj_t *voileQuestion = nullptr;
static lv_obj_t *btnQuestion[2];
static uint8_t   choixQuestion = 0;               // 0 = Installer, 1 = Plus tard
static bool      captureAvant  = false;
static int       buildRepousse = 0;               // "Plus tard" : on ne redemande pas pour ce build

static void dessinerChoix() {
  for (uint8_t i = 0; i < 2; i++) {
    bool actif = i == choixQuestion;
    uint32_t c = i == 0 ? COUL_ACCENT : COUL_TEXTE_2;
    lv_obj_set_style_bg_color(btnQuestion[i], actif ? lv_color_hex(c) : lv_color_hex(COUL_CARTE), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(btnQuestion[i], 0),
                                actif ? lv_color_hex(COUL_FOND) : lv_color_hex(COUL_TEXTE), 0);
  }
}

static void fermerQuestion() {
  lv_obj_delete(voileQuestion);
  voileQuestion = nullptr;
  lvglCaptureEncodeur(captureAvant);              // Un jeu en cours retrouve sa molette
}

static void ouvrirQuestion() {
  veilleReveiller();
  captureAvant = lvglCaptureActive();
  lvglCaptureEncodeur(true);
  choixQuestion = 0;

  voileQuestion = uiCreerVoile();
  lv_obj_t *titre = creerTexteAlerte(voileQuestion, uiGabarit().grande, COUL_ACCENT);
  lv_label_set_text(titre, T("Mise a jour", "Update"));
  lv_obj_t *texte = creerTexteAlerte(voileQuestion, uiGabarit().texte, COUL_TEXTE);
  lv_label_set_text_fmt(texte, T("SilkyOS %s est disponible.\nL'installer maintenant ?",
                                 "SilkyOS %s is available.\nInstall it now?"), fotaVersionDistante());

  const char *noms[2] = { T("Installer", "Install"), T("Plus tard", "Later") };
  for (uint8_t i = 0; i < 2; i++) {
    lv_obj_t *b = lv_obj_create(voileQuestion);   // Pas un bouton : il n'entre pas dans le groupe
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, lv_pct(60), LV_SIZE_CONTENT);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_ver(b, uiPx(8), 0);
    lv_obj_t *l = creerTexte(b, uiGabarit().texte, COUL_TEXTE);
    lv_label_set_text(l, noms[i]);
    lv_obj_center(l);
    btnQuestion[i] = b;
  }
  dessinerChoix();
}

static void majQuestion() {
  if (!voileQuestion) {
    if (fotaEtat() == FOTA_DISPONIBLE && fotaBuildDistant() != buildRepousse &&
        !voileAlerte && netOtaEtat() == OTA_AUCUN) {
      ouvrirQuestion();
    }
    return;
  }

  int32_t r = lvglPopRotation();
  if (r != 0) {
    choixQuestion = r > 0 ? 1 : 0;
    dessinerChoix();
  }
  if (lvglPopClic()) {
    if (choixQuestion == 0) fotaInstaller();      // L'écran de progression va s'afficher
    else                    buildRepousse = fotaBuildDistant();
    fermerQuestion();
  }
}

// ================= Notifications du téléphone =================
// Reçues par la tâche Bluetooth : recopiées sous verrou, affichées par la tâche de l'UI
static portMUX_TYPE verrouNotif = portMUX_INITIALIZER_UNLOCKED;
static char     nApp[24], nTitre[48], nTexte[160];
static volatile bool notifRecue = false;
static lv_obj_t *bandeau = nullptr, *bApp, *bTitre, *bTexte;
static uint32_t  bandeauJusqua = 0;

void notifsMemoriser(const char *app, const char *titre, const char *texte);   // AppNotifs.cpp

void uiNotifier(const char *app, const char *titre, const char *texte) {
  portENTER_CRITICAL(&verrouNotif);
  strlcpy(nApp, app, sizeof(nApp));
  strlcpy(nTitre, titre, sizeof(nTitre));
  strlcpy(nTexte, texte, sizeof(nTexte));
  notifRecue = true;
  portEXIT_CRITICAL(&verrouNotif);
}

static void creerBandeau() {
  bandeau = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(bandeau);
  lv_obj_set_size(bandeau, lv_pct(94), LV_SIZE_CONTENT);
  lv_obj_align(bandeau, LV_ALIGN_TOP_MID, 0, uiPx(4));
  lv_obj_set_style_bg_color(bandeau, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_bg_opa(bandeau, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bandeau, uiPx(12), 0);
  lv_obj_set_style_border_side(bandeau, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(bandeau, uiPx(4), 0);
  lv_obj_set_style_border_color(bandeau, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_pad_all(bandeau, uiPx(8), 0);
  lv_obj_set_style_pad_row(bandeau, uiPx(1), 0);
  lv_obj_set_style_shadow_width(bandeau, uiPx(16), 0);
  lv_obj_set_style_shadow_color(bandeau, lv_color_black(), 0);
  lv_obj_set_style_shadow_opa(bandeau, LV_OPA_70, 0);
  lv_obj_set_flex_flow(bandeau, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollable(bandeau, false);
  lv_obj_set_clickable(bandeau, false);

  bApp   = creerTexte(bandeau, uiGabarit().mini,  COUL_ACCENT);
  bTitre = creerTexte(bandeau, uiGabarit().texte, COUL_TEXTE);
  bTexte = creerTexte(bandeau, uiGabarit().mini,  COUL_TEXTE_2);
  lv_obj_t *ls[] = { bApp, bTitre, bTexte };
  for (lv_obj_t *l : ls) {
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  }
  lv_obj_set_height(bTitre, lv_font_get_line_height(uiGabarit().texte));
  lv_obj_set_height(bTexte, lv_font_get_line_height(uiGabarit().mini) * 3);   // 3 lignes au plus
}

static void majNotif() {
  if (notifRecue) {
    portENTER_CRITICAL(&verrouNotif);
    notifRecue = false;
    char app[24], titre[48], texte[160];
    strlcpy(app, nApp, sizeof(app)); strlcpy(titre, nTitre, sizeof(titre)); strlcpy(texte, nTexte, sizeof(texte));
    portEXIT_CRITICAL(&verrouNotif);

    if (bandeau) lv_obj_delete(bandeau);           // Recréé : suit le thème et la rotation actuels
    creerBandeau();
    lv_label_set_text(bApp, app);
    lv_label_set_text(bTitre, titre[0] ? titre : app);
    lv_label_set_text(bTexte, texte);
    lv_obj_set_hidden(bTexte, texte[0] == '\0');
    lv_obj_move_foreground(bandeau);
    veilleReveiller();
    bandeauJusqua = millis() + 6000;
    notifsMemoriser(app, titre, texte);
  }
  if (bandeau && (int32_t)(millis() - bandeauJusqua) > 0) {
    lv_obj_delete(bandeau);
    bandeau = nullptr;
  }
}

// ================= API interne =================
void superpositionsCreer() { creerEcranMaj(); }
void superpositionsMaj()   { majEcranMaj(); majQuestion(); majNotif(); }

bool superpositionBloque() {
  uint8_t ota = netOtaEtat();
  return voileAlerte || voileQuestion || ota == OTA_EN_COURS || ota == OTA_REUSSI;
}
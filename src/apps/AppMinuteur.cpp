#include <Arduino.h>
#include "../Langue.h"
#include <string.h>
#include "../App.h"
#include "../Theme.h"
#include "../Ui.h"
#include "../Widgets.h"
#include "../Clock.h"

enum { ARRETE, EN_MARCHE, EN_PAUSE };

// ---------- État : conservé même app fermée (le minuteur tourne en fond) ----------
static uint8_t  etat         = ARRETE;
static uint32_t fin          = 0;      // millis() de fin (EN_MARCHE)
static uint32_t restantPause = 0;      // ms restantes (EN_PAUSE)
static uint32_t duree        = 0;      // Durée réglée (ms), pour la barre
static uint8_t  regHeure     = 0;      // Dernier réglage, retrouvé à la prochaine ouverture
static uint8_t  regMin       = 5;
static uint8_t  regSec       = 0;
static bool     ecranOuvert  = false;  // L'app est-elle affichée ? (sinon, ne pas toucher aux widgets)

static lv_obj_t   *blocReglage, *rollerHeure, *rollerMin, *rollerSec;
static lv_obj_t   *blocDecompte, *labelDecompte, *barreDecompte, *labelFin;
static lv_obj_t   *btnAnnuler, *btnPrincipal;
static lv_timer_t *timerMinuteur = nullptr;

static uint32_t restant() {
  if (etat == EN_MARCHE) {
    int32_t r = (int32_t)(fin - millis());
    return r > 0 ? r : 0;
  }
  return etat == EN_PAUSE ? restantPause : 0;
}

// "00\n01\n...\nNN" pour les rouleaux (construit une seule fois)
static const char *options(char *buf, int n) {
  if (buf[0] == '\0') {
    for (int i = 0; i < n; i++) {
      char item[4];
      snprintf(item, sizeof(item), i < n - 1 ? "%02d\n" : "%02d", i);
      strcat(buf, item);
    }
  }
  return buf;
}
static char optsHeure[24 * 3] = "";
static char optsMin[60 * 3]   = "";     // Minutes et secondes : mêmes options 00 → 59

// ---------- Affichage ----------
static void majAffichage() {
  bool reglage = (etat == ARRETE);
  lv_obj_set_hidden(blocReglage,  !reglage);
  lv_obj_set_hidden(blocDecompte, reglage);
  lv_obj_set_hidden(btnAnnuler,   reglage);   // Un objet caché est aussi sauté par l'encodeur

  if (etat == EN_MARCHE) boutonRondSet(btnPrincipal, LV_SYMBOL_PAUSE, COUL_ATTENTION);
  else                   boutonRondSet(btnPrincipal, LV_SYMBOL_PLAY,  COUL_VERT);
}

static void majDecompte(lv_timer_t *) {
  if (etat == ARRETE) return;

  uint32_t r = restant();
  uint32_t s = (r + 999) / 1000;            // Arrondi au-dessus : "00:01" jusqu'au bout
  unsigned long h = s / 3600, m = (s / 60) % 60, sec = s % 60;

  // Avec les heures, "1:05:00" est trop large pour la police géante : un cran en dessous
  const lv_font_t *police = h ? uiGabarit().grande : uiGabarit().geante;
  if (lv_obj_get_style_text_font(labelDecompte, LV_PART_MAIN) != police) {
    lv_obj_set_style_text_font(labelDecompte, police, 0);
  }
  if (h) lv_label_set_text_fmt(labelDecompte, "%lu:%02lu:%02lu", h, m, sec);
  else   lv_label_set_text_fmt(labelDecompte, "%02lu:%02lu", m, sec);
  lv_bar_set_value(barreDecompte, duree ? (int)((uint64_t)r * 1000 / duree) : 0, LV_ANIM_OFF);

  // L'heure à laquelle ça sonnera (en pause, elle avance : T("En pause", "Paused"))
  struct tm t;
  if (etat == EN_PAUSE) {
    lv_label_set_text(labelFin, T("En pause", "Paused"));
  } else if (clockGet(&t)) {
    uint32_t finS = t.tm_hour * 3600UL + t.tm_min * 60UL + t.tm_sec + s;
    lv_label_set_text_fmt(labelFin, T("Sonne a %02lu:%02lu", "Rings at %02lu:%02lu"),
                          (unsigned long)((finS / 3600) % 24), (unsigned long)((finS / 60) % 60));
  } else {
    lv_label_set_text(labelFin, "");
  }
}

// Rouleau façon iOS : 3 lignes visibles, qui tourne en boucle (59 → 00), avec son unité dessous.
// À l'encodeur, trois états bien distincts :
//   repos      : valeur centrale sur fond gris
//   sélectionné : cadre d'accent autour du rouleau (tourner = passer au rouleau suivant)
//   en réglage : valeur centrale sur fond d'accent (après un clic ; tourner = changer la valeur)
static lv_obj_t *creerRouleau(lv_obj_t *parent, const char *opts, uint8_t sel, const char *unite) {
  lv_obj_t *col = lv_obj_create(parent);
  lv_obj_remove_style_all(col);
  lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, uiPx(2), 0);

  lv_obj_t *r = lv_roller_create(col);
  lv_roller_set_options(r, opts, LV_ROLLER_MODE_INFINITE);
  lv_roller_set_visible_row_count(r, 3);
  lv_roller_set_selected(r, sel, LV_ANIM_OFF);
  lv_obj_set_width(r, uiPx(40));            // 3 rouleaux + 2 ":" tiennent dans la carte
  lv_obj_set_style_text_font(r, uiGabarit().titre, 0);
  lv_obj_set_style_radius(r, uiPx(8), 0);
  lv_obj_set_style_bg_color(r, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_text_color(r, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_radius(r, uiPx(6), LV_PART_SELECTED);
  lv_obj_set_style_bg_color(r, lv_color_mix(lv_color_white(), lv_color_hex(COUL_CARTE_FOCUS), 40),
                            LV_PART_SELECTED);
  lv_obj_set_style_text_color(r, lv_color_hex(COUL_TEXTE), LV_PART_SELECTED);

  // Cadre : toujours là (largeur constante), visible seulement quand le rouleau est sélectionné
  lv_obj_set_style_border_width(r, uiPx(2), 0);
  lv_obj_set_style_border_color(r, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_border_opa(r, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_opa(r, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_width(r, 0, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_width(r, 0, LV_STATE_FOCUS_KEY | LV_STATE_EDITED);
  // En réglage : la valeur centrale passe en accent
  lv_obj_set_style_bg_color(r, lv_color_hex(COUL_ACCENT), LV_PART_SELECTED | LV_STATE_EDITED);

  lv_obj_t *u = lv_label_create(col);
  lv_label_set_text(u, unite);
  lv_obj_set_style_text_font(u, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(u, lv_color_hex(COUL_TEXTE_2), 0);
  return r;
}

static lv_obj_t *creerDeuxPoints(lv_obj_t *parent) {
  lv_obj_t *sep = lv_label_create(parent);
  lv_label_set_text(sep, ":");
  lv_obj_set_style_text_font(sep, uiGabarit().titre, 0);
  lv_obj_set_style_text_color(sep, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_pad_bottom(sep, uiPx(14), 0);     // Aligné sur les valeurs, pas sur les unités
  return sep;
}

// ---------- Boutons ----------
static void principalCb(lv_event_t *) {       // Démarrer / Pause / Reprendre
  switch (etat) {
    case ARRETE:
      regHeure = lv_roller_get_selected(rollerHeure);
      regMin   = lv_roller_get_selected(rollerMin);
      regSec   = lv_roller_get_selected(rollerSec);
      duree    = (regHeure * 3600UL + regMin * 60UL + regSec) * 1000UL;
      if (duree == 0) return;                 // Rien à décompter
      fin  = millis() + duree;
      etat = EN_MARCHE;
      break;
    case EN_MARCHE:
      restantPause = restant();
      etat = EN_PAUSE;
      break;
    case EN_PAUSE:
      fin  = millis() + restantPause;
      etat = EN_MARCHE;
      break;
  }
  majAffichage();
  majDecompte(nullptr);
}

static void annulerCb(lv_event_t *) {
  etat = ARRETE;
  majAffichage();
  lv_group_focus_obj(btnPrincipal);           // Le bouton Annuler vient de disparaître
}

// ---------- Travail de fond : appelé en permanence, app ouverte ou non ----------
void minuteurFond() {
  if (etat == EN_MARCHE && restant() == 0) {
    etat = ARRETE;
    if (ecranOuvert) majAffichage();
    uiAlerte(T("Termine !", "Done!"), T("Minuteur", "Timer"), true);
  }
}

// ---------- API de l'app ----------
void minuteurCreate(lv_obj_t *contenu) {
  ecranOuvert = true;

  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);

  // --- Gauche : le réglage ou le décompte ---
  lv_obj_t *heros = creerCadran(gauche);           // Directement sur le noir, pleine largeur

  // Mode réglage : trois rouleaux "h : min : s"
  blocReglage = creerRangeeVide(heros);
  lv_obj_set_style_pad_all(blocReglage, 0, 0);
  lv_obj_set_style_pad_column(blocReglage, uiPx(3), 0);
  rollerHeure = creerRouleau(blocReglage, options(optsHeure, 24), regHeure, "h");
  creerDeuxPoints(blocReglage);
  rollerMin = creerRouleau(blocReglage, options(optsMin, 60), regMin, "min");
  creerDeuxPoints(blocReglage);
  rollerSec = creerRouleau(blocReglage, options(optsMin, 60), regSec, "s");

  // Mode décompte : le temps restant en grand + une barre qui se vide
  blocDecompte = lv_obj_create(heros);
  lv_obj_set_size(blocDecompte, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(blocDecompte, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(blocDecompte, 0, 0);
  lv_obj_set_style_pad_all(blocDecompte, 0, 0);
  lv_obj_set_style_pad_row(blocDecompte, uiPx(6), 0);
  lv_obj_set_scrollable(blocDecompte, false);
  lv_obj_set_flex_flow(blocDecompte, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(blocDecompte, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  labelDecompte = lv_label_create(blocDecompte);
  lv_obj_set_style_text_font(labelDecompte, uiGabarit().geante, 0);
  lv_obj_set_style_text_color(labelDecompte, lv_color_hex(COUL_TEXTE), 0);

  barreDecompte = creerProgression(blocDecompte);
  lv_obj_set_width(barreDecompte, lv_pct(95));

  labelFin = lv_label_create(blocDecompte);
  lv_obj_set_style_text_color(labelFin, lv_color_hex(COUL_TEXTE_2), 0);

  // --- Droite : les boutons ronds ---
  lv_obj_t *rangee = creerRangeeBoutons(droite);
  btnAnnuler   = creerBoutonRond(rangee, LV_SYMBOL_CLOSE, COUL_ROUGE, annulerCb);
  btnPrincipal = creerBoutonRond(rangee, LV_SYMBOL_PLAY,  COUL_VERT,  principalCb);

  majAffichage();
  majDecompte(nullptr);
  lv_group_focus_obj(etat == ARRETE ? rollerMin : btnPrincipal);

  timerMinuteur = lv_timer_create(majDecompte, 200, nullptr);
}

void minuteurExit() {
  ecranOuvert = false;
  if (timerMinuteur) { lv_timer_delete(timerMinuteur); timerMinuteur = nullptr; }
  // L'état reste : le minuteur continue, et minuteurFond() surveille la fin
}
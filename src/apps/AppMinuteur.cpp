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
static lv_obj_t   *blocPresets, *heros, *rangeeBoutons, *colGauche, *colDroite;
static bool        perso = false;          // Réglage libre (rouleaux) plutôt que la grille de durées

// Durées toutes prêtes, en secondes ; la dernière case ouvre le réglage libre
static const uint16_t PRESETS[] = { 60, 180, 300, 600, 900, 1800, 3600, 7200 };
static const uint8_t  NB_PRESETS = sizeof(PRESETS) / sizeof(PRESETS[0]);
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
  bool grille  = reglage && !perso;
  lv_obj_set_hidden(blocPresets, !grille);
  lv_obj_set_hidden(heros, grille);
  lv_obj_set_hidden(rangeeBoutons, grille);
  if (colGauche != colDroite) {                // Paysage : la grille prend toute la largeur
    lv_obj_set_hidden(colGauche, grille);
    lv_obj_set_hidden(colDroite, grille);
  }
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
  const lv_font_t *police = h ? uiGabarit().grande : uiGabarit().chiffresAnneau;
  if (lv_obj_get_style_text_font(labelDecompte, LV_PART_MAIN) != police) {
    lv_obj_set_style_text_font(labelDecompte, police, 0);
  }
  if (h) lv_label_set_text_fmt(labelDecompte, "%lu:%02lu:%02lu", h, m, sec);
  else   lv_label_set_text_fmt(labelDecompte, "%02lu:%02lu", m, sec);
  lv_arc_set_value(barreDecompte, duree ? (int)((uint64_t)r * 1000 / duree) : 0);   // L'anneau se vide

  // L'heure à laquelle ça sonnera (en pause, elle avance : T("En pause", "Paused"))
  struct tm t;
  if (etat == EN_PAUSE) {
    lv_label_set_text(labelFin, T("En pause", "Paused"));
  } else if (clockGet(&t)) {
    uint32_t finS = t.tm_hour * 3600UL + t.tm_min * 60UL + t.tm_sec + s;
    lv_label_set_text_fmt(labelFin, T("Sonne à %02lu:%02lu", "Rings at %02lu:%02lu"),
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
  lv_obj_set_width(r, uiPx(42));            // 3 rouleaux + 2 ":" tiennent sur la largeur
  lv_obj_set_style_text_font(r, uiGabarit().grande, 0);
  lv_obj_set_style_text_line_space(r, uiPx(6), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);              // Sur le noir, sans boîte
  lv_obj_set_style_border_width(r, 0, 0);
  lv_obj_set_style_text_color(r, lv_color_mix(lv_color_white(), lv_color_hex(COUL_FOND), 42), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, LV_PART_SELECTED);
  lv_obj_set_style_radius(r, uiPx(10), LV_PART_SELECTED);
  lv_obj_set_style_text_color(r, lv_color_hex(COUL_TEXTE), LV_PART_SELECTED);
  lv_obj_set_style_outline_width(r, 0, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_width(r, 0, LV_STATE_FOCUS_KEY | LV_STATE_EDITED);
  // Sélectionné : la valeur passe en accent ; en réglage : pastille d'accent, chiffres noirs
  lv_obj_set_style_text_color(r, lv_color_hex(COUL_ACCENT), LV_PART_SELECTED | LV_STATE_FOCUS_KEY);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_SELECTED | LV_STATE_EDITED);
  lv_obj_set_style_bg_color(r, lv_color_hex(COUL_ACCENT), LV_PART_SELECTED | LV_STATE_EDITED);
  lv_obj_set_style_text_color(r, lv_color_black(), LV_PART_SELECTED | LV_STATE_EDITED);

  lv_obj_t *u = lv_label_create(col);
  lv_label_set_text(u, unite);
  lv_obj_set_style_text_font(u, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(u, lv_color_hex(COUL_TEXTE_2), 0);
  return r;
}

static lv_obj_t *creerDeuxPoints(lv_obj_t *parent) {
  lv_obj_t *sep = lv_label_create(parent);
  lv_label_set_text(sep, ":");
  lv_obj_set_style_text_font(sep, uiGabarit().grande, 0);
  lv_obj_set_style_text_color(sep, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_pad_bottom(sep, uiPx(18), 0);     // Aligné sur les valeurs, pas sur les unités
  return sep;
}

// ---------- Grille de durées ----------
static void demarrer(uint32_t secondes) {
  regHeure = secondes / 3600;
  regMin   = (secondes / 60) % 60;
  regSec   = secondes % 60;
  duree    = secondes * 1000UL;
  fin      = millis() + duree;
  etat     = EN_MARCHE;
  perso    = false;
  majAffichage();
  majDecompte(nullptr);
  lv_group_focus_obj(btnPrincipal);
}

static void presetCb(lv_event_t *e) {
  uint8_t i = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
  if (i < NB_PRESETS) { demarrer(PRESETS[i]); return; }
  perso = true;                               // Dernière case : réglage libre
  lv_roller_set_selected(rollerHeure, regHeure, LV_ANIM_OFF);
  lv_roller_set_selected(rollerMin,   regMin,   LV_ANIM_OFF);
  lv_roller_set_selected(rollerSec,   regSec,   LV_ANIM_OFF);
  majAffichage();
  lv_group_focus_obj(rollerMin);
}

// Une case ronde : le nombre en grand, l'unité dessous en accent
static lv_obj_t *creerPreset(lv_obj_t *parent, uint8_t i) {
  const Gabarit &g = uiGabarit();
  int32_t d = uiPx(g.paysage ? 70 : 46);           // En paysage : voir la largeur de blocPresets
  lv_obj_t *b = lv_button_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, d, d);
  lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_mix(lv_color_hex(COUL_ACCENT), lv_color_hex(COUL_FOND), 44), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(COUL_ACCENT), LV_STATE_PRESSED);
  lv_obj_set_style_outline_color(b, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_outline_width(b, uiPx(2), LV_STATE_FOCUS_KEY);
  lv_obj_set_style_outline_pad(b, uiPx(2), LV_STATE_FOCUS_KEY);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(b, -uiPx(3), 0);
  lv_obj_add_event_cb(b, presetCb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

  lv_obj_t *n = lv_label_create(b);
  lv_obj_t *u = lv_label_create(b);
  lv_obj_set_style_text_color(n, lv_color_hex(COUL_TEXTE), 0);
  lv_obj_set_style_text_color(u, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_text_font(u, g.paysage ? g.texte : g.mini, 0);
  if (i < NB_PRESETS) {
    uint16_t s = PRESETS[i];
    lv_obj_set_style_text_font(n, g.paysage ? g.grande : g.titre, 0);
    lv_label_set_text_fmt(n, "%u", s >= 3600 ? s / 3600 : s / 60);
    lv_label_set_text(u, s >= 3600 ? "h" : "min");
  } else {
    lv_obj_set_style_text_font(n, g.paysage ? g.titre : g.texte, 0);
    lv_label_set_text(n, LV_SYMBOL_EDIT);
    lv_label_set_text(u, T("Perso", "Custom"));
  }
  return b;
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

static lv_obj_t *presetCourant() {             // La case de la dernière durée lancée
  uint32_t s = regHeure * 3600UL + regMin * 60UL + regSec;
  for (uint8_t i = 0; i < NB_PRESETS; i++) if (PRESETS[i] == s) return lv_obj_get_child(blocPresets, i);
  return lv_obj_get_child(blocPresets, NB_PRESETS);
}

static void annulerCb(lv_event_t *) {
  etat  = ARRETE;
  perso = false;                              // Retour à la grille de durées
  majAffichage();
  lv_group_focus_obj(presetCourant());        // Le bouton Annuler vient de disparaître
}

// ---------- Travail de fond : appelé en permanence, app ouverte ou non ----------
void minuteurFond() {
  if (etat == EN_MARCHE && restant() == 0) {
    etat = ARRETE;
    if (ecranOuvert) majAffichage();
    uiAlerte(T("Terminé !", "Done!"), T("Minuteur", "Timer"), true);
  }
}

// ---------- API de l'app ----------
void minuteurCreate(lv_obj_t *contenu) {
  ecranOuvert = true;

  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);
  colGauche = gauche;
  colDroite = droite;

  // --- La grille de durées, pleine largeur ---
  blocPresets = lv_obj_create(contenu);
  lv_obj_remove_style_all(blocPresets);
  lv_obj_set_size(blocPresets, lv_pct(100), lv_pct(100));    // Rangées centrées dans la hauteur
  lv_obj_set_flex_flow(blocPresets, LV_FLEX_FLOW_ROW_WRAP);
  // Portrait : grille 3 x 3. Paysage : une seule ligne de grandes cases bien espacées, qui
  // défile à la molette (la case choisie vient au centre)
  bool pay = uiPaysage();
  lv_obj_set_flex_align(blocPresets, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(blocPresets, uiPx(8), 0);
  lv_obj_set_style_pad_column(blocPresets, uiPx(pay ? 18 : 8), 0);
  lv_obj_set_style_pad_ver(blocPresets, uiPx(6), 0);
  if (pay) {
    lv_obj_set_flex_flow(blocPresets, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(blocPresets, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(blocPresets, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(blocPresets, LV_SCROLL_SNAP_CENTER);
    lv_obj_set_scrollbar_mode(blocPresets, LV_SCROLLBAR_MODE_OFF);
  } else {
    lv_obj_remove_flag(blocPresets, LV_OBJ_FLAG_SCROLLABLE);
  }
  for (uint8_t i = 0; i <= NB_PRESETS; i++) creerPreset(blocPresets, i);
  if (pay) {                                  // Marges : la première et la dernière case viennent au centre
    lv_obj_update_layout(blocPresets);
    int32_t marge = (lv_obj_get_width(blocPresets) - uiPx(70)) / 2;
    lv_obj_set_style_pad_hor(blocPresets, marge > 0 ? marge : 0, 0);
  }

  // --- Gauche : le réglage libre ou le décompte ---
  heros = creerCadran(gauche);           // Directement sur le noir, pleine largeur

  // Mode réglage : trois rouleaux "h : min : s"
  blocReglage = creerRangeeVide(heros);
  lv_obj_set_style_pad_all(blocReglage, 0, 0);
  lv_obj_set_style_pad_column(blocReglage, uiPx(3), 0);
  rollerHeure = creerRouleau(blocReglage, options(optsHeure, 24), regHeure, "h");
  creerDeuxPoints(blocReglage);
  rollerMin = creerRouleau(blocReglage, options(optsMin, 60), regMin, "min");
  creerDeuxPoints(blocReglage);
  rollerSec = creerRouleau(blocReglage, options(optsMin, 60), regSec, "s");

  // Mode décompte : un anneau qui se vide, le temps restant et l'heure de fin au centre
  lv_obj_t *dedans;
  blocDecompte = creerAnneau(heros, uiPx(uiPaysage() ? 130 : 150), &dedans);
  barreDecompte = blocDecompte;

  labelDecompte = lv_label_create(dedans);
  lv_obj_set_style_text_font(labelDecompte, uiGabarit().chiffresAnneau, 0);
  lv_obj_set_style_text_color(labelDecompte, lv_color_hex(COUL_TEXTE), 0);

  labelFin = lv_label_create(dedans);
  lv_obj_set_style_text_font(labelFin, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelFin, lv_color_hex(COUL_ACCENT), 0);

  // --- Droite : les boutons ronds ---
  rangeeBoutons = creerRangeeBoutons(droite);
  btnAnnuler   = creerBoutonRond(rangeeBoutons, LV_SYMBOL_CLOSE, COUL_ROUGE, annulerCb);
  btnPrincipal = creerBoutonRond(rangeeBoutons, LV_SYMBOL_PLAY,  COUL_VERT,  principalCb);

  perso = false;                              // On rouvre toujours sur la grille
  majAffichage();
  majDecompte(nullptr);
  lv_group_focus_obj(etat == ARRETE ? presetCourant() : btnPrincipal);

  timerMinuteur = lv_timer_create(majDecompte, 200, nullptr);
}

void minuteurExit() {
  ecranOuvert = false;
  if (timerMinuteur) { lv_timer_delete(timerMinuteur); timerMinuteur = nullptr; }
  // L'état reste : le minuteur continue, et minuteurFond() surveille la fin
}
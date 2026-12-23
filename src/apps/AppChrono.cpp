#include <Arduino.h>
#include "../Langue.h"
#include <string.h>
#include "../App.h"
#include "../Ui.h"
#include "../Theme.h"
#include "../Widgets.h"

static const uint8_t NB_TOURS_MAX = 5;

// ---------- État : conservé même app fermée (le chrono tourne en fond) ----------
static bool     enMarche         = false;
static uint32_t debut            = 0;     // millis() au dernier démarrage
static uint32_t accumule         = 0;     // Temps cumulé avant la dernière pause (ms)
static uint32_t tours[NB_TOURS_MAX];      // Durée des derniers tours, le plus récent en [0]
static uint8_t  nbTours          = 0;
static uint16_t numTour          = 0;     // Numéro du dernier tour enregistré
static uint32_t totalDernierTour = 0;     // Temps total au moment du dernier tour

// ---------- Affichage (recréé à chaque ouverture) ----------
static lv_obj_t   *labelTemps, *labelCs, *barreSec, *btnGauche, *btnDroite;
static lv_obj_t   *carteTours, *ligneTour[NB_TOURS_MAX], *numTourL[NB_TOURS_MAX], *tempsTourL[NB_TOURS_MAX];
static lv_timer_t *timerChrono = nullptr;
static uint32_t    derniereSec = UINT32_MAX;

static uint32_t tempsTotal() {
  return accumule + (enMarche ? millis() - debut : 0);
}

static void majTemps(lv_timer_t *) {
  uint32_t t = tempsTotal();

  // Le gros label (52 px) ne change que toutes les secondes : on ne le redessine qu'alors
  uint32_t sec = t / 1000;
  if (sec != derniereSec) {
    derniereSec = sec;
    uint32_t min = sec / 60;
    if (min > 99) min = 99;
    lv_label_set_text_fmt(labelTemps, "%02lu:%02lu", (unsigned long)min, (unsigned long)(sec % 60));
  }
  lv_label_set_text_fmt(labelCs, ".%02lu", (unsigned long)((t / 10) % 100));
  lv_arc_set_value(barreSec, (t % 60000) / 60);                  // Un tour d'anneau par minute
}

static void majBoutons() {
  if (enMarche) {
    boutonRondSet(btnGauche, T("Tour", "Lap"), COUL_TEXTE_2);
    boutonRondSet(btnDroite, LV_SYMBOL_PAUSE, COUL_ATTENTION);
  } else {
    boutonRondSet(btnGauche, LV_SYMBOL_REFRESH, COUL_TEXTE_2);
    boutonRondSet(btnDroite, LV_SYMBOL_PLAY, COUL_VERT);
  }
}

// Les derniers tours, le plus récent en haut ; meilleur en vert, pire en rouge (dès 2 tours)
static void majTours() {
  lv_obj_set_hidden(carteTours, nbTours == 0);
  uint8_t meilleur = 0, pire = 0;
  for (uint8_t i = 1; i < nbTours; i++) {
    if (tours[i] < tours[meilleur]) meilleur = i;
    if (tours[i] > tours[pire])     pire = i;
  }
  for (uint8_t i = 0; i < NB_TOURS_MAX; i++) {
    lv_obj_set_hidden(ligneTour[i], i >= nbTours);
    if (i >= nbTours) continue;
    uint32_t t = tours[i];
    lv_label_set_text_fmt(numTourL[i], T("Tour %u", "Lap %u"), numTour - i);
    lv_label_set_text_fmt(tempsTourL[i], "%02lu:%02lu.%02lu",
                          (unsigned long)(t / 60000), (unsigned long)((t / 1000) % 60),
                          (unsigned long)((t / 10) % 100));
    uint32_t c = COUL_TEXTE;
    if (nbTours >= 2 && i == meilleur) c = COUL_VERT;
    if (nbTours >= 2 && i == pire)     c = COUL_ROUGE;
    lv_obj_set_style_text_color(tempsTourL[i], lv_color_hex(c), 0);
  }
}

// ---------- Boutons ----------
static void droiteCb(lv_event_t *) {           // Démarrer / Pause
  if (enMarche) {
    accumule += millis() - debut;
    enMarche = false;
  } else {
    debut = millis();
    enMarche = true;
  }
  majBoutons();
}

static void gaucheCb(lv_event_t *) {           // Tour (en marche) / Réinitialiser (à l'arrêt)
  if (enMarche) {
    uint32_t t = tempsTotal();
    memmove(&tours[1], &tours[0], (NB_TOURS_MAX - 1) * sizeof(tours[0]));
    tours[0] = t - totalDernierTour;
    totalDernierTour = t;
    numTour++;
    if (nbTours < NB_TOURS_MAX) nbTours++;
  } else {
    accumule = 0;
    nbTours = 0;
    numTour = 0;
    totalDernierTour = 0;
  }
  majBoutons();
  majTours();
  majTemps(nullptr);
}

// ---------- API de l'app ----------
void chronoCreate(lv_obj_t *contenu) {
  derniereSec = UINT32_MAX;                    // Force l'affichage du temps dès l'ouverture

  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);

  // --- Gauche : l'anneau des secondes, le temps au centre ---
  lv_obj_t *cadran = creerCadran(gauche);
  lv_obj_t *dedans;
  barreSec = creerAnneau(cadran, uiPx(uiPaysage() ? 126 : 150), &dedans);

  labelTemps = lv_label_create(dedans);
  lv_obj_set_style_text_font(labelTemps, uiGabarit().chiffresAnneau, 0);
  lv_obj_set_style_text_color(labelTemps, lv_color_hex(COUL_TEXTE), 0);

  labelCs = lv_label_create(dedans);
  lv_obj_set_style_text_font(labelCs, uiGabarit().titre, 0);
  lv_obj_set_style_text_color(labelCs, lv_color_hex(COUL_ACCENT), 0);

  // --- Droite : les boutons ronds, puis les tours ---
  lv_obj_t *rangee = creerRangeeBoutons(droite);
  btnGauche = creerBoutonRond(rangee, "", COUL_TEXTE_2, gaucheCb);
  btnDroite = creerBoutonRond(rangee, "", COUL_VERT,    droiteCb);

  carteTours = creerCarte(droite);
  lv_obj_set_style_pad_row(carteTours, uiPx(4), 0);
  rendreConsultable(carteTours);              // L'encodeur peut descendre jusqu'aux tours
  for (uint8_t i = 0; i < NB_TOURS_MAX; i++) {
    lv_obj_t *l = lv_obj_create(carteTours);
    lv_obj_remove_style_all(l);
    lv_obj_set_size(l, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ligneTour[i] = l;
    numTourL[i] = lv_label_create(l);
    lv_obj_set_style_text_color(numTourL[i], lv_color_hex(COUL_TEXTE_2), 0);
    tempsTourL[i] = lv_label_create(l);
  }

  majBoutons();
  majTours();
  majTemps(nullptr);
  lv_group_focus_obj(btnDroite);               // Prêt à démarrer

  timerChrono = lv_timer_create(majTemps, 50, nullptr);   // 20 images/s pour les centièmes
}

void chronoExit() {
  if (timerChrono) { lv_timer_delete(timerChrono); timerChrono = nullptr; }
  // L'état (enMarche, accumule...) reste : le chrono continue de tourner
}
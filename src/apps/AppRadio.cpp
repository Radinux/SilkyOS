#include <Arduino.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "../App.h"
#include "../Ui.h"
#include "../Radio.h"
#include "../Theme.h"
#include "../Langue.h"
#include "../Icones.h"
#include "../Widgets.h"
#include "../Lvgl.h"

// =====================================================================================
//  Radio FM.
//  Face : nom et texte RDS, grande fréquence en chiffres fins, signal, et la règle d'accord
//  qui défile sous une aiguille fixe. La molette accorde toujours ; un clic ouvre le menu
//  (volume, recherche, favori, stations, marche). L'encodeur est capturé : le menu
//  dessine lui-même sa sélection.
//  Page Stations : scan de la bande, mode signal faible, favoris et stations trouvées.
// =====================================================================================
static const int F_MIN = RADIO_F_MIN / 10, F_MAX = RADIO_F_MAX / 10;   // En 100 kHz : 875 à 1080
static const uint32_t COUL_FAVORI = 0xFFD60A;
static const int NB_REPERES = 6;

enum Action { A_VOLUME, A_SUIVANTE, A_PRECEDENTE, A_FAVORI, A_STATIONS, A_POWER, NB_ACTIONS };
static const uint32_t MENU_DELAI = 6000;   // ms sans action : le menu se referme

static lv_obj_t   *labelNom, *labelTexte, *labelFreq, *labelStereo, *barres[5];
static lv_obj_t   *regle, *toile, *aiguille, *reperes[NB_REPERES];
static lv_obj_t   *menu, *lignes[NB_ACTIONS], *icones[NB_ACTIONS], *textes[NB_ACTIONS], *labelVol, *barreVol;
static lv_timer_t *timerRadio = nullptr;
static bool        coupeeParUtilisateur = false;   // Pas de rallumage auto en revenant des Stations

// La règle : une toile redessinée quand la fréquence change (tampon gardé en PSRAM)
static uint16_t *pixRegle = nullptr;
static int       RW, RH, PAS, tailleRegle = 0;
static uint16_t  stations[RADIO_MAX_STATIONS];
static uint8_t   nbStations;

// Ce qui est affiché : on ne redessine que les changements
static uint16_t  fAffichee;
static char      nomAffiche[16], texteAffiche[65];
static uint8_t   compteurSignal;

// Le menu
static bool      menuOuvert, reglageVolume;
static uint8_t   choix;
static uint32_t  derniereAction;

// ---------- Couleurs ----------
static inline uint16_t u16(lv_color_t c) { return lv_color_to_u16(c); }
static inline lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

// ---------- Petits constructeurs ----------
static lv_obj_t *zone(lv_obj_t *parent, lv_flex_flow_t sens) {
  lv_obj_t *z = lv_obj_create(parent);
  lv_obj_remove_style_all(z);
  lv_obj_set_size(z, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(z, sens);
  lv_obj_set_flex_align(z, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_clickable(z, false);
  lv_obj_set_scrollable(z, false);
  return z;
}

static lv_obj_t *texte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, hex(couleur), 0);
  lv_label_set_text(l, "");
  return l;
}

// ---------- La règle d'accord ----------
static bool estStationTrouvee(int c) {
  for (uint8_t i = 0; i < nbStations; i++) if (stations[i] / 10 == c) return true;
  return false;
}

static void rect(int x, int y, int w, int h, uint16_t c) {
  int x1 = min(RW, x + w), y1 = min(RH, y + h);
  for (int yy = max(0, y); yy < y1; yy++) {
    uint16_t *l = pixRegle + yy * RW;
    for (int xx = max(0, x); xx < x1; xx++) l[xx] = c;
  }
}

static uint8_t estompe(int x) {                  // 255 au centre, 0 aux bords : la règle s'efface
  int32_t d = abs(x - RW / 2) * 256 / (RW / 2);
  return d >= 256 ? 0 : 255 - d * d / 256;
}

static void dessinerRegle() {
  if (!pixRegle) return;
  const lv_color_t fond = hex(COUL_FOND), clair = hex(COUL_TEXTE), gris = hex(COUL_TEXTE_2);
  const uint16_t f16 = u16(fond);
  for (int i = 0; i < RW * RH; i++) pixRegle[i] = f16;

  int fc = radioFrequence() / 10, demi = RW / (2 * PAS) + 1;
  int base = RH - uiPx(10);                      // Pied des graduations ; les points en dessous
  for (int c = max(F_MIN, fc - demi); c <= min(F_MAX, fc + demi); c++) {
    int x = RW / 2 + (c - fc) * PAS;
    uint8_t m = estompe(x);
    bool mhz = c % 10 == 0, demiMhz = c % 5 == 0;
    int h = mhz ? uiPx(14) : demiMhz ? uiPx(9) : uiPx(5);
    rect(x, base - h, 1, h, u16(lv_color_mix(mhz ? clair : gris, fond, mhz ? m : m * 2 / 3)));
    if (radioEstFavori(c * 10))    rect(x - 1, base + uiPx(4), 3, 3, u16(lv_color_mix(hex(COUL_FAVORI), fond, m)));
    else if (estStationTrouvee(c)) rect(x, base + uiPx(4), 1, 2, u16(lv_color_mix(gris, fond, m)));
  }

  // Les MHz au-dessus des grandes graduations, estompés eux aussi
  int premier = ((fc - demi + 9) / 10) * 10;
  for (int k = 0; k < NB_REPERES; k++) {
    int c = premier + 10 * k, x = RW / 2 + (c - fc) * PAS;
    bool visible = c >= F_MIN && c <= F_MAX && x >= 0 && x < RW;
    lv_obj_set_hidden(reperes[k], !visible);
    if (!visible) continue;
    lv_label_set_text_fmt(reperes[k], "%d", c / 10);
    lv_obj_set_style_text_opa(reperes[k], estompe(x), 0);
    lv_obj_set_pos(reperes[k], x - uiPx(15), base - uiPx(16) - lv_font_get_line_height(uiGabarit().mini));
  }
  lv_image_cache_drop(lv_canvas_get_draw_buf(toile));
  lv_obj_invalidate(toile);
}

// ---------- Affichage ----------
static void majTexte(lv_obj_t *l, char *memo, size_t taille, const char *texte) {
  if (strcmp(memo, texte) == 0) return;          // Sans relancer le défilement
  strlcpy(memo, texte, taille);
  lv_label_set_text(l, texte);
}

static void majFrequence() {
  uint16_t f = radioFrequence();
  fAffichee = f;
  lv_label_set_text_fmt(labelFreq, "%u.%u", f / 100, (f / 10) % 10);
  lv_obj_set_style_bg_color(aiguille, hex(radioEstAllumee() ? COUL_ACCENT : COUL_TEXTE_2), 0);
  dessinerRegle();
}

static void majNom() {
  const char *nom;
  if (!radioEstAllumee())            nom = T("Radio éteinte", "Radio off");
  else if (radioRechercheEnCours())  nom = T("Recherche…", "Seeking…");
  else if (radioNomStation()[0])     nom = radioNomStation();
  else if (radioNomConnu(radioFrequence())[0]) nom = radioNomConnu(radioFrequence());
  else                               nom = "FM";
  majTexte(labelNom, nomAffiche, sizeof(nomAffiche), nom);
  majTexte(labelTexte, texteAffiche, sizeof(texteAffiche),
           radioEstAllumee() && !radioRechercheEnCours() ? radioTexte() : "");
}

static void majSignal() {
  bool on = radioEstAllumee();
  uint8_t r = radioRssi();
  for (int i = 0; i < 5; i++)
    lv_obj_set_style_bg_color(barres[i], hex(on && r >= 8 + 8 * i ? COUL_TEXTE : COUL_CARTE_FOCUS), 0);
  lv_label_set_text(labelStereo, !on ? "" : radioStereo() ? T("Stéréo", "Stereo") : "Mono");
  lv_obj_set_style_text_color(labelStereo, hex(radioStereo() ? COUL_ACCENT : COUL_TEXTE_2), 0);
}

// ---------- Le menu ----------
static void majMenu() {
  bool on = radioEstAllumee(), fav = radioEstFavori(radioFrequence());
  lv_label_set_text_fmt(labelVol, "%u", radioVolume());
  lv_bar_set_value(barreVol, radioVolume(), LV_ANIM_OFF);
  lv_label_set_text(textes[A_POWER], on ? T("Éteindre", "Turn off") : T("Allumer", "Turn on"));
  for (int i = 0; i < NB_ACTIONS; i++) {
    bool sel = i == choix;
    lv_obj_set_style_bg_color(lignes[i], sel && reglageVolume ? lv_color_mix(hex(COUL_ACCENT), hex(COUL_CARTE), 70)
                                                              : themeTeinteFocus(), 0);
    lv_obj_set_style_bg_opa(lignes[i], sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(textes[i], hex(sel ? COUL_TEXTE : COUL_TEXTE_2), 0);
    lv_obj_set_style_text_color(icones[i], hex(sel ? COUL_TEXTE : COUL_TEXTE_2), 0);
  }
  lv_obj_set_style_text_color(icones[A_FAVORI], hex(fav ? COUL_FAVORI : choix == A_FAVORI ? COUL_TEXTE : COUL_TEXTE_2), 0);
  lv_obj_set_style_text_color(icones[A_POWER], hex(on ? COUL_ROUGE : COUL_VERT), 0);
  lv_obj_set_style_bg_color(barreVol, hex(reglageVolume ? COUL_TEXTE : COUL_ACCENT), LV_PART_INDICATOR);
}

static void ouvrirMenu() {
  menuOuvert = true;
  reglageVolume = false;
  choix = A_VOLUME;
  derniereAction = millis();
  majMenu();
  lv_obj_set_hidden(menu, false);
  lv_obj_scroll_to_y(menu, 0, LV_ANIM_OFF);
}

static void fermerMenu() {
  menuOuvert = reglageVolume = false;
  lv_obj_set_hidden(menu, true);
}

void radioStationsCreate(lv_obj_t *contenu);
void radioStationsExit();

static void ouvrirStations() {
  // La face n'a pas d'onExit quand on ouvre une sous-page : on coupe nous-mêmes son timer
  if (timerRadio) { lv_timer_delete(timerRadio); timerRadio = nullptr; }
  lvglCaptureEncodeur(false);                    // La page Stations se parcourt normalement
  radioArreterRecherche();
  uiOuvrirPage("Stations", radioStationsCreate, radioStationsExit);
}

static void allumerSiBesoin() {
  if (!radioEstAllumee()) { coupeeParUtilisateur = false; radioAllumer(); }
}

static void executer(uint8_t a) {
  switch (a) {
    case A_VOLUME:     reglageVolume = true; majMenu(); return;   // Le menu reste ouvert
    case A_SUIVANTE:   allumerSiBesoin(); radioChercher(1);  break;
    case A_PRECEDENTE: allumerSiBesoin(); radioChercher(-1); break;
    case A_FAVORI:     radioBasculerFavori(radioFrequence()); dessinerRegle(); break;
    case A_STATIONS:   fermerMenu(); ouvrirStations(); return;
    case A_POWER:
      if (radioEstAllumee()) { radioEteindre(); coupeeParUtilisateur = true; }
      else {
        coupeeParUtilisateur = false;
        if (!radioAllumer()) majTexte(labelNom, nomAffiche, sizeof(nomAffiche), T("SI4732 introuvable", "SI4732 not found"));
      }
      majFrequence();
      majSignal();
      break;
  }
  fermerMenu();
}

// ---------- La molette ----------
static int gain(int crans) {                     // Tourner vite : plus grands pas
  int n = abs(crans);
  return n >= 3 ? 5 : n == 2 ? 2 : 1;
}

static void accorder(int crans) {
  if (radioRechercheEnCours()) radioArreterRecherche();
  if (!radioEstAllumee() && !coupeeParUtilisateur) radioAllumer();
  int v = constrain(radioFrequence() / 10 + crans * gain(crans), F_MIN, F_MAX);
  radioSetFrequence(v * 10);
  majFrequence();
}

static void molette(int crans, bool clic) {
  if (!menuOuvert) {
    if (crans) accorder(crans);
    if (clic) ouvrirMenu();
    return;
  }
  if (crans || clic) derniereAction = millis();
  if (reglageVolume) {
    if (crans) {
      radioSetVolume(constrain((int)radioVolume() + crans * gain(crans), 0, 63));
      majMenu();
    }
    if (clic) fermerMenu();
    return;
  }
  if (crans) {
    choix = constrain((int)choix + crans, 0, NB_ACTIONS - 1);
    majMenu();
    lv_obj_scroll_to_view(lignes[choix], LV_ANIM_ON);
  }
  if (clic) executer(choix);
}

// Toutes les 50 ms : molette, recherche, RDS, signal
static void boucle(lv_timer_t *) {
  radioTick();
  molette(lvglPopRotation(), lvglPopClic());
  if (!timerRadio) return;                       // Partie vers la page Stations
  if (menuOuvert && millis() - derniereAction > MENU_DELAI) fermerMenu();
  if (radioFrequence() != fAffichee) majFrequence();
  majNom();
  if (++compteurSignal >= 10) { compteurSignal = 0; majSignal(); }
}

// ---------- Construction ----------
// Une ligne du menu : l'icône dans une colonne fixe, puis le texte
static lv_obj_t *ligneMenu(Action a, const char *ico, const lv_font_t *policeIco, const char *txt) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *l = zone(menu, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(l, uiPx(6), 0);
  lv_obj_set_style_pad_ver(l, uiPx(g.paysage ? 3 : 6), 0);
  lv_obj_set_style_pad_column(l, uiPx(8), 0);
  lv_obj_set_style_radius(l, uiPx(8), 0);
  icones[a] = texte(l, policeIco, COUL_TEXTE_2);
  lv_label_set_text(icones[a], ico);
  lv_obj_set_width(icones[a], uiPx(20));
  lv_obj_set_style_text_align(icones[a], LV_TEXT_ALIGN_CENTER, 0);
  textes[a] = texte(l, g.texte, COUL_TEXTE_2);
  lv_label_set_text(textes[a], txt);
  lignes[a] = l;
  return l;
}

static void creerMenu(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  menu = lv_obj_create(contenu);
  lv_obj_remove_style_all(menu);
  lv_obj_add_flag(menu, LV_OBJ_FLAG_FLOATING);
  lv_obj_set_width(menu, lv_pct(g.paysage ? 60 : 100));
  lv_obj_set_height(menu, LV_SIZE_CONTENT);
  lv_obj_align(menu, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_style_bg_color(menu, hex(COUL_CARTE), 0);
  lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(menu, uiPx(14), 0);
  lv_obj_set_style_pad_all(menu, uiPx(5), 0);
  lv_obj_set_style_pad_row(menu, uiPx(1), 0);
  lv_obj_set_flex_flow(menu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollbar_mode(menu, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_clickable(menu, false);

  lv_obj_t *vol = ligneMenu(A_VOLUME, LV_SYMBOL_VOLUME_MAX, g.texte, "");
  lv_obj_set_hidden(textes[A_VOLUME], true);     // Le volume : une barre et sa valeur
  barreVol = lv_bar_create(vol);
  lv_obj_set_flex_grow(barreVol, 1);
  lv_obj_set_height(barreVol, uiPx(4));
  lv_bar_set_range(barreVol, 0, 63);
  lv_obj_set_style_bg_color(barreVol, hex(COUL_CARTE_FOCUS), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(barreVol, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(barreVol, uiPx(2), LV_PART_MAIN);
  lv_obj_set_style_radius(barreVol, uiPx(2), LV_PART_INDICATOR);
  labelVol = texte(vol, g.texte, COUL_TEXTE);
  lv_obj_set_width(labelVol, uiPx(20));
  lv_obj_set_style_text_align(labelVol, LV_TEXT_ALIGN_RIGHT, 0);

  ligneMenu(A_SUIVANTE,   LV_SYMBOL_NEXT, g.texte, T("Suivante", "Next"));
  ligneMenu(A_PRECEDENTE, LV_SYMBOL_PREV, g.texte, T("Précédente", "Previous"));
  ligneMenu(A_FAVORI,     ICO_ETOILE, g.icone, T("Favori", "Favourite"));
  ligneMenu(A_STATIONS,   ICO_LISTE, g.icone, "Stations");
  ligneMenu(A_POWER,      LV_SYMBOL_POWER, g.texte, "");
  lv_obj_set_hidden(menu, true);
}

static void creerSignal(lv_obj_t *parent) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *s = zone(parent, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(s, g.paysage ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(s, uiPx(8), 0);
  lv_obj_t *groupe = zone(s, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(groupe, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(groupe, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(groupe, uiPx(2), 0);
  for (int i = 0; i < 5; i++) {
    barres[i] = lv_obj_create(groupe);
    lv_obj_remove_style_all(barres[i]);
    lv_obj_set_size(barres[i], uiPx(2), uiPx(3 + 2 * i));
    lv_obj_set_style_bg_opa(barres[i], LV_OPA_COVER, 0);
    lv_obj_set_style_radius(barres[i], 1, 0);
  }
  labelStereo = texte(s, g.mini, COUL_TEXTE_2);
}

void radioCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  if (!radioEstAllumee() && !coupeeParUtilisateur) radioAllumer();
  nbStations = radioStations(stations, RADIO_MAX_STATIONS);
  lv_obj_set_scrollable(contenu, false);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // --- Le nom, le texte RDS, la fréquence, le signal ---
  lv_obj_t *infos;
  if (g.paysage) {                               // La fréquence à gauche, le reste à côté
    lv_obj_t *haut = zone(contenu, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(haut, uiPx(12), 0);
    labelFreq = texte(haut, g.chiffresPetits, COUL_TEXTE);
    infos = zone(haut, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(infos, 1);
    lv_obj_set_flex_grow(infos, 1);
    lv_obj_set_flex_align(infos, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(infos, uiPx(2), 0);
    labelNom = texte(infos, g.titre, COUL_TEXTE);
    labelTexte = texte(infos, g.mini, COUL_TEXTE_2);
    creerSignal(infos);
  } else {
    infos = zone(contenu, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(infos, uiPx(2), 0);
    labelNom = texte(infos, g.titre, COUL_TEXTE);
    labelTexte = texte(infos, g.mini, COUL_TEXTE_2);
    labelFreq = texte(contenu, g.chiffresPetits, COUL_TEXTE);
    creerSignal(contenu);
  }
  for (lv_obj_t *l : { labelNom, labelTexte }) {
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, g.paysage ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_label_set_long_mode(labelNom, LV_LABEL_LONG_MODE_DOTS);
  lv_label_set_long_mode(labelTexte, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
  lv_obj_set_height(labelTexte, lv_font_get_line_height(g.mini));

  // --- La règle : graduations qui défilent sous une aiguille fixe ---
  regle = lv_obj_create(contenu);
  lv_obj_remove_style_all(regle);
  lv_obj_set_size(regle, lv_pct(100), uiPx(50));
  lv_obj_set_clickable(regle, false);
  lv_obj_set_scrollable(regle, false);
  creerMenu(contenu);

  lv_obj_update_layout(contenu);
  lv_obj_set_style_max_height(menu, lv_obj_get_content_height(contenu), 0);   // Plus haut : il défile
  RW = lv_obj_get_width(regle);
  RH = lv_obj_get_height(regle);
  PAS = uiPx(6);
  if (RW * RH != tailleRegle) {
    heap_caps_free(pixRegle);
    pixRegle = (uint16_t *)heap_caps_malloc(RW * RH * 2, MALLOC_CAP_SPIRAM);
    tailleRegle = pixRegle ? RW * RH : 0;
  }
  toile = lv_canvas_create(regle);
  if (pixRegle) lv_canvas_set_buffer(toile, pixRegle, RW, RH, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_pos(toile, 0, 0);
  for (int k = 0; k < NB_REPERES; k++) {
    reperes[k] = texte(regle, g.mini, COUL_TEXTE_2);
    lv_obj_set_width(reperes[k], uiPx(30));
    lv_obj_set_style_text_align(reperes[k], LV_TEXT_ALIGN_CENTER, 0);
  }
  aiguille = lv_obj_create(regle);               // L'aiguille fixe, au milieu
  lv_obj_remove_style_all(aiguille);
  lv_obj_set_size(aiguille, uiPx(2), RH);
  lv_obj_set_style_bg_opa(aiguille, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(aiguille, 1, 0);
  lv_obj_align(aiguille, LV_ALIGN_TOP_MID, 0, 0);

  fAffichee = 0;
  nomAffiche[0] = texteAffiche[0] = '\0';
  menuOuvert = reglageVolume = false;
  majFrequence();
  majNom();
  majSignal();

  lvglCaptureEncodeur(true);                     // La molette accorde, le clic ouvre le menu
  compteurSignal = 0;
  timerRadio = lv_timer_create(boucle, 50, nullptr);
}

void radioExit() {
  if (timerRadio) { lv_timer_delete(timerRadio); timerRadio = nullptr; }
  lvglCaptureEncodeur(false);
  radioSauver();
  radioEteindre();        // On quitte l'app : la puce et l'ampli s'éteignent (rallumés à la prochaine ouverture)
  coupeeParUtilisateur = false;
}

// =====================================================================================
//  Page Stations
// =====================================================================================
static lv_obj_t   *btnScan, *labelScan, *progScan, *liste;
static lv_timer_t *timerStations = nullptr;
static bool        scanAffiche;

static void choisirCb(lv_event_t *e) {
  radioSetFrequence((uint16_t)(uintptr_t)lv_event_get_user_data(e));
  uiFermerPage();                                // Retour à la face, sur la station choisie
}

static void ajouterStation(uint16_t f) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *b = lv_button_create(liste);
  lv_obj_set_size(b, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(b);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(b, uiPx(8), 0);

  lv_obj_t *lf = texte(b, g.titre, f == radioFrequence() ? COUL_ACCENT : COUL_TEXTE);
  lv_label_set_text_fmt(lf, "%u.%u", f / 100, (f / 10) % 10);
  lv_obj_set_width(lf, uiPx(58));

  lv_obj_t *ln = texte(b, g.texte, COUL_TEXTE_2);
  lv_label_set_text(ln, radioNomConnu(f));
  lv_obj_set_flex_grow(ln, 1);
  lv_obj_set_width(ln, 1);
  lv_label_set_long_mode(ln, LV_LABEL_LONG_MODE_DOTS);

  if (radioEstFavori(f)) {
    lv_obj_t *e = texte(b, g.icone, COUL_FAVORI);
    lv_label_set_text(e, ICO_ETOILE);
  }
  lv_obj_add_event_cb(b, choisirCb, LV_EVENT_CLICKED, (void *)(uintptr_t)f);
}

static void remplirListe() {
  lv_obj_clean(liste);
  uint16_t f[RADIO_MAX_STATIONS];
  uint8_t n = radioFavoris(f, RADIO_MAX_FAVORIS);
  if (n) {
    creerSection(liste, T("Favoris", "Favourites"));
    for (uint8_t i = 0; i < n; i++) ajouterStation(f[i]);
  }
  n = radioStations(f, RADIO_MAX_STATIONS);
  creerSection(liste, T("Trouvées au dernier scan", "Found in last scan"));
  if (!n) {
    lv_obj_t *vide = texte(liste, uiGabarit().mini, COUL_TEXTE_2);
    lv_label_set_text(vide, T("Aucune pour l'instant : lance un scan.", "None yet: run a scan."));
    lv_obj_set_style_pad_left(vide, uiPx(8), 0);
  }
  for (uint8_t i = 0; i < n; i++) ajouterStation(f[i]);
}

static void majScan() {
  bool scan = radioScanEnCours();
  if (scan) {
    uint16_t f = radioFrequence();
    lv_label_set_text_fmt(labelScan, T("Scan… %u.%u MHz", "Scanning… %u.%u MHz"), f / 100, (f / 10) % 10);
    lv_bar_set_value(progScan, radioScanProgres(), LV_ANIM_OFF);
  } else if (scanAffiche) {                      // Il vient de finir
    remplirListe();
    lv_group_focus_obj(btnScan);
  }
  if (scan != scanAffiche || !scan) {
    if (!scan) lv_label_set_text(labelScan, T("Scanner la bande", "Scan the band"));
    lv_obj_set_hidden(progScan, !scan);
  }
  scanAffiche = scan;
}

static void scanCb(lv_event_t *) {
  if (radioScanEnCours()) { radioArreterRecherche(); return; }
  if (!radioEstAllumee()) { coupeeParUtilisateur = false; radioAllumer(); }
  radioScanner();
  majScan();
}

static void faibleCb(lv_event_t *e) {
  radioSetSignalFaible(lv_obj_has_state((lv_obj_t *)lv_event_get_target(e), LV_STATE_CHECKED));
}

static void boucleStations(lv_timer_t *) {
  radioTick();
  if (radioScanEnCours() || scanAffiche) majScan();
}

void radioStationsCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();

  btnScan = lv_button_create(contenu);
  lv_obj_set_size(btnScan, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btnScan);
  lv_obj_set_flex_flow(btnScan, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(btnScan, uiPx(6), 0);
  lv_obj_t *haut = zone(btnScan, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(haut, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(haut, uiPx(8), 0);
  lv_obj_t *ico = texte(haut, g.icone, COUL_ACCENT);
  lv_label_set_text(ico, ICO_RADAR);
  labelScan = texte(haut, g.texte, COUL_TEXTE);
  progScan = creerProgression(btnScan);
  lv_obj_add_event_cb(btnScan, scanCb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *ligne = creerLigne(contenu, T("Signal faible", "Weak signal"));
  lv_obj_t *sw = lv_switch_create(ligne);
  lv_obj_set_size(sw, uiPx(40), uiPx(22));
  lv_obj_set_style_bg_color(sw, hex(COUL_VERT), LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_state(sw, LV_STATE_CHECKED, radioSignalFaible());
  lv_obj_add_event_cb(sw, faibleCb, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_t *aide = texte(contenu, g.mini, COUL_TEXTE_2);
  lv_label_set_text(aide, T("Mono et gain au maximum : moins de souffle sur une antenne de fortune.",
                            "Mono and full gain: less hiss with a makeshift antenna."));
  lv_obj_set_width(aide, lv_pct(100));
  lv_obj_set_style_pad_hor(aide, uiPx(8), 0);
  lv_label_set_long_mode(aide, LV_LABEL_LONG_MODE_WRAP);

  liste = lv_obj_create(contenu);
  lv_obj_remove_style_all(liste);
  lv_obj_set_size(liste, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(liste, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(liste, lv_obj_get_style_pad_row(contenu, LV_PART_MAIN), 0);
  lv_obj_set_clickable(liste, false);
  lv_obj_set_scrollable(liste, false);
  remplirListe();

  scanAffiche = false;
  majScan();
  lv_group_focus_obj(btnScan);
  timerStations = lv_timer_create(boucleStations, 50, nullptr);
}

void radioStationsExit() {
  if (timerStations) { lv_timer_delete(timerStations); timerStations = nullptr; }
  radioArreterRecherche();                       // Scan interrompu : retour à la station d'avant
}

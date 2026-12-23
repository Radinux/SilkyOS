#include <Arduino.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "../App.h"
#include "../Ui.h"
#include "../Radio.h"
#include "../Theme.h"
#include "../Langue.h"
#include "../Icones.h"
#include "../Widgets.h"

// =====================================================================================
//  Radio FM.
//  Face : nom et texte RDS, grande fréquence, puis l'échelle d'accord. La molette accorde
//  directement (l'échelle est en mode édition à l'ouverture) ; un clic la libère pour aller
//  aux boutons : recherche ◀ ▶, stations, favori, volume, marche.
//  Page Stations : scan de la bande, mode signal faible, favoris et stations trouvées.
// =====================================================================================
static const int F_MIN = RADIO_F_MIN / 10, F_MAX = RADIO_F_MAX / 10;   // En 100 kHz : 875 à 1080
static const uint32_t COUL_FAVORI = 0xFFD60A;

static lv_obj_t   *labelNom, *labelTexte, *labelFreq, *labelStereo, *labelDb, *barres[5];
static lv_obj_t   *echelle, *toile, *aiguille, *reperes[4];
static lv_obj_t   *btnFavori, *arcVol, *labelVol, *btnPower;
static lv_timer_t *timerRadio = nullptr;
static bool        coupeeParUtilisateur = false;   // Pas de rallumage auto en revenant des Stations

// L'échelle : une toile redessinée quand la fréquence change (tampon gardé en PSRAM)
static uint16_t *pixEchelle = nullptr;
static int       EW, EH, PAS, tailleEchelle = 0;
static uint16_t  stations[RADIO_MAX_STATIONS];
static uint8_t   nbStations;

// Ce qui est affiché : on ne redessine que les changements
static uint16_t  fAffichee;
static char      nomAffiche[16], texteAffiche[65];
static uint8_t   compteurSignal;
static uint32_t  dernierCran;

// ---------- Couleurs ----------
static inline uint16_t u16(lv_color_t c) { return lv_color_to_u16(c); }
static inline lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

// ---------- Échelle d'accord ----------
static bool estStationTrouvee(int c) {
  for (uint8_t i = 0; i < nbStations; i++) if (stations[i] / 10 == c) return true;
  return false;
}

static void rect(int x, int y, int w, int h, uint16_t c) {
  int x1 = min(EW, x + w), y1 = min(EH, y + h);
  for (int yy = max(0, y); yy < y1; yy++) {
    uint16_t *l = pixEchelle + yy * EW;
    for (int xx = max(0, x); xx < x1; xx++) l[xx] = c;
  }
}

static void dessinerEchelle() {
  if (!pixEchelle) return;
  const uint16_t fond    = u16(hex(COUL_CARTE));
  const uint16_t mineur  = u16(lv_color_mix(hex(COUL_TEXTE_2), hex(COUL_CARTE), 150));
  const uint16_t majeur  = u16(hex(COUL_TEXTE));
  const uint16_t specBas = u16(lv_color_mix(hex(COUL_ACCENT), hex(COUL_CARTE), 60));
  const uint16_t specFort = u16(lv_color_mix(hex(COUL_ACCENT), hex(COUL_CARTE), 150));
  const uint16_t favori  = u16(hex(COUL_FAVORI));
  for (int i = 0; i < EW * EH; i++) pixEchelle[i] = fond;

  int fc = radioFrequence() / 10, demi = EW / (2 * PAS) + 1;
  int hSpectre = EH - uiPx(22);
  const uint8_t *sp = radioSpectre();
  for (int c = max(F_MIN, fc - demi); c <= min(F_MAX, fc + demi); c++) {
    int x = EW / 2 + (c - fc) * PAS;
    uint8_t r = sp[c - F_MIN];                  // Le dernier scan, en barres derrière les graduations
    if (r) {
      int h = min(hSpectre, r * hSpectre / 45);
      rect(x - PAS / 2 + 1, EH - h, PAS - 2, h, estStationTrouvee(c) ? specFort : specBas);
    }
    bool mhz = c % 10 == 0, demiMhz = c % 5 == 0;
    int t = mhz ? uiPx(12) : demiMhz ? uiPx(8) : uiPx(4);
    rect(mhz ? x - 1 : x, EH - t, mhz ? 2 : 1, t, mhz ? majeur : mineur);
    if (radioEstFavori(c * 10)) rect(x - uiPx(2), uiPx(16), uiPx(4), uiPx(4), favori);
  }

  // Les MHz au-dessus des grandes graduations
  int premier = ((fc - demi + 9) / 10) * 10;
  for (int k = 0; k < 4; k++) {
    int m = premier + 10 * k, x = EW / 2 + (m - fc) * PAS;
    bool visible = m >= F_MIN && m <= F_MAX && x > -uiPx(15) && x < EW + uiPx(15);
    lv_obj_set_hidden(reperes[k], !visible);
    if (!visible) continue;
    lv_label_set_text_fmt(reperes[k], "%d", m / 10);
    lv_obj_set_pos(reperes[k], x - uiPx(15), uiPx(1));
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
  if (lv_slider_get_value(echelle) != f / 10) lv_slider_set_value(echelle, f / 10, LV_ANIM_OFF);
  boutonRondSet(btnFavori, ICO_ETOILE, radioEstFavori(f) ? COUL_FAVORI : COUL_TEXTE_2);
  dessinerEchelle();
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
  for (int i = 0; i < 5; i++) {
    bool allume = on && r >= 8 + 8 * i;
    lv_obj_set_style_bg_color(barres[i], allume ? hex(COUL_ACCENT) : hex(COUL_CARTE_FOCUS), 0);
  }
  if (on) lv_label_set_text_fmt(labelDb, "%u dBµV", r);
  else    lv_label_set_text(labelDb, "");
  lv_obj_set_hidden(labelStereo, !on);
  lv_label_set_text(labelStereo, radioStereo() ? T("Stéréo", "Stereo") : "Mono");
  lv_obj_set_style_text_color(labelStereo, radioStereo() ? hex(COUL_ACCENT) : hex(COUL_TEXTE_2), 0);
}

static void majPower() {
  boutonRondSet(btnPower, LV_SYMBOL_POWER, radioEstAllumee() ? COUL_ROUGE : COUL_VERT);
}

static void majVolume() {
  lv_label_set_text_fmt(labelVol, "%u", radioVolume());
}

// Toutes les 50 ms : recherche, RDS, signal
static void boucle(lv_timer_t *) {
  radioTick();
  if (radioFrequence() != fAffichee) majFrequence();
  majNom();
  if (++compteurSignal >= 10) { compteurSignal = 0; majSignal(); }
}

// ---------- Événements ----------
static void echelleCb(lv_event_t *) {
  // Tourner vite fait de plus grands pas (jusqu'à 1 MHz par cran)
  int v = lv_slider_get_value(echelle), avant = radioFrequence() / 10, delta = v - avant;
  if (delta == 0) return;
  uint32_t m = millis(), dt = m - dernierCran;
  dernierCran = m;
  int gain = dt < 35 ? 5 : dt < 70 ? 2 : 1;
  v = constrain(avant + delta * gain, F_MIN, F_MAX);
  if (!radioEstAllumee() && !coupeeParUtilisateur) radioAllumer();
  radioSetFrequence(v * 10);
  majFrequence();
}

static void chercherCb(lv_event_t *e) {
  int8_t sens = (int8_t)(intptr_t)lv_event_get_user_data(e);
  if (radioRechercheEnCours()) { radioArreterRecherche(); return; }   // Deuxième clic : stop
  if (!radioEstAllumee()) { coupeeParUtilisateur = false; radioAllumer(); majPower(); }
  radioChercher(sens);
}

static void favoriCb(lv_event_t *) {
  radioBasculerFavori(radioFrequence());
  majFrequence();
}

static void volumeCb(lv_event_t *) {
  radioSetVolume(lv_arc_get_value(arcVol));
  majVolume();
}

static void powerCb(lv_event_t *) {
  if (radioEstAllumee()) {
    radioEteindre();
    coupeeParUtilisateur = true;
  } else {
    coupeeParUtilisateur = false;
    if (!radioAllumer()) { majTexte(labelNom, nomAffiche, sizeof(nomAffiche), T("SI4732 introuvable", "SI4732 not found")); return; }
  }
  majPower();
  majSignal();
}

void radioStationsCreate(lv_obj_t *contenu);
void radioStationsExit();

static void stationsCb(lv_event_t *) {
  // La face n'a pas d'onExit quand on ouvre une sous-page : on coupe nous-mêmes son timer
  if (timerRadio) { lv_timer_delete(timerRadio); timerRadio = nullptr; }
  radioArreterRecherche();
  uiOuvrirPage("Stations", radioStationsCreate, radioStationsExit);
}

// ---------- Construction ----------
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

static void anneauFocus(lv_obj_t *o) {          // Le même anneau que les boutons ronds
  for (lv_state_t s : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {
    lv_obj_set_style_outline_width(o, uiPx(2), s);
    lv_obj_set_style_outline_pad(o, uiPx(3), s);
    lv_obj_set_style_outline_opa(o, LV_OPA_COVER, s);
    lv_obj_set_style_outline_color(o, hex(COUL_TEXTE_2), s);
    lv_obj_set_style_outline_color(o, hex(COUL_ACCENT), s | LV_STATE_EDITED);   // En réglage : l'accent
  }
}

static lv_obj_t *bouton(lv_obj_t *rangee, const char *txt, uint32_t couleur, lv_event_cb_t cb, bool icone, void *data = nullptr) {
  lv_obj_t *b = creerBoutonRond(rangee, txt, couleur, nullptr);
  lv_obj_set_size(b, uiPx(40), uiPx(40));
  if (icone) lv_obj_set_style_text_font(lv_obj_get_child(b, 0), uiGabarit().icone, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, data);
  return b;
}

void radioCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();
  if (!radioEstAllumee() && !coupeeParUtilisateur) radioAllumer();
  nbStations = radioStations(stations, RADIO_MAX_STATIONS);

  lv_obj_t *gauche, *droite;
  creerColonnes(contenu, &gauche, &droite);
  lv_obj_set_style_pad_row(gauche, uiPx(2), 0);

  // --- Nom et texte RDS ---
  labelNom = texte(gauche, g.titre, COUL_ACCENT);
  labelTexte = texte(gauche, g.mini, COUL_TEXTE_2);
  for (lv_obj_t *l : { labelNom, labelTexte }) {
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_label_set_long_mode(labelNom, LV_LABEL_LONG_MODE_DOTS);
  lv_label_set_long_mode(labelTexte, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
  lv_obj_set_height(labelTexte, lv_font_get_line_height(g.mini));

  // --- La fréquence en grand ---
  lv_obj_t *ligneFreq = zone(gauche, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(ligneFreq, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(ligneFreq, uiPx(4), 0);
  labelFreq = texte(ligneFreq, g.chiffresAnneau, COUL_TEXTE);
  lv_obj_t *mhz = texte(ligneFreq, g.texte, COUL_TEXTE_2);
  lv_label_set_text(mhz, "MHz");
  lv_obj_set_style_pad_bottom(mhz, uiPx(6), 0);

  // --- Stéréo, barres de signal, dBµV ---
  lv_obj_t *infos = zone(gauche, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(infos, uiPx(6), 0);
  labelStereo = texte(infos, g.mini, COUL_ACCENT);
  lv_obj_set_style_bg_color(labelStereo, hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_bg_opa(labelStereo, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(labelStereo, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(labelStereo, uiPx(6), 0);
  lv_obj_set_style_pad_ver(labelStereo, uiPx(1), 0);
  lv_obj_t *groupeBarres = zone(infos, LV_FLEX_FLOW_ROW);
  lv_obj_set_width(groupeBarres, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(groupeBarres, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(groupeBarres, uiPx(1), 0);
  for (int i = 0; i < 5; i++) {
    barres[i] = lv_obj_create(groupeBarres);
    lv_obj_remove_style_all(barres[i]);
    lv_obj_set_size(barres[i], uiPx(3), uiPx(3 + 2 * i));
    lv_obj_set_style_bg_opa(barres[i], LV_OPA_COVER, 0);
    lv_obj_set_style_radius(barres[i], 1, 0);
  }
  labelDb = texte(infos, g.mini, COUL_TEXTE_2);

  // --- L'échelle d'accord : un slider sans habillage, dessiné dans une toile ---
  echelle = lv_slider_create(gauche);
  lv_obj_remove_style_all(echelle);
  lv_obj_set_size(echelle, lv_pct(100), uiPx(g.paysage ? 40 : 46));
  lv_obj_set_style_radius(echelle, uiPx(10), 0);
  lv_obj_set_style_clip_corner(echelle, true, 0);
  lv_obj_set_style_margin_top(echelle, uiPx(4), 0);
  lv_slider_set_range(echelle, F_MIN, F_MAX);
  anneauFocus(echelle);
  lv_obj_add_event_cb(echelle, echelleCb, LV_EVENT_VALUE_CHANGED, nullptr);

  lv_obj_update_layout(contenu);
  EW = lv_obj_get_width(echelle);
  EH = lv_obj_get_height(echelle);
  PAS = uiPx(7);
  if (EW * EH != tailleEchelle) {
    heap_caps_free(pixEchelle);
    pixEchelle = (uint16_t *)heap_caps_malloc(EW * EH * 2, MALLOC_CAP_SPIRAM);
    tailleEchelle = pixEchelle ? EW * EH : 0;
  }
  toile = lv_canvas_create(echelle);
  if (pixEchelle) lv_canvas_set_buffer(toile, pixEchelle, EW, EH, LV_COLOR_FORMAT_RGB565);
  lv_obj_set_pos(toile, 0, 0);
  for (int k = 0; k < 4; k++) {
    reperes[k] = texte(echelle, g.mini, COUL_TEXTE_2);
    lv_obj_set_width(reperes[k], uiPx(30));
    lv_obj_set_style_text_align(reperes[k], LV_TEXT_ALIGN_CENTER, 0);
  }
  aiguille = lv_obj_create(echelle);             // L'aiguille, au milieu
  lv_obj_remove_style_all(aiguille);
  lv_obj_set_size(aiguille, uiPx(2), EH - uiPx(14));
  lv_obj_set_style_bg_opa(aiguille, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(aiguille, hex(COUL_ACCENT), 0);
  lv_obj_set_style_radius(aiguille, 1, 0);
  lv_obj_align(aiguille, LV_ALIGN_BOTTOM_MID, 0, 0);

  // --- Boutons : recherche, stations, recherche / favori, volume, marche ---
  lv_obj_t *r1 = creerRangeeBoutons(droite);
  lv_obj_t *r2 = creerRangeeBoutons(droite);
  for (lv_obj_t *r : { r1, r2 }) {
    lv_obj_set_style_pad_column(r, uiPx(g.paysage ? 8 : 12), 0);
    lv_obj_set_style_pad_ver(r, uiPx(4), 0);
  }
  bouton(r1, LV_SYMBOL_PREV, COUL_TEXTE, chercherCb, false, (void *)(intptr_t)-1);
  bouton(r1, ICO_LISTE, COUL_ACCENT, stationsCb, true);
  bouton(r1, LV_SYMBOL_NEXT, COUL_TEXTE, chercherCb, false, (void *)(intptr_t)1);
  btnFavori = bouton(r2, ICO_ETOILE, COUL_TEXTE_2, favoriCb, true);

  arcVol = lv_arc_create(r2);                    // Le volume : un anneau, réglé à la molette
  lv_obj_remove_style_all(arcVol);
  lv_obj_set_size(arcVol, uiPx(40), uiPx(40));
  lv_arc_set_range(arcVol, 0, 63);
  lv_arc_set_bg_angles(arcVol, 135, 45);
  lv_arc_set_value(arcVol, radioVolume());
  lv_obj_set_style_arc_width(arcVol, uiPx(4), LV_PART_MAIN);
  lv_obj_set_style_arc_width(arcVol, uiPx(4), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(arcVol, true, LV_PART_MAIN);
  lv_obj_set_style_arc_rounded(arcVol, true, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(arcVol, hex(COUL_CARTE_FOCUS), LV_PART_MAIN);
  lv_obj_set_style_arc_color(arcVol, hex(COUL_ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_radius(arcVol, LV_RADIUS_CIRCLE, 0);
  anneauFocus(arcVol);
  labelVol = texte(arcVol, g.texte, COUL_TEXTE);
  lv_obj_center(labelVol);
  lv_obj_add_event_cb(arcVol, volumeCb, LV_EVENT_VALUE_CHANGED, nullptr);

  btnPower = bouton(r2, LV_SYMBOL_POWER, COUL_VERT, powerCb, false);

  fAffichee = 0;
  nomAffiche[0] = texteAffiche[0] = '\0';
  majFrequence();
  majNom();
  majSignal();
  majPower();
  majVolume();

  // À l'ouverture, la molette accorde tout de suite
  lv_group_focus_obj(echelle);
  lv_group_set_editing(lv_group_get_default(), true);

  compteurSignal = 0;
  timerRadio = lv_timer_create(boucle, 50, nullptr);
}

void radioExit() {
  if (timerRadio) { lv_timer_delete(timerRadio); timerRadio = nullptr; }
  radioArreterRecherche();
  radioSauver();          // La radio continue de jouer : on mémorise juste les réglages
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
  themeCarte(btnScan);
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

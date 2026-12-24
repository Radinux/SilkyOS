#include <Arduino.h>
#include <lvgl.h>
#include "App.h"
#include "Battery.h"
#include "Icones.h"
#include "Lvgl.h"
#include "Theme.h"
#include "Ui.h"
#include "ui/UiInterne.h"

// ================= État de la navigation =================
static int8_t appActive = -1;              // -1 = launcher
static int8_t selection = 0;               // Dernière app ouverte (focus au retour)
static bool   dansPage  = false;           // Une sous-page est ouverte
static void (*pageExit)() = nullptr;
static bool   rechargementDemande = false;

// ================= Défilement à l'encodeur =================
static lv_obj_t     *contenuActif  = nullptr;
static int32_t       cibleScroll   = 0;
static uint32_t      dernierScroll = 0;
static const int32_t PAS_SCROLL    = 40;     // Pixels (de référence) par cran

static void majDefilement() {
  int32_t d = lvglPopScroll();
  if (d == 0 || contenuActif == nullptr) return;

  int32_t y   = lv_obj_get_scroll_y(contenuActif);
  int32_t max = y + lv_obj_get_scroll_bottom(contenuActif);

  // Crans rapprochés : on prolonge la cible en cours, sinon on repart de la position réelle
  // (le focus a pu faire défiler la page entre-temps)
  int32_t base = (millis() - dernierScroll < 300) ? cibleScroll : y;

  cibleScroll = base + d * uiPx(PAS_SCROLL);
  if (cibleScroll < 0)   cibleScroll = 0;
  if (cibleScroll > max) cibleScroll = max;
  dernierScroll = millis();

  lv_obj_scroll_to_y(contenuActif, cibleScroll, LV_ANIM_ON);
}

// ================= Gabarit =================
static const int32_t COURT_REFERENCE = 170;      // Petit côté de la dalle d'origine
static Gabarit gabarit;
static int32_t gabLargeur = -1, gabHauteur = -1;

const Gabarit &uiGabarit() {
  lv_display_t *d = lv_display_get_default();
  int32_t l = lv_display_get_horizontal_resolution(d);
  int32_t h = lv_display_get_vertical_resolution(d);
  if (l == gabLargeur && h == gabHauteur) return gabarit;     // Rien n'a changé
  gabLargeur = l;
  gabHauteur = h;

  Gabarit &g = gabarit;
  g.largeur = l;
  g.hauteur = h;
  g.court   = l < h ? l : h;
  g.paysage = l > h;

  // L'échelle de texte : un seul endroit pour la changer
  g.mini   = &silky_12;               // Inter, avec accents (fonte/generer_polices.sh)
  g.texte  = &silky_14;
  g.titre  = &silky_20;
  g.grande = &silky_28;
  g.geante = &silky_48;
  g.icone  = &silky_icones_20;
  g.iconeGrande = &silky_icones_32;
  g.chiffres       = &silky_chiffres_96;
  g.chiffresMoyens = &silky_chiffres_64;
  g.chiffresPetits = &silky_chiffres_52;
  g.chiffresAnneau = g.paysage ? &silky_chiffres_32 : &silky_chiffres_40;   // Anneaux plus petits en paysage
  return g;
}

int32_t uiPx(int32_t v) {
  return (v * uiGabarit().court + COURT_REFERENCE / 2) / COURT_REFERENCE;
}

// ================= Mise en page =================
bool uiPaysage() { return uiGabarit().paysage; }

// En paysage, les glissements font ressortir le tearing : on passe en fondu
lv_screen_load_anim_t uiAnimEntree() {
  return uiPaysage() ? LV_SCR_LOAD_ANIM_FADE_IN : LV_SCR_LOAD_ANIM_MOVE_LEFT;
}

lv_screen_load_anim_t uiAnimSortie() {
  return uiPaysage() ? LV_SCR_LOAD_ANIM_FADE_IN : LV_SCR_LOAD_ANIM_MOVE_RIGHT;
}

lv_obj_t *uiCentrer(lv_obj_t *obj) {
  lv_obj_set_scrollable(obj, false);
  lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(obj, uiPx(uiPaysage() ? 8 : 14), 0);   // Plus serré en paysage
  return obj;
}

lv_obj_t *uiCreerVoile() {
  lv_obj_t *v = uiCentrer(lv_obj_create(lv_layer_top()));
  lv_obj_set_size(v, lv_pct(100), lv_pct(100));
  lv_obj_set_style_bg_color(v, lv_color_hex(COUL_FOND), 0);
  lv_obj_set_style_bg_opa(v, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(v, 0, 0);
  lv_obj_set_style_radius(v, 0, 0);
  return v;
}

lv_obj_t *uiCreerLogo(lv_obj_t *parent, const lv_font_t *police) {
  lv_obj_t *logo = lv_obj_create(parent);
  lv_obj_set_size(logo, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(logo, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(logo, 0, 0);
  lv_obj_set_style_pad_all(logo, 0, 0);
  lv_obj_set_scrollable(logo, false);
  lv_obj_set_flex_flow(logo, LV_FLEX_FLOW_ROW);          // "Silky" et "OS" collés

  lv_obj_t *silky = lv_label_create(logo);
  lv_label_set_text(silky, "Silky");
  lv_obj_set_style_text_font(silky, police, 0);
  lv_obj_set_style_text_color(silky, lv_color_hex(COUL_TEXTE), 0);

  lv_obj_t *os = lv_label_create(logo);
  lv_label_set_text(os, "OS");
  lv_obj_set_style_text_font(os, police, 0);
  lv_obj_set_style_text_color(os, lv_color_hex(COUL_ACCENT), 0);
  return logo;
}

lv_obj_t *uiCreerEcran(const char *titre, lv_obj_t **ecranOut) {
  lv_group_remove_all_objs(lv_group_get_default());   // Nouvel écran : le focus repart de zéro
  superpositionsNouvelEcran();      // Une alerte ouverte récupère son bouton OK
  bool pay = uiPaysage();

  lv_obj_t *ecran = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(ecran, lv_color_hex(COUL_FOND), 0);
  // En paysage, la barre d'état est une colonne à gauche : toute la hauteur reste au contenu
  lv_obj_set_flex_flow(ecran, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_all(ecran, 0, 0);
  lv_obj_set_style_pad_gap(ecran, 0, 0);

  // --- En-tête : DANS la barre d'état, entre l'heure et la batterie ---
  lv_obj_t *entete = lv_obj_create(ecran);
  lv_obj_set_size(entete, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(entete, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(entete, 0, 0);
  lv_obj_set_style_pad_top(entete, uiPx(2), 0);
  lv_obj_set_style_pad_bottom(entete, uiPx(2), 0);
  lv_obj_set_scrollable(entete, false);

  const lv_font_t *policeTitre = uiGabarit().texte;

  // Dans une app, le centre de la barre d'état montre le WiFi et le Bluetooth (Barres.cpp) :
  // l'en-tête ne fait que réserver la hauteur de la barre. Le launcher, lui, y met le logo.
  if (pay) {                                   // Colonne de la barre verticale (pas de logo)
    lv_obj_set_size(entete, barresLargeur(), lv_pct(100));
  } else if (titre) {
    lv_obj_set_height(entete, lv_font_get_line_height(policeTitre) + 2 * uiPx(2));
  } else {
    lv_obj_center(uiCreerLogo(entete, policeTitre));
  }
  barresConnexion(pay || titre != nullptr);

  // --- Zone de contenu ---
  lv_obj_t *contenu = lv_obj_create(ecran);
  if (pay) lv_obj_set_height(contenu, lv_pct(100));
  else     lv_obj_set_width(contenu, lv_pct(100));
  lv_obj_set_flex_grow(contenu, 1);
  lv_obj_set_style_radius(contenu, 0, 0);
  lv_obj_set_style_border_width(contenu, 0, 0);
  lv_obj_set_style_bg_opa(contenu, LV_OPA_TRANSP, 0);
  lv_obj_set_style_pad_top(contenu, uiPx(pay ? 8 : 6), 0);
  lv_obj_set_style_pad_bottom(contenu, uiPx(pay ? 8 : 16), 0);
  lv_obj_set_style_pad_left(contenu, uiPx(pay ? 2 : 8), 0);
  lv_obj_set_style_pad_right(contenu, uiPx(12), 0);     // Place pour la barre de défilement
  lv_obj_set_style_pad_row(contenu, uiPx(8), 0);

  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_width(contenu, uiPx(3), LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(contenu, uiPx(3), LV_PART_SCROLLBAR);

  lv_obj_set_flex_flow(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  *ecranOut = ecran;
  return contenu;
}

void uiChargerEcran(lv_obj_t *ecran, lv_obj_t *contenu, lv_screen_load_anim_t anim) {
  contenuActif = contenu;                       // C'est lui que l'encodeur fera défiler
  cibleScroll  = 0;
  lv_screen_load_anim(ecran, anim, 200, 0, true);   // true = supprime l'ancien écran
}

// ================= Navigation =================
void uiAfficherMenu(lv_screen_load_anim_t anim) {
  appActive = -1;
  themeAccentApp(0);                            // Le menu reprend la couleur du thème
  launcherAfficher(selection, anim);
  barresMontrer();                              // Pas sur le boot screen, partout ensuite
}

// Note : onCreate d'une app est rappelée quand on revient d'une de ses sous-pages
void uiOuvrirApp(int8_t index, lv_screen_load_anim_t anim) {
  selection = appActive = index;
  themeAccentApp(apps[index].couleur);          // Chaque app a sa couleur

  lv_obj_t *ecran;
  lv_obj_t *contenu = uiCreerEcran(appNom(index), &ecran);
  apps[index].onCreate(contenu);
  uiChargerEcran(ecran, contenu, anim);
}

// Sous-page ouverte : de quoi la reconstruire (uiRecharger : thème, rotation, langue)
static const char *pageTitre  = nullptr;
static void      (*pageCreate)(lv_obj_t *) = nullptr;

void uiOuvrirPage(const char *titre, void (*onCreate)(lv_obj_t *), void (*onExit)()) {
  dansPage   = true;
  pageExit   = onExit;
  pageTitre  = titre;
  pageCreate = onCreate;

  lv_obj_t *ecran;
  lv_obj_t *contenu = uiCreerEcran(titre, &ecran);
  onCreate(contenu);
  uiChargerEcran(ecran, contenu, uiAnimEntree());
}

// Nettoie la sous-page (timers...) sans changer d'écran
static void quitterPage() {
  if (pageExit) pageExit();
  pageExit = nullptr;
  dansPage = false;
}

static void fermerPage() {                      // Moyen depuis une sous-page
  quitterPage();
  uiOuvrirApp(appActive, uiAnimSortie());
}

static void fermerApp() {
  if (dansPage) quitterPage();
  if (apps[appActive].onExit) apps[appActive].onExit();
  uiAfficherMenu(uiAnimSortie());
}

void uiRecharger() {
  rechargementDemande = true;                   // Traité dans uiUpdate(), hors de tout callback
}

static bool fermetureDemandee = false;
void uiFermerPage() {
  fermetureDemandee = true;                     // Comme un appui moyen, au prochain uiUpdate()
}

// ================= API =================
void uiInit() {
  barresCreer();
  superpositionsCreer();     // Après les barres : elles passent par-dessus
  demarrageAfficher();       // Le launcher suivra tout seul, en fondu
}

// Batterie faible : une alerte en passant sous 15 %, une autre sous 5 % (elle rallume l'écran).
// Réarmée dès que Silky est branché ou repassé au-dessus de 20 %.
static void alerteBatterie() {
  static uint8_t palier = 0;            // 0 : rien dit, 1 : alerte 15 % faite, 2 : alerte 5 % faite
  int p = batteryPercent();
  if (batteryOnUsb() || p > 20) { palier = 0; return; }
  if (p <= 5 && palier < 2) {
    palier = 2;
    uiAlerte(T("Batterie vide", "Battery empty"), T("Plus que 5 % : branche Silky", "Only 5% left: plug Silky in"));
  } else if (p <= 15 && palier < 1) {
    palier = 1;
    uiAlerte(T("Batterie faible", "Low battery"), T("15 % restants", "15% left"));
  }
}

void uiUpdate() {
  superpositionsMaj();
  barresMaj();
  veilleMaj(!superpositionBloque());
  alerteBatterie();

  // Travail de fond des apps (minuteur...), qu'elles soient ouvertes ou non
  for (uint8_t i = 0; i < NB_APPS; i++) {
    if (apps[i].onFond) apps[i].onFond();
  }

  // Mise à jour ou alerte à l'écran : navigation suspendue, on jette retour et menu
  if (superpositionBloque()) {
    lvglPopRetour();
    lvglPopMenu();
    return;
  }

  majDefilement();

  if (rechargementDemande) {
    rechargementDemande = false;
    if (appActive < 0)  uiAfficherMenu(LV_SCR_LOAD_ANIM_FADE_IN);
    else if (!dansPage) uiOuvrirApp(appActive, LV_SCR_LOAD_ANIM_FADE_IN);
    else {                                      // Sous-page : on la refait, sans en sortir
      void (*exit)() = pageExit;
      if (exit) exit();
      dansPage = true;
      pageExit = exit;
      lv_obj_t *ecran;
      lv_obj_t *contenu = uiCreerEcran(pageTitre, &ecran);
      pageCreate(contenu);
      uiChargerEcran(ecran, contenu, LV_SCR_LOAD_ANIM_FADE_IN);
    }
  }

  bool retour = lvglPopRetour() || (fermetureDemandee && dansPage);
  fermetureDemandee = false;
  bool menu   = lvglPopMenu();
  if (appActive < 0) return;                    // Déjà dans le launcher

  if (menu || (retour && !dansPage)) fermerApp();    // Long, ou moyen depuis l'app
  else if (retour)                   fermerPage();   // Moyen depuis une sous-page
}
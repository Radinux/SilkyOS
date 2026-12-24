#include <Arduino.h>
#include <lvgl.h>
#include "../App.h"
#include "../Lvgl.h"
#include "../Icones.h"
#include "../Storage.h"
#include "../Theme.h"
#include "../Ui.h"
#include "UiInterne.h"

// Rebond au focus : la tuile se soulève de quelques pixels, avec un léger dépassement.
// Un décalage (translate) ne demande pas de calque, contrairement à un zoom : bien plus léger.
static const lv_style_prop_t PROPS_REBOND[] = {
  LV_STYLE_TRANSLATE_Y, LV_STYLE_PROP_INV                 // INV = fin de liste
};
static lv_style_transition_dsc_t transRebond;
static bool transPrete = false;

// Grille : colonnes de largeur égale (leur nombre suit la largeur de l'écran), rangées à la
// hauteur du contenu. LVGL garde un pointeur vers ces tableaux : ils doivent vivre aussi
// longtemps que l'écran (static).
static int32_t colonnes[6 + 1];
static const uint8_t MAX_RANGEES = 16;
static int32_t rangees[MAX_RANGEES + 1];

static void clicCb(lv_event_t *e) {
  uiOuvrirApp((int8_t)(intptr_t)lv_event_get_user_data(e), uiAnimEntree());
}

// Pastille pleine de la couleur de l'app, icône blanche.
// lueur = halo coloré dessous (en grille seulement : il faut de la place autour)
static lv_obj_t *creerPastille(lv_obj_t *parent, uint8_t i, int32_t taille, int32_t rayon,
                               const lv_font_t *police, bool lueur) {
  lv_color_t couleur = lv_color_hex(apps[i].couleur);

  lv_obj_t *p = lv_obj_create(parent);
  lv_obj_set_size(p, taille, taille);
  lv_obj_set_style_radius(p, rayon, 0);
  lv_obj_set_style_bg_color(p, couleur, 0);
  lv_obj_set_style_border_width(p, 0, 0);
  lv_obj_set_style_pad_all(p, 0, 0);
  lv_obj_set_scrollable(p, false);

  if (lueur) {
    lv_obj_set_style_shadow_width(p, uiPx(12), 0);
    lv_obj_set_style_shadow_color(p, couleur, 0);
    lv_obj_set_style_shadow_opa(p, LV_OPA_50, 0);
    lv_obj_set_style_shadow_offset_y(p, uiPx(3), 0);
  }

  lv_obj_t *icone = lv_label_create(p);
  lv_label_set_text(icone, apps[i].icone);
  lv_obj_set_style_text_font(icone, police, 0);
  lv_obj_set_style_text_color(icone, lv_color_white(), 0);
  lv_obj_center(icone);
  return p;
}

// ---------- Style liste : "[pastille] Nom ........ >" ----------
static lv_obj_t *creerLigneApp(lv_obj_t *parent, uint8_t i) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(btn);
  // Style montre : pas de carte au repos, juste l'icône et le nom sur le noir.
  // La ligne sélectionnée s'allume (fond + anneau d'accent, voir themeCarte).
  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);     // Pilule
  lv_obj_set_style_pad_left(btn, uiPx(6), 0);
  lv_obj_set_style_pad_ver(btn, uiPx(6), 0);
  lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(btn, uiPx(12), 0);

  creerPastille(btn, i, uiPx(38), LV_RADIUS_CIRCLE, uiGabarit().icone, false);

  lv_obj_t *nom = lv_label_create(btn);
  lv_label_set_text(nom, appNom(i));
  lv_obj_set_style_text_font(nom, uiGabarit().titre, 0);
  lv_obj_set_flex_grow(nom, 1);
  lv_label_set_long_mode(nom, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(nom, 1);
  return btn;
}

// ---------- Style grille : grosse pastille + nom dessous ----------
static lv_obj_t *creerTuileApp(lv_obj_t *parent, uint8_t i) {
  lv_obj_t *btn = lv_button_create(parent);
  lv_obj_set_height(btn, LV_SIZE_CONTENT);       // La largeur, c'est la colonne de la grille qui la donne

  // Tuile transparente au repos, bordure permanente mais invisible (largeur constante)
  lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_shadow_width(btn, 0, 0);
  lv_obj_set_style_border_width(btn, uiPx(2), 0);
  lv_obj_set_style_border_opa(btn, LV_OPA_TRANSP, 0);
  lv_obj_set_style_radius(btn, uiPx(18), 0);
  lv_obj_set_style_pad_ver(btn, uiPx(8), 0);
  lv_obj_set_style_pad_hor(btn, uiPx(2), 0);
  lv_obj_set_style_pad_row(btn, uiPx(6), 0);
  lv_obj_set_style_transition(btn, &transRebond, 0);            // Retour à la normale

  // Au focus : fond éclairé, bordure visible, et la tuile se soulève de 4 px en rebondissant
  const lv_style_selector_t etats[] = { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY };
  for (lv_style_selector_t s : etats) {
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, s);
    lv_obj_set_style_bg_color(btn, lv_color_hex(COUL_CARTE_FOCUS), s);
    lv_obj_set_style_border_opa(btn, LV_OPA_COVER, s);
    lv_obj_set_style_border_color(btn, lv_color_hex(COUL_ACCENT), s);
    lv_obj_set_style_outline_width(btn, 0, s);
    lv_obj_set_style_translate_y(btn, -uiPx(4), s);
    lv_obj_set_style_transition(btn, &transRebond, s);          // Arrivée du focus
  }

  lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  creerPastille(btn, i, uiPx(52), LV_RADIUS_CIRCLE, uiGabarit().iconeGrande, true);

  lv_obj_t *nom = lv_label_create(btn);
  lv_label_set_text(nom, appNom(i));
  lv_obj_set_style_text_font(nom, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(nom, lv_color_hex(COUL_TEXTE), 0);
  return btn;
}

// ---------- Style molette : les apps défilent comme sur une roue ----------
// L'app au centre est grande et vive ; plus on s'en éloigne, plus les apps rapetissent,
// s'assombrissent et s'écartent sur un arc. Portrait : roue verticale. Paysage : horizontale.
// Tout passe par des propriétés sans calque (translate, taille, couleurs) : léger.
// Dimensions de référence (écran de 170 px de petit côté), mises à l'échelle par uiPx().
static const int32_t PAS_PORTRAIT  = 56;    // Hauteur d'une case
static const int32_t PAS_PAYSAGE   = 78;    // Largeur d'une case
static const int32_t PASTILLE      = 36;    // Pastille au repos...
static const int32_t PASTILLE_MAX  = 48;    // ...et au centre
static const int32_t RAYON_ARC     = 520;   // Courbure de la roue (plus petit = plus courbé)
static const int32_t ECART_NOM     = 14;    // Paysage : pastille → nom
static const int32_t ECART_REPERE  = 8;     // Paysage : nom → repère

// Défilement selon la vitesse : lentement, un cran = une app ; plus on tourne vite, plus
// chaque cran compte (jusqu'à GAIN_MAX apps). La roue glisse vers sa cible, puis s'aimante
// sur l'app la plus proche dès qu'on arrête de tourner.
static const float    VITESSE_LENTE = 5.0f;    // Crans/s en dessous desquels un cran = une app
static const float    VITESSE_VITE  = 20.0f;   // Crans/s à partir desquels on atteint GAIN_MAX
static const float    GAIN_MAX      = 1.0f;    // 1 : un cran = une app, jamais de saut
static const uint32_t DELAI_AIMANT  = 120;     // ms sans cran avant de s'aimanter sur une app
static const float    GLISSE        = 0.42f;   // Part du chemin restant parcourue à chaque image

static lv_obj_t   *roue = nullptr;
static lv_timer_t *timerRoue = nullptr;
static float       posRoue = 0, cibleRoue = 0, vitesseRoue = 0;   // px, px, crans/s
static uint32_t    dernierCran = 0;
static bool        aimantee = true;
static int8_t      appFocus = -1;
static lv_obj_t *nomCentre = nullptr;      // Paysage : le nom de l'app du centre, fixe sous la roue

// Applique l'effet roue à chaque case selon sa distance au centre
static void majRoue() {
  if (!roue) return;
  bool pay = uiPaysage();
  int32_t pas = uiPx(pay ? PAS_PAYSAGE : PAS_PORTRAIT);
  int32_t rayon = uiPx(RAYON_ARC), pMin = uiPx(PASTILLE), pMax = uiPx(PASTILLE_MAX);

  lv_area_t zone;
  lv_obj_get_coords(roue, &zone);
  int32_t centre = pay ? (zone.x1 + zone.x2) / 2 : (zone.y1 + zone.y2) / 2;

  int32_t plusProche = INT32_MAX;
  uint8_t appCentre = 0;
  uint32_t n = lv_obj_get_child_count(roue);
  for (uint32_t k = 0; k < n; k++) {
    lv_obj_t *c = lv_obj_get_child(roue, k);
    lv_area_t a;
    lv_obj_get_coords(c, &a);
    int32_t d = (pay ? (a.x1 + a.x2) / 2 : (a.y1 + a.y2) / 2) - centre;
    if (d < 0) d = -d;
    uint8_t i = (uint8_t)(uintptr_t)lv_obj_get_user_data(c);
    if (d < plusProche) { plusProche = d; appCentre = i; }

    // Proximité : 255 au centre, 0 à une case et plus
    int32_t proche = d >= pas ? 0 : 255 - d * 255 / pas;
    // Éclat : 255 au centre, descend jusqu'à ~25 % trois cases plus loin
    int32_t eclat = 255 - d * 190 / (3 * pas);
    if (eclat < 64) eclat = 64;

    // L'arc : la case s'écarte de l'axe en s'éloignant du centre
    int32_t ecart = d * d / (2 * rayon);
    if (pay) lv_obj_set_style_translate_y(c, ecart, 0);
    else     lv_obj_set_style_translate_x(c, ecart, 0);

    lv_obj_t *pastille = lv_obj_get_child(c, 0);
    lv_obj_t *icone    = lv_obj_get_child(pastille, 0);
    lv_obj_t *nom      = lv_obj_get_child(c, 1);      // nullptr en paysage

    int32_t taille = pMin + (pMax - pMin) * proche / 255;
    lv_obj_set_size(pastille, taille, taille);
    lv_obj_set_style_radius(pastille, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pastille,
        lv_color_mix(lv_color_hex(apps[i].couleur), lv_color_hex(COUL_FOND), eclat), 0);
    lv_obj_set_style_text_color(icone, lv_color_mix(lv_color_white(), lv_color_hex(COUL_FOND), eclat), 0);

    bool auCentre = proche > 128;
    lv_obj_set_style_text_font(icone, auCentre ? uiGabarit().iconeGrande : uiGabarit().icone, 0);
    if (nom) {
      lv_obj_set_style_text_font(nom, auCentre ? uiGabarit().titre : uiGabarit().texte, 0);
      lv_obj_set_style_text_color(nom, auCentre ? lv_color_hex(COUL_TEXTE)
          : lv_color_mix(lv_color_hex(COUL_TEXTE_2), lv_color_hex(COUL_FOND), eclat), 0);
    }
  }

  if (nomCentre && n > 0) lv_label_set_text_static(nomCentre, appNom(appCentre));

  // Le focus suit l'app du centre : c'est elle que le clic ouvrira
  if (n > 0 && appCentre != appFocus) {
    appFocus = appCentre;
    lv_group_focus_obj(lv_obj_get_child(roue, appCentre));
  }
}

static int32_t pasRoue() { return uiPx(uiPaysage() ? PAS_PAYSAGE : PAS_PORTRAIT); }

static void roueTick(lv_timer_t *) {
  if (!roue) return;
  int32_t pas = pasRoue();
  float   max = (float)((NB_APPS - 1) * pas);
  uint32_t maintenant = millis();

  int32_t crans = lvglPopRoue();
  if (crans != 0) {
    // Vitesse instantanée, lissée pour ne pas sautiller
    uint32_t dt = maintenant - dernierCran;
    float inst = (dt > 0 && dt < 300) ? 1000.0f * abs(crans) / dt : 0.0f;
    vitesseRoue = (dt >= 300) ? inst : vitesseRoue * 0.5f + inst * 0.5f;
    dernierCran = maintenant;

    float gain = 1.0f;
    if (vitesseRoue > VITESSE_LENTE) {
      gain += (GAIN_MAX - 1.0f) * (vitesseRoue - VITESSE_LENTE) / (VITESSE_VITE - VITESSE_LENTE);
      if (gain > GAIN_MAX) gain = GAIN_MAX;
    }
    cibleRoue += crans * gain * pas;
    // Un peu d'élastique aux bouts, l'aimant ramènera dans les clous
    if (cibleRoue < -pas * 0.4f)      cibleRoue = -pas * 0.4f;
    if (cibleRoue > max + pas * 0.4f) cibleRoue = max + pas * 0.4f;
    aimantee = false;
  }

  if (!aimantee && maintenant - dernierCran > DELAI_AIMANT) {
    cibleRoue = lroundf(cibleRoue / pas) * (float)pas;
    if (cibleRoue < 0)   cibleRoue = 0;
    if (cibleRoue > max) cibleRoue = max;
    aimantee = true;
  }

  float reste = cibleRoue - posRoue;
  if (fabsf(reste) < 0.5f) {
    if (posRoue == cibleRoue) return;             // Immobile : rien à redessiner
    posRoue = cibleRoue;
  } else {
    posRoue += reste * GLISSE;
  }

  int32_t p = lroundf(posRoue);
  if (uiPaysage()) lv_obj_scroll_to_x(roue, p, LV_ANIM_OFF);
  else             lv_obj_scroll_to_y(roue, p, LV_ANIM_OFF);   // → LV_EVENT_SCROLL → majRoue()
}

static void roueScrollCb(lv_event_t *) { majRoue(); }
static void roueSupprCb(lv_event_t *e) {
  // Un rechargement crée la nouvelle roue AVANT de supprimer l'ancienne : ne touche qu'à la sienne
  if (lv_event_get_target(e) != roue) return;
  roue = nomCentre = nullptr;
  if (timerRoue) { lv_timer_delete(timerRoue); timerRoue = nullptr; }
}

static lv_obj_t *creerCaseRoue(lv_obj_t *parent, uint8_t i, bool pay) {
  lv_obj_t *btn = lv_button_create(parent);
  // Aucune surbrillance : c'est la position au centre qui montre la sélection.
  // (En premier : remove_style_all efface aussi la taille.)
  lv_obj_remove_style_all(btn);
  // Paysage : la hauteur est fixée par creerRoue(), une fois la place disponible connue
  if (pay) lv_obj_set_size(btn, pasRoue(), lv_pct(100));
  else     lv_obj_set_size(btn, lv_pct(100), pasRoue());
  lv_obj_set_user_data(btn, (void *)(uintptr_t)i);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_OVERFLOW_VISIBLE);    // Nom au centre plus large que la case
  lv_obj_add_flag(btn, LV_OBJ_FLAG_SNAPPABLE);
  lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);  // C'est roueTick() qui fait défiler
  lv_obj_set_flex_flow(btn, pay ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
  // Paysage : pastille centrée dans la case ; portrait : collée à gauche, nom à droite
  lv_obj_set_flex_align(btn, pay ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(btn, uiPx(10), 0);
  if (!pay) lv_obj_set_style_pad_left(btn, uiPx(12), 0);

  creerPastille(btn, i, uiPx(PASTILLE), LV_RADIUS_CIRCLE, uiGabarit().icone, false);

  if (!pay) {                                // Paysage : le nom est affiché une seule fois, dessous
    lv_obj_t *nom = lv_label_create(btn);
    lv_label_set_text(nom, appNom(i));
  }
  return btn;
}

static void creerRoue(lv_obj_t *ecran, lv_obj_t *contenu, int8_t selection) {
  bool pay = uiPaysage();
  roue = contenu;
  lv_obj_set_flex_flow(contenu, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(contenu, 0, 0);
  lv_obj_set_style_pad_gap(contenu, 0, 0);
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_scroll_dir(contenu, pay ? LV_DIR_HOR : LV_DIR_VER);   // L'arc déborde : jamais dans l'autre sens
  if (pay) lv_obj_set_scroll_snap_x(contenu, LV_SCROLL_SNAP_CENTER);
  else     lv_obj_set_scroll_snap_y(contenu, LV_SCROLL_SNAP_CENTER);
  lv_obj_add_event_cb(contenu, roueScrollCb, LV_EVENT_SCROLL, nullptr);
  lv_obj_add_event_cb(contenu, roueSupprCb, LV_EVENT_DELETE, nullptr);

  lv_obj_t *focus = nullptr;
  for (uint8_t i = 0; i < NB_APPS; i++) {
    lv_obj_t *btn = creerCaseRoue(contenu, i, pay);
    lv_obj_add_event_cb(btn, clicCb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    if (i == selection) focus = btn;
  }

  // Marges pour que la première et la dernière app puissent venir au centre
  lv_obj_update_layout(ecran);
  int32_t pas = pasRoue();
  int32_t marge = ((pay ? lv_obj_get_width(contenu) : lv_obj_get_height(contenu)) - pas) / 2;
  if (pay) lv_obj_set_style_pad_hor(contenu, marge, 0);
  else     lv_obj_set_style_pad_ver(contenu, marge, 0);

  // Repère fixe face à la case du centre, comme le trait d'un cadran
  lv_obj_t *repere = lv_obj_create(ecran);
  lv_obj_remove_style_all(repere);
  lv_obj_add_flag(repere, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_style_bg_opa(repere, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(repere, lv_color_hex(COUL_ACCENT), 0);
  lv_obj_set_style_radius(repere, uiPx(2), 0);
  lv_obj_update_layout(ecran);
  lv_area_t z;
  lv_obj_get_coords(contenu, &z);
  int32_t longRepere = uiPx(28), epRepere = uiPx(4);
  if (pay) {
    // Bloc "pastille / nom / repère" centré dans la hauteur disponible
    const lv_font_t *police = uiGabarit().titre;
    int32_t pMax = uiPx(PASTILLE_MAX);
    int32_t hNom = lv_font_get_line_height(police);
    int32_t bloc = pMax + uiPx(ECART_NOM) + hNom + uiPx(ECART_REPERE) + epRepere;
    int32_t haut = (z.y2 - z.y1 + 1 - bloc) / 2;         // Depuis le haut de la roue
    if (haut < 0) haut = 0;

    // Chaque case est aussi haute que deux fois "haut de la roue → milieu de la pastille" :
    // la pastille, centrée dans sa case, reste sur cette ligne quelle que soit sa taille
    uint32_t n = lv_obj_get_child_count(contenu);
    for (uint32_t k = 0; k < n; k++) {
      lv_obj_set_height(lv_obj_get_child(contenu, k), 2 * haut + pMax);
    }

    int32_t yNom = z.y1 + haut + pMax + uiPx(ECART_NOM);
    nomCentre = lv_label_create(ecran);
    lv_obj_add_flag(nomCentre, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_width(nomCentre, lv_pct(100));
    lv_obj_set_style_text_align(nomCentre, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(nomCentre, police, 0);
    lv_obj_set_style_text_color(nomCentre, lv_color_hex(COUL_TEXTE), 0);
    lv_obj_set_pos(nomCentre, 0, yNom);
    lv_obj_set_size(repere, longRepere, epRepere);
    lv_obj_set_pos(repere, (z.x1 + z.x2) / 2 - longRepere / 2, yNom + hNom + uiPx(ECART_REPERE));
  } else {
    lv_obj_set_size(repere, epRepere, longRepere);
    lv_obj_set_pos(repere, 0, (z.y1 + z.y2) / 2 - longRepere / 2);
  }

  // Départ : l'app qu'on vient de quitter, immobile au centre
  if (timerRoue) lv_timer_delete(timerRoue);      // Ancien écran pas encore supprimé
  timerRoue = lv_timer_create(roueTick, 16, nullptr);
  lvglPopRoue();                                  // Crans d'avant : pas pour nous
  posRoue = cibleRoue = (float)(selection < 0 ? 0 : selection) * pasRoue();
  vitesseRoue = 0;
  aimantee = true;
  appFocus = -1;
  lv_obj_update_layout(ecran);
  if (pay) lv_obj_scroll_to_x(contenu, lroundf(posRoue), LV_ANIM_OFF);
  else     lv_obj_scroll_to_y(contenu, lroundf(posRoue), LV_ANIM_OFF);
  if (focus) lv_group_focus_obj(focus);
  majRoue();
}

// ---------- Style cartes : une grande carte par app, en boucle ----------
// La carte de l'app sélectionnée occupe le centre, ses voisines dépassent sur les côtés,
// assombries. La molette fait glisser les cartes ; après la dernière app revient la première.
// Cinq cartes seulement, recyclées : elles changent d'app en passant hors de l'écran.
static const int     NB_CARTES     = 5;       // Positions -2..+2 autour du centre
static const int32_t DEPASSE       = 14;      // Ce qui reste visible des voisines (portrait)
static const int32_t ECART_CARTES  = 8;
static const int32_t LARGEUR_MAX   = 156;     // Largeur d'une carte au plus (paysage)
static const float   GLISSE_CARTES = 0.4f;    // Part du chemin restant parcourue à chaque image

static lv_obj_t   *cartes[NB_CARTES];
static int16_t     appCarte[NB_CARTES];        // App affichée par chaque carte (-1 = aucune)
static lv_obj_t   *zoneCartes = nullptr;
static lv_timer_t *timerCartes = nullptr;
static float       posCartes = 0;             // En apps, sans borne : la boucle est un modulo
static int32_t     cibleCartes = 0;
static int32_t     largeurCarte, hauteurCarte;
static lv_obj_t   *carteFocus = nullptr;

static int modApp(int32_t i) { int32_t m = i % NB_APPS; return m < 0 ? m + NB_APPS : m; }

static void carteClicCb(lv_event_t *e) {
  lv_obj_t *c = (lv_obj_t *)lv_event_get_current_target(e);
  uiOuvrirApp((int8_t)(intptr_t)lv_obj_get_user_data(c), uiAnimEntree());
}

// Remplit une carte avec une app : pastille, nom, position dans la liste
static void remplirCarte(int k, int app) {
  if (appCarte[k] == app) return;
  appCarte[k] = app;
  lv_obj_t *c = cartes[k];
  lv_obj_set_user_data(c, (void *)(intptr_t)app);
  lv_obj_t *pastille = lv_obj_get_child(c, 0);
  lv_label_set_text_static(lv_obj_get_child(pastille, 0), apps[app].icone);
  lv_label_set_text_static(lv_obj_get_child(c, 1), appNom(app));
  lv_label_set_text_fmt(lv_obj_get_child(c, 2), "%d / %d", app + 1, (int)NB_APPS);
}

// Place les cartes selon posCartes, et les éclaire selon leur distance au centre
static void majCartes() {
  if (!zoneCartes) return;
  int32_t base = (int32_t)floorf(posCartes);
  float   frac = posCartes - base;
  int32_t pas  = largeurCarte + uiPx(ECART_CARTES);
  int32_t x0   = (lv_obj_get_content_width(zoneCartes) - largeurCarte) / 2;
  int32_t y0   = (lv_obj_get_content_height(zoneCartes) - hauteurCarte) / 2;

  lv_obj_t *auCentre = nullptr;
  float plusProche = 99;
  for (int k = 0; k < NB_CARTES; k++) {
    int rang = k - NB_CARTES / 2;              // -2..+2
    int app  = modApp(base + rang);
    remplirCarte(k, app);
    float d = rang - frac;                     // En cartes, signé
    lv_obj_set_pos(cartes[k], x0 + lroundf(d * pas), y0);

    float ad = fabsf(d);
    if (ad < plusProche) { plusProche = ad; auCentre = cartes[k]; }
    int32_t eclat = 255 - (int32_t)((ad > 1 ? 1 : ad) * 150);    // 255 au centre, 105 à côté
    lv_color_t fond = lv_color_hex(COUL_FOND);
    lv_color_t teinte = lv_color_mix(lv_color_hex(apps[app].couleur), lv_color_hex(COUL_CARTE), 60);
    lv_obj_set_style_bg_color(cartes[k], lv_color_mix(teinte, fond, eclat), 0);
    lv_obj_t *pastille = lv_obj_get_child(cartes[k], 0);
    lv_obj_set_style_bg_color(pastille, lv_color_mix(lv_color_hex(apps[app].couleur), fond, eclat), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(pastille, 0), lv_color_mix(lv_color_white(), fond, eclat), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(cartes[k], 1),
                                lv_color_mix(lv_color_hex(COUL_TEXTE), fond, eclat), 0);
  }

  // Le clic ouvre l'app de la carte du centre
  if (auCentre && auCentre != carteFocus) {
    carteFocus = auCentre;
    lv_group_focus_obj(auCentre);
  }
}

static void cartesTick(lv_timer_t *) {
  if (!zoneCartes) return;
  uint32_t maintenant = millis();
  int32_t crans = lvglPopRoue();
  if (crans != 0) {
    cibleCartes += crans;                      // Un cran = une carte, jamais de saut
  }

  float reste = cibleCartes - posCartes;
  if (fabsf(reste) < 0.004f) {
    if (posCartes == (float)cibleCartes) return;   // Immobile : rien à redessiner
    posCartes = (float)cibleCartes;
  } else {
    posCartes += reste * GLISSE_CARTES;
  }
  // La boucle : on reste près de zéro sans que rien ne bouge à l'écran
  if (cibleCartes >= NB_APPS && posCartes >= NB_APPS) { cibleCartes -= NB_APPS; posCartes -= NB_APPS; }
  if (cibleCartes < 0 && posCartes < 0)               { cibleCartes += NB_APPS; posCartes += NB_APPS; }
  majCartes();
}

static void cartesSupprCb(lv_event_t *e) {
  if (lv_event_get_target(e) != zoneCartes) return;    // Voir roueSupprCb
  zoneCartes = carteFocus = nullptr;
  if (timerCartes) { lv_timer_delete(timerCartes); timerCartes = nullptr; }
}

static lv_obj_t *creerCarte(lv_obj_t *parent) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);                  // Ni contour ni surbrillance : le centre suffit
  lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(c, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_set_size(c, largeurCarte, hauteurCarte);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(c, uiPx(22), 0);
  lv_obj_set_style_pad_all(c, uiPx(10), 0);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_event_cb(c, carteClicCb, LV_EVENT_CLICKED, nullptr);
  lv_group_add_obj(lv_group_get_default(), c);

  int32_t diametre = uiPx(uiPaysage() ? 64 : 76);
  lv_obj_t *pastille = lv_obj_create(c);
  lv_obj_remove_style_all(pastille);
  lv_obj_set_size(pastille, diametre, diametre);
  lv_obj_set_style_bg_opa(pastille, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(pastille, LV_RADIUS_CIRCLE, 0);
  lv_obj_remove_flag(pastille, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *icone = lv_label_create(pastille);
  lv_obj_set_style_text_font(icone, uiGabarit().iconeGrande, 0);
  lv_obj_center(icone);

  lv_obj_t *nom = lv_label_create(c);
  lv_obj_set_style_text_font(nom, uiGabarit().titre, 0);
  lv_obj_set_style_pad_top(nom, uiPx(12), 0);
  lv_obj_set_width(nom, lv_pct(100));
  lv_obj_set_style_text_align(nom, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(nom, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t *rang = lv_label_create(c);
  lv_obj_set_style_text_font(rang, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(rang, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_pad_top(rang, uiPx(4), 0);
  return c;
}

static void creerCartes(lv_obj_t *ecran, lv_obj_t *contenu, int8_t selection) {
  zoneCartes = contenu;
  lv_obj_set_layout(contenu, LV_LAYOUT_NONE);
  lv_obj_set_style_pad_all(contenu, 0, 0);
  lv_obj_remove_flag(contenu, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);
  // Marque lue par Lvgl.cpp (dansRoue) : les crans arrivent bruts, via lvglPopRoue()
  lv_obj_set_scroll_snap_x(contenu, LV_SCROLL_SNAP_CENTER);
  lv_obj_add_event_cb(contenu, cartesSupprCb, LV_EVENT_DELETE, nullptr);

  lv_obj_update_layout(ecran);
  int32_t l = lv_obj_get_content_width(contenu), h = lv_obj_get_content_height(contenu);
  largeurCarte = l - 2 * (uiPx(DEPASSE) + uiPx(ECART_CARTES));
  if (largeurCarte > uiPx(LARGEUR_MAX)) largeurCarte = uiPx(LARGEUR_MAX);
  hauteurCarte = h - 2 * uiPx(uiPaysage() ? 6 : 12);

  for (int k = 0; k < NB_CARTES; k++) {
    cartes[k] = creerCarte(contenu);
    appCarte[k] = -1;
  }

  if (timerCartes) lv_timer_delete(timerCartes);   // Ancien écran pas encore supprimé
  timerCartes = lv_timer_create(cartesTick, 16, nullptr);
  lvglPopRoue();                                   // Crans d'avant : pas pour nous
  cibleCartes = selection < 0 ? 0 : selection;
  posCartes = (float)cibleCartes;
  carteFocus = nullptr;
  majCartes();
}

// ---------- Affichage ----------
void launcherAfficher(int8_t selection, lv_screen_load_anim_t anim) {
  // La description de transition doit exister tant que les tuiles vivent : static, créée une fois
  if (!transPrete) {
    lv_style_transition_dsc_init(&transRebond, PROPS_REBOND, lv_anim_path_overshoot, 250, 0, nullptr);
    transPrete = true;
  }

  lv_obj_t *ecran;
  lv_obj_t *contenu = uiCreerEcran(nullptr, &ecran);     // nullptr = logo SilkyOS en titre

  if (reglages.launcher == 3) {               // Cartes
    creerCartes(ecran, contenu, selection);
    uiChargerEcran(ecran, contenu, anim);
    return;
  }

  if (reglages.launcher == 2) {               // Molette
    creerRoue(ecran, contenu, selection);
    uiChargerEcran(ecran, contenu, anim);
    return;
  }

  bool grille = (reglages.launcher == 1);
  // Autant de colonnes que de tuiles d'environ 80 px (de référence) tiennent en largeur
  uint8_t nbCols = uiGabarit().largeur / uiPx(80);
  if (nbCols < 2) nbCols = 2;
  if (nbCols > 6) nbCols = 6;

  if (grille) {
    uint8_t nbRangees = (NB_APPS + nbCols - 1) / nbCols;       // Division arrondie au-dessus
    if (nbRangees > MAX_RANGEES) nbRangees = MAX_RANGEES;
    for (uint8_t r = 0; r < nbRangees; r++) rangees[r] = LV_GRID_CONTENT;
    rangees[nbRangees] = LV_GRID_TEMPLATE_LAST;

    for (uint8_t c = 0; c < nbCols; c++) colonnes[c] = LV_GRID_FR(1);
    colonnes[nbCols] = LV_GRID_TEMPLATE_LAST;
    lv_obj_set_grid_dsc_array(contenu, colonnes, rangees);
    lv_obj_set_style_pad_column(contenu, uiPx(6), 0);
    lv_obj_set_style_pad_row(contenu, uiPx(8), 0);
  }

  if (!grille) lv_obj_set_style_pad_row(contenu, uiPx(2), 0);   // Lignes sans carte : resserrées

  for (uint8_t i = 0; i < NB_APPS; i++) {
    lv_obj_t *btn = grille ? creerTuileApp(contenu, i) : creerLigneApp(contenu, i);
    lv_obj_add_event_cb(btn, clicCb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

    // Chaque tuile dans sa case : les rangées incomplètes restent alignées à gauche
    if (grille) {
      lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, i % nbCols, 1,
                                LV_GRID_ALIGN_START,   i / nbCols, 1);
    }
    if (i == selection) lv_group_focus_obj(btn);   // Retour sur l'app qu'on vient de quitter
  }

  uiChargerEcran(ecran, contenu, anim);
}
#include <Arduino.h>
#include <lvgl.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "../Ui.h"
#include "../Theme.h"
#include "../Langue.h"
#include "../Bluetooth.h"

// =====================================================================================
//  Notifs : les 12 dernières notifications reçues du téléphone (en mémoire, perdues au
//  redémarrage), regroupées par app : une page par app, ses messages du plus récent au plus ancien. Mises à jour en direct si l'app est ouverte ; sinon, un point dans la
//  barre d'état signale qu'il y en a de nouvelles.
// =====================================================================================

static const uint8_t NB_MAX = 12;

struct Notif {
  char     app[24];
  char     titre[48];
  char     texte[160];
  uint32_t quand;                       // millis() à la réception
};

static Notif   notifs[NB_MAX];
static uint8_t nb      = 0;
static bool    ouverte = false;
static bool    nonLues = false;

bool notifsNonLues() { return nonLues; }

// Appelée par la tâche de l'UI quand le bandeau s'affiche
void notifsMemoriser(const char *app, const char *titre, const char *texte) {
  memmove(&notifs[1], &notifs[0], sizeof(Notif) * (NB_MAX - 1));
  strlcpy(notifs[0].app, app, sizeof(notifs[0].app));
  strlcpy(notifs[0].titre, titre, sizeof(notifs[0].titre));
  strlcpy(notifs[0].texte, texte, sizeof(notifs[0].texte));
  notifs[0].quand = millis();
  if (nb < NB_MAX) nb++;
  if (ouverte) uiRecharger();
  else         nonLues = true;
}

static void age(char *dest, size_t taille, uint32_t quand) {
  uint32_t s = (millis() - quand) / 1000;
  if (s < 60)         strlcpy(dest, T("À l'instant", "Just now"), taille);
  else if (s < 3600)  snprintf(dest, taille, T("il y a %lu min", "%lu min ago"), (unsigned long)(s / 60));
  else if (s < 86400) snprintf(dest, taille, T("il y a %lu h", "%lu h ago"), (unsigned long)(s / 3600));
  else                snprintf(dest, taille, T("il y a %lu j", "%lu d ago"), (unsigned long)(s / 86400));
}

static lv_obj_t *creerTexte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

static void effacerCb(lv_event_t *) {
  nb = 0;
  uiRecharger();
}

// Chaque app sa couleur, toujours la même (d'après son nom)
static uint32_t couleurApp(const char *app) {
  static const uint32_t couleurs[] = { 0x0A84FF, 0x30D158, 0xFF9F0A, 0xFF375F, 0xBF5AF2,
                                       0x64D2FF, 0xFFD60A, 0x5E5CE6, 0xFF6482, 0x66D4CF };
  uint32_t h = 5381;
  for (const char *c = app; *c; c++) h = h * 33 + (uint8_t)*c;
  return couleurs[h % (sizeof(couleurs) / sizeof(couleurs[0]))];
}

// Première lettre (UTF-8 entière : "É" fait deux octets)
static void initiale(char *dest, const char *app) {
  size_t n = 1;
  uint8_t c = (uint8_t)app[0];
  if (c >= 0xF0) n = 4; else if (c >= 0xE0) n = 3; else if (c >= 0xC0) n = 2;
  if (!c) { strcpy(dest, "?"); return; }
  memcpy(dest, app, n);
  dest[n] = 0;
  if (n == 1 && dest[0] >= 'a' && dest[0] <= 'z') dest[0] -= 32;
}

// ---------- Une ligne par app, qui se déplie sur ses messages ----------
static lv_obj_t *lignes[NB_MAX], *listes[NB_MAX];
static uint8_t       *iconesUi = nullptr;    // Copies des icônes affichées (PSRAM)
static lv_image_dsc_t dscIcones[NB_MAX];
static uint8_t   nbApps = 0;
static int8_t    deplie = -1;               // App dépliée (-1 : aucune)

static void replier(int8_t i) {
  if (i < 0) return;
  lv_obj_set_hidden(listes[i], true);
  lv_obj_remove_state(lignes[i], LV_STATE_CHECKED);
}

static void ligneCb(lv_event_t *e) {
  int8_t i = (int8_t)(uintptr_t)lv_event_get_user_data(e);
  int8_t avant = deplie;
  replier(deplie);
  deplie = -1;
  if (avant == i) return;                   // Deuxième clic : on replie
  deplie = i;
  lv_obj_set_hidden(listes[i], false);
  lv_obj_add_state(lignes[i], LV_STATE_CHECKED);
  lv_obj_update_layout(listes[i]);
  lv_obj_scroll_to_view(listes[i], LV_ANIM_ON);
  lv_obj_scroll_to_view(lignes[i], LV_ANIM_ON);   // La ligne de l'app reste en vue
}

static void messageCb(lv_event_t *e) {      // Clic sur un message : on replie, retour à l'app
  int8_t i = (int8_t)(uintptr_t)lv_event_get_user_data(e);
  replier(i);
  deplie = -1;
  lv_group_focus_obj(lignes[i]);
}

static lv_obj_t *boite(lv_obj_t *parent, lv_flex_flow_t sens) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, sens);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

// Ligne d'app : pastille à l'initiale, nom et dernier message, badge du nombre de notifs
static lv_obj_t *creerLigne(lv_obj_t *parent, uint8_t idx, const Notif &der, uint8_t combien) {
  const Gabarit &g = uiGabarit();
  uint32_t coul = couleurApp(der.app);
  lv_color_t teinte = lv_color_mix(lv_color_hex(coul), lv_color_hex(COUL_FOND), 64);

  lv_obj_t *l = lv_button_create(parent);
  lv_obj_remove_style_all(l);
  lv_obj_set_size(l, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(l, uiPx(5), 0);
  lv_obj_set_style_pad_column(l, uiPx(8), 0);
  lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(l, teinte, 0);
  lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(l, LV_OPA_40, LV_STATE_CHECKED);              // Dépliée
  for (lv_state_t st : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) lv_obj_set_style_bg_opa(l, LV_OPA_COVER, st);
  lv_obj_add_flag(l, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(l, ligneCb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);

  int32_t d = uiPx(32);
  lv_obj_t *rond = boite(l, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(rond, d, d);
  lv_obj_set_layout(rond, LV_LAYOUT_NONE);      // Pas de flex : l'initiale est centrée
  lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rond, lv_color_hex(coul), 0);
  if (!iconesUi) iconesUi = (uint8_t *)heap_caps_malloc(NB_MAX * ICONE_OCTETS, MALLOC_CAP_SPIRAM);
  uint8_t *px = iconesUi ? iconesUi + idx * ICONE_OCTETS : nullptr;
  if (px && btIconeApp(der.app, px)) {
    // L'icône de l'app, découpée en rond
    lv_image_dsc_t &dsc = dscIcones[idx];
    memset(&dsc, 0, sizeof(dsc));
    dsc.header.magic  = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf     = LV_COLOR_FORMAT_RGB565;
    dsc.header.w      = ICONE_COTE;
    dsc.header.h      = ICONE_COTE;
    dsc.header.stride = ICONE_COTE * 2;
    dsc.data          = px;
    dsc.data_size     = ICONE_OCTETS;
    lv_image_cache_drop(&dsc);
    lv_obj_set_style_clip_corner(rond, true, 0);       // Découpée en rond plein
    lv_obj_t *img = lv_image_create(rond);
    lv_image_set_src(img, &dsc);
    lv_obj_set_size(img, d, d);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_center(img);
  } else {
    char ini[5];                               // Pas d'icône reçue : l'initiale
    initiale(ini, der.app);
    lv_obj_t *t = creerTexte(rond, g.texte, 0x000000);
    lv_label_set_text(t, ini);
    lv_obj_center(t);
  }

  lv_obj_t *col = boite(l, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_width(col, 1);
  lv_obj_t *nom = creerTexte(col, g.texte, COUL_TEXTE);
  lv_obj_t *apercu = creerTexte(col, g.mini, COUL_TEXTE_2);
  lv_obj_t *ls[] = { nom, apercu };
  for (lv_obj_t *x : ls) {
    lv_obj_set_width(x, lv_pct(100));
    lv_label_set_long_mode(x, LV_LABEL_LONG_MODE_DOTS);
  }
  lv_obj_set_height(nom, lv_font_get_line_height(g.texte));
  lv_obj_set_height(apercu, lv_font_get_line_height(g.mini));
  lv_label_set_text(nom, der.app);
  lv_label_set_text(apercu, der.titre[0] ? der.titre : der.texte);

  // Badge : le nombre de notifs de l'app
  lv_obj_t *badge = boite(l, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_min_width(badge, uiPx(20), 0);
  lv_obj_set_height(badge, uiPx(20));
  lv_obj_set_style_pad_hor(badge, uiPx(5), 0);
  lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(badge, lv_color_hex(coul), 0);
  lv_obj_set_flex_align(badge, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *n = creerTexte(badge, g.mini, 0x000000);
  lv_label_set_text_fmt(n, "%u", combien);
  return l;
}

// Un message déplié : petite carte, titre, texte entier, âge
static void creerMessage(lv_obj_t *liste, uint8_t idx, const Notif &n) {
  const Gabarit &g = uiGabarit();
  uint32_t coul = couleurApp(n.app);
  lv_obj_t *m = lv_button_create(liste);
  lv_obj_remove_style_all(m);
  lv_obj_set_size(m, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(m, LV_FLEX_FLOW_COLUMN);
  // Posé sur le fond, en retrait sous la ligne de l'app, un trait à sa couleur à gauche ;
  // sélectionné : pilule tonale, comme les autres listes
  lv_obj_set_style_pad_ver(m, uiPx(6), 0);
  lv_obj_set_style_pad_left(m, uiPx(14), 0);
  lv_obj_set_style_pad_right(m, uiPx(8), 0);
  lv_obj_set_style_margin_left(m, uiPx(18), 0);
  lv_obj_set_style_pad_row(m, uiPx(1), 0);
  lv_obj_set_style_radius(m, uiPx(14), 0);
  lv_obj_set_style_border_side(m, LV_BORDER_SIDE_LEFT, 0);
  lv_obj_set_style_border_width(m, uiPx(2), 0);
  lv_obj_set_style_border_color(m, lv_color_hex(coul), 0);
  lv_obj_set_style_bg_color(m, lv_color_hex(COUL_CONTENEUR), 0);
  for (lv_state_t st : { LV_STATE_FOCUSED, LV_STATE_FOCUS_KEY }) {
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, st);
    lv_obj_set_style_border_width(m, 0, st);
  }
  lv_obj_add_flag(m, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(m, messageCb, LV_EVENT_CLICKED, (void *)(uintptr_t)idx);

  if (n.titre[0]) {
    lv_obj_t *t = creerTexte(m, g.texte, COUL_TEXTE);
    lv_obj_set_width(t, lv_pct(100));
    lv_label_set_text(t, n.titre);
  }
  if (n.texte[0]) {
    lv_obj_t *t = creerTexte(m, g.mini, COUL_TEXTE_2);
    lv_obj_set_width(t, lv_pct(100));
    lv_label_set_text(t, n.texte);
  }
  char quand[24];
  age(quand, sizeof(quand), n.quand);
  lv_label_set_text(creerTexte(m, g.mini, coul), quand);
}

void notifsCreate(lv_obj_t *contenu) {
  ouverte = true;
  nonLues = false;
  deplie  = -1;
  const Gabarit &g = uiGabarit();

  if (nb == 0) {
    lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *cloche = creerTexte(contenu, g.grande, COUL_TEXTE_2);
    lv_label_set_text(cloche, LV_SYMBOL_BELL);
    lv_obj_t *t = creerTexte(contenu, g.titre, COUL_TEXTE);
    lv_obj_set_width(t, lv_pct(90));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(t, T("Aucune notification", "No notifications"));
    lv_obj_t *s = creerTexte(contenu, g.mini, COUL_TEXTE_2);
    lv_obj_set_width(s, lv_pct(90));
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s, T("Celles du téléphone s'affichent ici",
                           "Your phone's notifications show up here"));
    return;
  }

  lv_obj_set_style_pad_row(contenu, uiPx(3), 0);

  // Les apps, dans l'ordre de leur notification la plus récente
  bool fait[NB_MAX] = {};
  nbApps = 0;
  for (uint8_t i = 0; i < nb; i++) {
    if (fait[i]) continue;
    uint8_t combien = 0;
    for (uint8_t k = i; k < nb; k++) if (strcmp(notifs[k].app, notifs[i].app) == 0) combien++;

    uint8_t idx = nbApps++;
    lignes[idx] = creerLigne(contenu, idx, notifs[i], combien);

    listes[idx] = boite(contenu, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_width(listes[idx], lv_pct(100));
    lv_obj_set_style_pad_left(listes[idx], uiPx(10), 0);      // En retrait sous la ligne de l'app
    lv_obj_set_style_pad_ver(listes[idx], uiPx(2), 0);
    lv_obj_set_style_pad_row(listes[idx], uiPx(4), 0);
    for (uint8_t k = i; k < nb; k++) {
      if (strcmp(notifs[k].app, notifs[i].app) != 0) continue;
      fait[k] = true;
      creerMessage(listes[idx], idx, notifs[k]);
    }
    lv_obj_set_hidden(listes[idx], true);
  }

  // Tout effacer : à part, en rouge
  lv_obj_t *btn = lv_button_create(contenu);
  lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btn);
  lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_margin_top(btn, uiPx(8), 0);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_t *l = creerTexte(btn, g.texte, COUL_ROUGE);
  lv_label_set_text_fmt(l, LV_SYMBOL_TRASH "  %s", T("Tout effacer", "Clear all"));
  lv_obj_center(l);
  lv_obj_add_event_cb(btn, effacerCb, LV_EVENT_CLICKED, nullptr);
}

void notifsExit() {
  ouverte = false;
}

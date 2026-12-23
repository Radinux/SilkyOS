#include <Arduino.h>
#include <lvgl.h>
#include "../Ui.h"
#include "../Theme.h"
#include "../Langue.h"

// =====================================================================================
//  Notifs : les 6 dernières notifications reçues du téléphone (en mémoire, perdues au
//  redémarrage). Mises à jour en direct si l'app est ouverte ; sinon, un point dans la
//  barre d'état signale qu'il y en a de nouvelles.
// =====================================================================================

static const uint8_t NB_MAX = 6;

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

static lv_obj_t *points[NB_MAX + 1];
static uint8_t   nbPages = 0;

static void majPoints(uint8_t actif) {
  for (uint8_t i = 0; i < nbPages; i++) {
    bool a = i == actif;
    lv_obj_set_size(points[i], uiPx(4), uiPx(a ? 14 : 4));
    lv_obj_set_style_bg_color(points[i], lv_color_hex(a ? COUL_ACCENT : COUL_TEXTE_2), 0);
  }
}

static void pageFocusCb(lv_event_t *e) {
  majPoints((uint8_t)(uintptr_t)lv_event_get_user_data(e));
}

// Une page plein écran, focusable : la molette passe de l'une à l'autre
static lv_obj_t *creerPage(lv_obj_t *parent, uint8_t i, uint32_t teinte) {
  lv_obj_t *p = lv_button_create(parent);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_style_min_height(p, lv_pct(100), 0);
  lv_obj_set_style_radius(p, uiPx(18), 0);
  lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(p, lv_color_mix(lv_color_hex(teinte), lv_color_hex(COUL_FOND), 30), 0);
  lv_obj_set_style_pad_all(p, uiPx(10), 0);
  lv_obj_set_style_pad_row(p, uiPx(6), 0);
  lv_obj_set_style_pad_column(p, uiPx(10), 0);
  lv_obj_add_flag(p, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_add_event_cb(p, pageFocusCb, LV_EVENT_FOCUSED, (void *)(uintptr_t)i);
  return p;
}

static lv_obj_t *colonne(lv_obj_t *parent, lv_flex_align_t croix) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, croix, croix);
  lv_obj_set_style_pad_row(c, uiPx(4), 0);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  return c;
}

void notifsCreate(lv_obj_t *contenu) {
  ouverte = true;
  nonLues = false;
  const Gabarit &g = uiGabarit();
  bool pay = g.paysage;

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

  lv_obj_set_style_pad_all(contenu, uiPx(4), 0);
  lv_obj_set_style_pad_right(contenu, uiPx(14), 0);   // Place pour les repères de page
  lv_obj_set_style_pad_row(contenu, uiPx(8), 0);
  lv_obj_set_scrollbar_mode(contenu, LV_SCROLLBAR_MODE_OFF);

  for (uint8_t i = 0; i < nb; i++) {
    const Notif &n = notifs[i];
    uint32_t coul = couleurApp(n.app);
    lv_obj_t *page = creerPage(contenu, i, coul);
    lv_obj_set_flex_flow(page, pay ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, pay ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    // L'app : pastille ronde à son initiale, son nom, l'âge
    lv_obj_t *tete = colonne(page, LV_FLEX_ALIGN_CENTER);
    if (pay) lv_obj_set_width(tete, lv_pct(28));
    lv_obj_t *rond = lv_obj_create(tete);
    lv_obj_remove_style_all(rond);
    lv_obj_set_size(rond, uiPx(40), uiPx(40));
    lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(rond, lv_color_hex(coul), 0);
    lv_obj_remove_flag(rond, LV_OBJ_FLAG_CLICKABLE);
    char ini[5];
    initiale(ini, n.app);
    lv_obj_t *l = creerTexte(rond, g.titre, 0x000000);
    lv_label_set_text(l, ini);
    lv_obj_center(l);

    lv_obj_t *app = creerTexte(tete, g.mini, coul);
    lv_obj_set_width(app, lv_pct(100));
    lv_obj_set_style_text_align(app, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(app, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(app, n.app);
    char quand[24];
    age(quand, sizeof(quand), n.quand);
    lv_obj_t *q = creerTexte(tete, g.mini, COUL_TEXTE_2);
    lv_label_set_text(q, quand);
    if (!pay) lv_obj_set_width(tete, lv_pct(100));

    // Le message : titre en grand, texte entier dessous
    lv_obj_t *corps = colonne(page, LV_FLEX_ALIGN_START);
    lv_obj_set_width(corps, pay ? lv_pct(68) : lv_pct(100));
    lv_obj_set_style_pad_top(corps, uiPx(pay ? 0 : 6), 0);
    if (n.titre[0]) {
      lv_obj_t *titre = creerTexte(corps, pay ? g.texte : g.titre, COUL_TEXTE);
      lv_obj_set_width(titre, lv_pct(100));
      lv_label_set_text(titre, n.titre);
    }
    if (n.texte[0]) {
      lv_obj_t *texte = creerTexte(corps, pay ? g.mini : g.texte, COUL_TEXTE_2);
      lv_obj_set_width(texte, lv_pct(100));
      lv_label_set_text(texte, n.texte);
    }
  }

  // Dernière page : tout effacer
  lv_obj_t *fin = creerPage(contenu, nb, COUL_FOND);
  lv_obj_set_flex_flow(fin, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(fin, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(fin, uiPx(10), 0);
  lv_obj_add_event_cb(fin, effacerCb, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *rond = lv_obj_create(fin);
  lv_obj_remove_style_all(rond);
  lv_obj_set_size(rond, uiPx(64), uiPx(64));
  lv_obj_set_style_radius(rond, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(rond, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(rond, lv_color_mix(lv_color_hex(COUL_ROUGE), lv_color_hex(COUL_FOND), 60), 0);
  lv_obj_remove_flag(rond, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *ico = creerTexte(rond, g.titre, COUL_ROUGE);
  lv_label_set_text(ico, LV_SYMBOL_TRASH);
  lv_obj_center(ico);
  lv_obj_t *eff = creerTexte(fin, g.texte, COUL_TEXTE);
  lv_label_set_text(eff, T("Tout effacer", "Clear all"));

  // Repères de page, fixes sur le bord droit
  nbPages = nb + 1;
  lv_obj_t *ecran = lv_obj_get_parent(contenu);
  lv_obj_t *col = colonne(ecran, LV_FLEX_ALIGN_CENTER);
  lv_obj_add_flag(col, LV_OBJ_FLAG_IGNORE_LAYOUT);
  for (uint8_t i = 0; i < nbPages; i++) {
    points[i] = lv_obj_create(col);
    lv_obj_remove_style_all(points[i]);
    lv_obj_set_style_radius(points[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(points[i], LV_OPA_COVER, 0);
  }
  lv_obj_align(col, LV_ALIGN_RIGHT_MID, -uiPx(4), uiPx(10));
  majPoints(0);
}

void notifsExit() {
  ouverte = false;
}

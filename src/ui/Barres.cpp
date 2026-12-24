#include <Arduino.h>
#include <lvgl.h>
#include "../Battery.h"
#include "../Button.h"
#include "../Clock.h"
#include "../Lvgl.h"
#include "../Network.h"
#include "../Bluetooth.h"
#include "../Theme.h"
#include "../Ui.h"
#include "UiInterne.h"

static lv_obj_t *labelHeure, *labelBatterie, *barreAppui;
static lv_obj_t *pointNotif;                       // Notifications non lues, à droite de l'heure
static bool      pointAPlacer = true;
static lv_obj_t *zoneConnexion, *icoWifi, *icoBt;   // Au centre de la barre, dans les apps
static lv_obj_t *colonne;                          // Paysage : la barre verticale, éléments répartis
static bool      connexionVoulue = false;          // false sur le launcher : son logo est au centre

// ---------- Barre d'état (calque supérieur) ----------
static lv_obj_t *creerLabelEtat(lv_align_t align, int32_t x) {
  lv_obj_t *l = lv_label_create(lv_layer_top());
  lv_obj_set_style_text_color(l, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_align(l, align, x, 4);              // Police et position : barresMontrer(), selon l'écran
  lv_obj_set_hidden(l, true);                  // Visibles à partir du launcher
  return l;
}

static int derniereMinute = -2;                  // Remis à zéro par barresMontrer() (rotation)
static int dernierAffiche = -2;                  // Batterie ; -1 = USB

int32_t barresLargeur() { return uiPx(36); }

// Ne redessine que quand la minute change
static void majHeure() {
  struct tm t;
  int minute = clockGet(&t) ? t.tm_hour * 60 + t.tm_min : -1;
  if (minute == derniereMinute) return;
  derniereMinute = minute;

  const char *format = uiPaysage() ? "%02d\n%02d" : "%02d:%02d";   // Paysage : heures sur minutes
  if (minute < 0) lv_label_set_text(labelHeure, uiPaysage() ? "--\n--" : "--:--");
  else            lv_label_set_text_fmt(labelHeure, format, t.tm_hour, t.tm_min);
  pointAPlacer = true;                            // La largeur de l'heure a pu changer
}

// Ne redessine que quand l'affichage change
static void majBatterie() {
  int affiche = batteryOnUsb() ? -1 : batteryPercent();
  if (affiche == dernierAffiche) return;
  dernierAffiche = affiche;

  if (affiche < 0) {                              // Sur USB, le niveau n'est pas lisible
    lv_label_set_text(labelBatterie, LV_SYMBOL_CHARGE);
    lv_obj_set_style_text_color(labelBatterie, lv_color_hex(COUL_VERT), 0);
    return;
  }

  static const char *symboles[] = {
    LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2,
    LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL,
  };
  int niveau = affiche >= 90 ? 4 : affiche >= 65 ? 3 : affiche >= 40 ? 2 : affiche >= 15 ? 1 : 0;

  if (uiPaysage()) lv_label_set_text_fmt(labelBatterie, "%s\n%d", symboles[niveau], affiche);
  else             lv_label_set_text_fmt(labelBatterie, "%d%% %s", affiche, symboles[niveau]);
  lv_obj_set_style_text_color(labelBatterie,
      lv_color_hex(niveau == 0 ? COUL_ROUGE : COUL_TEXTE_2), 0);
}

// Connexions au centre de la barre (à la place du titre de l'app) : WiFi, Bluetooth
static void majConnexion() {
  static int8_t dernier = -1;
  bool wifi = netIsConnected();
  bool bt   = btConnecte();
  int8_t etat = connexionVoulue ? (wifi ? 1 : 0) | (bt ? 2 : 0) : 4;
  if (etat == dernier) return;
  dernier = etat;

  lv_obj_set_hidden(zoneConnexion, !connexionVoulue || (!wifi && !bt));
  lv_obj_set_hidden(icoWifi, !wifi);
  lv_obj_set_hidden(icoBt,   !bt);
}

static void majPoint() {
  static int8_t dernier = -1;
  bool visible = notifsNonLues() && !lv_obj_has_flag(labelHeure, LV_OBJ_FLAG_HIDDEN);
  if (visible != dernier) {
    dernier = visible;
    lv_obj_set_hidden(pointNotif, !visible);
    pointAPlacer = true;
  }
  if (visible && pointAPlacer) {
    pointAPlacer = false;
    lv_obj_update_layout(labelHeure);
    if (!uiPaysage()) lv_obj_align_to(pointNotif, labelHeure, LV_ALIGN_OUT_RIGHT_MID, uiPx(5), 0);
  }
}

// ---------- Barre d'appui (bas de l'écran) ----------
static void creerBarreAppui() {
  barreAppui = lv_bar_create(lv_layer_top());
  lv_obj_set_size(barreAppui, lv_pct(100), uiPx(6));
  lv_obj_align(barreAppui, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_radius(barreAppui, 0, 0);
  lv_obj_set_style_radius(barreAppui, 0, LV_PART_INDICATOR);
  lv_bar_set_range(barreAppui, 0, LONG_PRESS_INTERVAL);
  lv_group_remove_obj(barreAppui);

  // Repère blanc au seuil "moyen"
  lv_obj_t *repere = lv_obj_create(barreAppui);
  lv_obj_set_size(repere, 2, lv_pct(100));
  lv_obj_set_x(repere, lv_pct(SHORT_PRESS_INTERVAL * 100 / LONG_PRESS_INTERVAL));
  lv_obj_set_style_bg_color(repere, lv_color_white(), 0);
  lv_obj_set_style_border_width(repere, 0, 0);
  lv_obj_set_style_radius(repere, 0, 0);
  lv_obj_set_style_pad_all(repere, 0, 0);
  lv_obj_set_scrollable(repere, false);

  lv_obj_set_hidden(barreAppui, true);
}

static void majAppui() {
  static bool visible = false;

  if (!lvglBoutonPresse()) {
    if (visible) { lv_obj_set_hidden(barreAppui, true); visible = false; }
    return;
  }

  uint32_t duree = millis() - lvglDebutAppui();

  lv_color_t c = duree < SHORT_PRESS_INTERVAL ? lv_palette_main(LV_PALETTE_GREEN)
               : duree < LONG_PRESS_INTERVAL  ? lv_palette_main(LV_PALETTE_ORANGE)
               :                                lv_palette_main(LV_PALETTE_RED);
  lv_obj_set_style_bg_color(barreAppui, c, LV_PART_INDICATOR);

  if (duree > LONG_PRESS_INTERVAL) duree = LONG_PRESS_INTERVAL;
  lv_bar_set_value(barreAppui, duree, LV_ANIM_OFF);

  if (!visible) { lv_obj_set_hidden(barreAppui, false); visible = true; }
}

// ---------- API interne ----------
void barresCreer() {
  labelHeure    = creerLabelEtat(LV_ALIGN_TOP_LEFT,   8);
  labelBatterie = creerLabelEtat(LV_ALIGN_TOP_RIGHT, -8);

  zoneConnexion = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(zoneConnexion);
  lv_obj_set_size(zoneConnexion, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(zoneConnexion, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(zoneConnexion, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(zoneConnexion, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_hidden(zoneConnexion, true);
  icoWifi = lv_label_create(zoneConnexion);
  lv_label_set_text(icoWifi, LV_SYMBOL_WIFI);
  icoBt = lv_label_create(zoneConnexion);
  lv_label_set_text(icoBt, LV_SYMBOL_BLUETOOTH);
  lv_obj_set_style_text_color(icoBt, lv_color_hex(0x0A84FF), 0);   // Bleu Bluetooth

  colonne = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(colonne);
  lv_obj_set_flex_flow(colonne, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(colonne, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(colonne, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(colonne, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_hidden(colonne, true);

  pointNotif = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(pointNotif);
  lv_obj_set_style_radius(pointNotif, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(pointNotif, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(pointNotif, lv_color_hex(0xFF453A), 0);   // Rouge de l'app Notifs
  lv_obj_remove_flag(pointNotif, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_hidden(pointNotif, true);

  creerBarreAppui();
}

void barresMontrer() {
  // L'écran a pu tourner depuis la dernière fois : police et marges à sa taille
  bool pay = uiPaysage();
  const Gabarit &g = uiGabarit();
  // Paysage : une colonne à gauche, heure / point / connexions / batterie répartis sur la hauteur
  lv_obj_t *dans = pay ? colonne : lv_layer_top();
  lv_obj_t *elements[] = { labelHeure, pointNotif, zoneConnexion, labelBatterie };
  for (lv_obj_t *o : elements) lv_obj_set_parent(o, dans);
  lv_obj_set_size(colonne, barresLargeur(), lv_pct(100));
  lv_obj_set_style_pad_ver(colonne, uiPx(6), 0);
  lv_obj_set_hidden(colonne, !pay);
  lv_obj_set_style_text_font(labelHeure,    pay ? g.titre : g.mini, 0);
  lv_obj_set_style_text_font(labelBatterie, pay ? g.texte : g.mini, 0);
  lv_obj_t *etiquettes[] = { labelHeure, labelBatterie };
  for (lv_obj_t *l : etiquettes) {             // Paysage : centrées dans la colonne de gauche
    lv_obj_set_width(l, pay ? barresLargeur() : LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(l, pay ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_line_space(l, pay ? -uiPx(2) : 0, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(pay && l == labelHeure ? COUL_TEXTE : COUL_TEXTE_2), 0);
  }
  if (!pay) {
    lv_obj_align(labelHeure,    LV_ALIGN_TOP_LEFT,   uiPx(8),  uiPx(4));
    lv_obj_align(labelBatterie, LV_ALIGN_TOP_RIGHT, -uiPx(8), uiPx(4));
  }
  derniereMinute = -2;                         // Textes refaits au format de l'écran
  dernierAffiche = -2;
  lv_obj_set_height(barreAppui, uiPx(6));
  lv_obj_set_size(pointNotif, uiPx(pay ? 8 : 7), uiPx(pay ? 8 : 7));
  pointAPlacer = true;

  lv_obj_set_style_text_font(icoWifi, pay ? g.texte : g.mini, 0);
  lv_obj_set_style_text_font(icoBt,   pay ? g.texte : g.mini, 0);
  lv_obj_set_style_text_color(icoWifi, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_style_pad_column(zoneConnexion, uiPx(6), 0);
  lv_obj_set_style_pad_row(zoneConnexion, uiPx(10), 0);
  lv_obj_set_flex_flow(zoneConnexion, pay ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
  lv_obj_set_width(zoneConnexion, pay ? barresLargeur() : LV_SIZE_CONTENT);
  if (!pay) lv_obj_align(zoneConnexion, LV_ALIGN_TOP_MID, 0, uiPx(4));

  lv_obj_set_hidden(labelHeure,    false);
  lv_obj_set_hidden(labelBatterie, false);
}

void barresMaj() {
  majHeure();
  majBatterie();
  majConnexion();
  majPoint();
  majAppui();
}

void barresConnexion(bool visible) {
  connexionVoulue = visible;
  majConnexion();
}

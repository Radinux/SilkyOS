#include <Arduino.h>
#include "../Langue.h"
#include "../App.h"
#include "../Ui.h"
#include "../Clock.h"
#include "../Storage.h"
#include "../Theme.h"
#include "../Widgets.h"

static lv_obj_t   *labelHeure, *labelMin, *labelSec, *barreSec, *labelDate, *labelSync, *ddFuseau, *swEte;
static lv_timer_t *timerHorloge = nullptr;
static int         derniereSec  = -1;

static const char *joursEn[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *moisEn[]  = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static const char *jours[] = { "Dimanche", "Lundi", "Mardi", "Mercredi",
                               "Jeudi", "Vendredi", "Samedi" };
static const char *mois[]  = { "janv.", "févr.", "mars", "avril", "mai", "juin",
                               "juil.", "aout", "sept.", "oct.", "nov.", "déc." };

static void majHorloge(lv_timer_t *) {
  struct tm t;

  if (!clockGet(&t)) {
    lv_label_set_text(labelHeure, labelMin ? "--" : "--:--");
    if (labelMin) lv_label_set_text(labelMin, "--");
    lv_label_set_text(labelSec, "");
    lv_bar_set_value(barreSec, 0, LV_ANIM_OFF);
    lv_label_set_text(labelDate, "");
    lv_label_set_text(labelSync, T("En attente du WiFi", "Waiting for WiFi"));
    derniereSec = -1;
    return;
  }

  if (t.tm_sec == derniereSec) return;      // Rien de neuf depuis la dernière fois
  derniereSec = t.tm_sec;

  if (labelMin) {                           // Portrait : les heures au-dessus des minutes
    lv_label_set_text_fmt(labelHeure, "%02d", t.tm_hour);
    lv_label_set_text_fmt(labelMin, "%02d", t.tm_min);
  } else {
    lv_label_set_text_fmt(labelHeure, "%02d:%02d", t.tm_hour, t.tm_min);
  }
  lv_label_set_text_fmt(labelSec, "%02d", t.tm_sec);
  lv_bar_set_value(barreSec, t.tm_sec * 1000 / 59, LV_ANIM_OFF);   // La minute qui se remplit
  if (langueAnglais()) lv_label_set_text_fmt(labelDate, "%s, %s %d", joursEn[t.tm_wday], moisEn[t.tm_mon], t.tm_mday);
  else                 lv_label_set_text_fmt(labelDate, "%s %d %s", jours[t.tm_wday], t.tm_mday, mois[t.tm_mon]);
  lv_label_set_text(labelSync, clockHeureEte() ? T("NTP - heure d'été", "NTP - summer time") : "NTP sync");
}

static void fuseauCb(lv_event_t *e) {
  reglages.fuseau = lv_dropdown_get_selected(ddFuseau);
  storageSave();
  derniereSec = -1;                         // Force le redessin immédiat
  majHorloge(nullptr);
}

static void eteCb(lv_event_t *e) {
  reglages.heureEte = lv_obj_has_state(swEte, LV_STATE_CHECKED);
  storageSave();
  derniereSec = -1;
  majHorloge(nullptr);
}

void horlogeCreate(lv_obj_t *contenu) {
  // Le cadran prend tout l'écran ; les réglages sont dessous, en faisant défiler
  lv_obj_t *droite = contenu;
  const Gabarit &g = uiGabarit();
  lv_obj_t *cadran = creerCadran(contenu);
  lv_obj_set_style_pad_row(cadran, 0, 0);
  rendreConsultable(cadran);                // L'encodeur peut remonter jusqu'à lui

  // Grands chiffres fins (la police ne garde que la hauteur des chiffres : lignes serrées)
  labelHeure = lv_label_create(cadran);
  lv_obj_set_style_text_font(labelHeure, g.chiffres, 0);
  lv_obj_set_style_text_color(labelHeure, lv_color_hex(COUL_TEXTE), 0);
  labelMin = nullptr;
  if (!g.paysage) {                         // Portrait : les minutes sous les heures, en accent
    labelMin = lv_label_create(cadran);
    lv_obj_set_style_text_font(labelMin, g.chiffres, 0);
    lv_obj_set_style_text_color(labelMin, lv_color_hex(COUL_ACCENT), 0);
    lv_obj_set_style_margin_top(labelMin, uiPx(10), 0);
  }
  lv_obj_set_style_margin_top(labelHeure, uiPx(g.paysage ? 6 : 14), 0);

  // Les secondes : une ligne qui se remplit en une minute, et leur valeur au bout
  lv_obj_t *rangeeSec = lv_obj_create(cadran);
  lv_obj_remove_style_all(rangeeSec);
  lv_obj_set_size(rangeeSec, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(rangeeSec, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(rangeeSec, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(rangeeSec, uiPx(8), 0);
  lv_obj_set_style_pad_hor(rangeeSec, uiPx(g.paysage ? 40 : 14), 0);
  lv_obj_set_style_pad_top(rangeeSec, uiPx(6), 0);
  barreSec = creerProgression(rangeeSec);
  lv_obj_set_width(barreSec, 1);
  lv_obj_set_flex_grow(barreSec, 1);
  labelSec = lv_label_create(rangeeSec);
  lv_obj_set_style_text_font(labelSec, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelSec, lv_color_hex(COUL_ACCENT), 0);

  labelDate = lv_label_create(cadran);
  lv_obj_set_style_pad_top(labelDate, uiPx(8), 0);
  lv_obj_set_style_text_font(labelDate, g.texte, 0);
  lv_obj_set_style_text_color(labelDate, lv_color_hex(COUL_TEXTE), 0);

  labelSync = lv_label_create(cadran);
  lv_obj_set_style_text_font(labelSync, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelSync, lv_color_hex(COUL_TEXTE_2), 0);
  lv_obj_set_width(labelSync, lv_pct(100));                     // Passe à la ligne si besoin...
  lv_obj_set_style_text_align(labelSync, LV_TEXT_ALIGN_CENTER, 0);   // ...en restant centré

  // --- Dessous : fuseau et heure d'été ---
  creerSection(droite, T("Réglages", "Settings"));
  ddFuseau = creerDropdown(droite, T("Fuseau", "Time zone"), clockFuseauOptions(), fuseauCb);
  dropdownSetValeur(ddFuseau, reglages.fuseau);

  lv_obj_t *ligne = creerLigne(droite, T("Été auto", "Auto DST"));
  swEte = lv_switch_create(ligne);
  lv_obj_set_size(swEte, uiPx(40), uiPx(22));
  lv_obj_set_style_bg_color(swEte, lv_color_hex(COUL_VERT),
                            LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_state(swEte, LV_STATE_CHECKED, reglages.heureEte);
  lv_obj_add_event_cb(swEte, eteCb, LV_EVENT_VALUE_CHANGED, nullptr);

  derniereSec = -1;
  majHorloge(nullptr);
  timerHorloge = lv_timer_create(majHorloge, 200, nullptr);
}

void horlogeExit() {
  if (timerHorloge) { lv_timer_delete(timerHorloge); timerHorloge = nullptr; }
}
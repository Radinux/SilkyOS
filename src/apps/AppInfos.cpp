#include <Arduino.h>
#include "../Langue.h"
#include <esp_system.h>
#include <esp_ota_ops.h>   // Partition du firmware en cours
#include <nvs.h>           // Statistiques de la NVS
#include "../App.h"
#include "../Ui.h"
#include "../Theme.h"
#include "../Widgets.h"
#include "../Battery.h"
#include "../Diag.h"

#include "../Config.h"

// Page Système : l'anneau de batterie en tête, puis deux blocs rangés
// (Mémoire : jauges ; Appareil : libellé / valeur). Valeurs en blanc, blocs plus clairs que
// les cartes habituelles : tout doit se lire d'un coup d'œil.
static lv_obj_t   *anneauBatt, *labelPct, *labelTension;
static lv_obj_t   *barreRam, *barrePsram, *pctRam, *pctPsram, *detRam, *detPsram, *labelUptime;
static lv_timer_t *timer = nullptr;

static lv_color_t gris() {                          // Libellés : gris clair, lisible sur le bloc
  return lv_color_mix(lv_color_hex(COUL_TEXTE), lv_color_hex(COUL_TEXTE_2), 100);
}

static lv_obj_t *texte(lv_obj_t *parent, const lv_font_t *police, lv_color_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, couleur, 0);
  return l;
}

static lv_obj_t *boite(lv_obj_t *parent, lv_flex_flow_t sens) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(c, sens);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
  return c;
}

// Un bloc : titre d'accent au-dessus, fond gris plus clair que les cartes
static lv_obj_t *bloc(lv_obj_t *contenu, const char *titre) {
  lv_obj_t *t = texte(contenu, uiGabarit().mini, lv_color_hex(COUL_ACCENT));
  lv_label_set_text(t, titre);
  lv_obj_set_style_pad_left(t, uiPx(10), 0);
  lv_obj_set_style_pad_top(t, uiPx(8), 0);
  lv_obj_set_style_margin_bottom(t, -uiPx(3), 0);

  lv_obj_t *b = boite(contenu, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(COUL_CARTE_FOCUS), 0);
  lv_obj_set_style_radius(b, uiPx(16), 0);
  lv_obj_set_style_pad_hor(b, uiPx(10), 0);
  lv_obj_set_style_pad_ver(b, uiPx(4), 0);
  return b;
}

// Rangée du bloc, séparée de la suivante par un filet noir
static lv_obj_t *rangee(lv_obj_t *b) {
  lv_obj_t *r = boite(b, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_ver(r, uiPx(6), 0);
  lv_obj_set_style_pad_row(r, uiPx(4), 0);
  lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(r, 1, 0);
  lv_obj_set_style_border_color(r, lv_color_hex(COUL_FOND), 0);
  return r;
}

static void finBloc(lv_obj_t *b) {                   // Pas de filet sous la dernière rangée
  lv_obj_t *der = lv_obj_get_child(b, -1);
  if (der) lv_obj_set_style_border_width(der, 0, 0);
}

// "Libellé ........ valeur" : renvoie la valeur (blanche, à droite, passe à la ligne si longue)
static lv_obj_t *info(lv_obj_t *b, const char *nom) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *r = rangee(b);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_column(r, uiPx(6), 0);
  lv_label_set_text(texte(r, g.mini, gris()), nom);
  lv_obj_t *v = texte(r, g.mini, lv_color_hex(COUL_TEXTE));
  lv_obj_set_flex_grow(v, 1);
  lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_text(v, "-");
  return v;
}

// Jauge : "Nom ....... 42 %", barre épaisse, détail en petit dessous
static lv_obj_t *jauge(lv_obj_t *b, const char *nom, lv_obj_t **pct, lv_obj_t **detail) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *r = rangee(b);
  lv_obj_t *haut = boite(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(haut, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_label_set_text(texte(haut, g.texte, lv_color_hex(COUL_TEXTE)), nom);
  *pct = texte(haut, g.texte, lv_color_hex(COUL_TEXTE));

  lv_obj_t *barre = lv_bar_create(r);
  lv_obj_set_size(barre, lv_pct(100), uiPx(6));
  lv_obj_set_style_radius(barre, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_radius(barre, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(barre, lv_color_hex(COUL_FOND), 0);
  lv_obj_set_style_bg_opa(barre, LV_OPA_COVER, 0);

  *detail = texte(r, g.mini, gris());
  return barre;
}

// Valeur, couleur (accent → orange → rouge quand ça se remplit), pourcentage
static void majJauge(lv_obj_t *barre, lv_obj_t *pct, uint32_t utilise, uint32_t total) {
  int p = total ? (int)((uint64_t)utilise * 100 / total) : 0;
  lv_bar_set_value(barre, p, LV_ANIM_ON);
  uint32_t c = p > 75 ? COUL_ROUGE : p > 50 ? COUL_ATTENTION : COUL_ACCENT;
  lv_obj_set_style_bg_color(barre, lv_color_hex(c), LV_PART_INDICATOR);
  lv_obj_set_style_text_color(pct, lv_color_hex(p > 50 ? c : COUL_TEXTE), 0);
  lv_label_set_text_fmt(pct, "%d %%", p);
}

// "1.2 / 8.0 Mo" (le printf de LVGL n'affiche pas les float : dixièmes à la main)
static void detailMo(lv_obj_t *l, uint32_t utilise, uint32_t total) {
  uint32_t u = utilise / 104858, t = total / 104858;
  lv_label_set_text_fmt(l, "%lu.%lu / %lu.%lu Mo", (unsigned long)(u / 10), (unsigned long)(u % 10),
                        (unsigned long)(t / 10), (unsigned long)(t % 10));
}

// ---------- Mises à jour périodiques ----------
static void majBatterie() {
  int mv = (int)(batteryVolts() * 1000);
  bool usb = batteryOnUsb();
  int p = usb ? 100 : batteryPercent();
  uint32_t c = usb ? COUL_VERT : p < 15 ? COUL_ROUGE : p < 30 ? COUL_ATTENTION : COUL_VERT;
  lv_arc_set_value(anneauBatt, p * 10);
  lv_obj_set_style_arc_color(anneauBatt, lv_color_hex(c), LV_PART_INDICATOR);
  // En charge : l'éclair (les chiffres fins n'ont pas les symboles, il prend la grande police)
  const Gabarit &g = uiGabarit();
  lv_obj_set_style_text_font(labelPct, usb ? g.grande : g.chiffresAnneau, 0);
  lv_obj_set_style_text_color(labelPct, lv_color_hex(usb ? COUL_VERT : COUL_TEXTE), 0);
  if (usb) lv_label_set_text(labelPct, LV_SYMBOL_CHARGE);
  else     lv_label_set_text_fmt(labelPct, "%d", p);
  lv_label_set_text_fmt(labelTension, usb ? "%d.%02d V" : "%%  %d.%02d V", mv / 1000, (mv % 1000) / 10);
}

static void majInfos(lv_timer_t *) {
  majBatterie();

  uint32_t ht = ESP.getHeapSize(),  hl = ESP.getFreeHeap();
  uint32_t pt = ESP.getPsramSize(), pl = ESP.getFreePsram();
  majJauge(barreRam, pctRam, ht - hl, ht);
  lv_label_set_text_fmt(detRam, "%lu / %lu ko", (unsigned long)((ht - hl) / 1024), (unsigned long)(ht / 1024));
  majJauge(barrePsram, pctPsram, pt - pl, pt);
  detailMo(detPsram, pt - pl, pt);

  unsigned long s = millis() / 1000;
  if (s >= 86400) lv_label_set_text_fmt(labelUptime, T("%lu j %02lu:%02lu", "%lu d %02lu:%02lu"),
                                        s / 86400, (s / 3600) % 24, (s / 60) % 60);
  else            lv_label_set_text_fmt(labelUptime, "%02lu:%02lu:%02lu", s / 3600, (s / 60) % 60, s % 60);
}

// ---------- API de la page ----------
void infosCreate(lv_obj_t *contenu) {
  const Gabarit &g = uiGabarit();

  // --- En tête : la batterie, en anneau ---
  lv_obj_t *heros = creerCadran(contenu);
  lv_obj_t *dedans;
  anneauBatt = creerAnneau(heros, uiPx(uiPaysage() ? 92 : 108), &dedans);
  lv_obj_set_style_arc_width(anneauBatt, uiPx(7), LV_PART_MAIN);
  lv_obj_set_style_arc_width(anneauBatt, uiPx(7), LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(anneauBatt, lv_color_hex(COUL_CARTE_FOCUS), LV_PART_MAIN);
  labelPct = texte(dedans, g.chiffresAnneau, lv_color_hex(COUL_TEXTE));
  labelTension = texte(dedans, g.mini, gris());

  lv_obj_t *nom = texte(heros, g.titre, lv_color_hex(COUL_TEXTE));
  lv_label_set_text(nom, "SilkyOS " SILKY_VERSION);
  lv_obj_set_style_margin_top(nom, uiPx(4), 0);
  lv_obj_t *puce = texte(heros, g.mini, gris());
  lv_obj_set_width(puce, lv_pct(100));
  lv_obj_set_style_text_align(puce, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text_fmt(puce, T("%s - %d coeurs - %lu MHz", "%s - %d cores - %lu MHz"),
                        ESP.getChipModel(), ESP.getChipCores(), (unsigned long)getCpuFrequencyMhz());

  // --- Mémoire ---
  lv_obj_t *b = bloc(contenu, T("Mémoire", "Memory"));
  barreRam   = jauge(b, "RAM",   &pctRam,   &detRam);
  barrePsram = jauge(b, "PSRAM", &pctPsram, &detPsram);

  // Lu UNE seule fois : getSketchSize() relit tout le firmware en flash !
  lv_obj_t *pctFw, *detFw;
  lv_obj_t *barreFw = jauge(b, "Firmware", &pctFw, &detFw);
  const esp_partition_t *emplacement = esp_ota_get_running_partition();
  majJauge(barreFw, pctFw, ESP.getSketchSize(), emplacement->size);
  detailMo(detFw, ESP.getSketchSize(), emplacement->size);

  nvs_stats_t stats;
  if (nvs_get_stats(nullptr, &stats) == ESP_OK) {
    lv_obj_t *pctNvs, *detNvs;
    lv_obj_t *barreNvs = jauge(b, T("Réglages (NVS)", "Settings (NVS)"), &pctNvs, &detNvs);
    majJauge(barreNvs, pctNvs, stats.used_entries, stats.total_entries);
    lv_label_set_text_fmt(detNvs, T("%u / %u entrées", "%u / %u entries"),
                          (unsigned)stats.used_entries, (unsigned)stats.total_entries);
  }
  finBloc(b);

  // --- Appareil ---
  b = bloc(contenu, T("Appareil", "Device"));
  labelUptime = info(b, T("Allumé depuis", "Uptime"));
  lv_obj_t *reset = info(b, T("Dernier reset", "Last reset"));
  lv_label_set_text(reset, diagRaisonReset());
  esp_reset_reason_t r = esp_reset_reason();
  if (r == ESP_RST_PANIC || r == ESP_RST_BROWNOUT || r == ESP_RST_INT_WDT ||
      r == ESP_RST_TASK_WDT || r == ESP_RST_WDT)
    lv_obj_set_style_text_color(reset, lv_color_hex(COUL_ROUGE), 0);
  // Arrondi au Mo le plus proche (la puce annonce 8189 Ko de PSRAM, pas 8192)
  lv_label_set_text_fmt(info(b, "Flash"), "%lu Mo", (unsigned long)((ESP.getFlashChipSize() + (1 << 19)) >> 20));
  lv_label_set_text_fmt(info(b, "PSRAM"), "%lu Mo", (unsigned long)((ESP.getPsramSize() + (1 << 19)) >> 20));
  lv_label_set_text_fmt(info(b, "Build"), "%d", SILKY_BUILD);
  finBloc(b);

  majInfos(nullptr);
  timer = lv_timer_create(majInfos, 500, nullptr);
}

void infosExit() {
  if (timer) { lv_timer_delete(timer); timer = nullptr; }
}

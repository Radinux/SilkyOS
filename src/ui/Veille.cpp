#include <Arduino.h>
#include "../Langue.h"
#include <lvgl.h>
#include "../Battery.h"
#include "../Clock.h"
#include "../Display.h"
#include "../Icones.h"
#include "../Lvgl.h"
#include "../Meteo.h"
#include "../Network.h"
#include "../Storage.h"
#include "../Theme.h"
#include "../Ui.h"
#include "UiInterne.h"

// Durées en secondes, dans le même ordre que uiVeilleOptions() (0 = jamais)
static const uint16_t DUREES[]   = { 0, 15, 30, 60, 120, 300 };
static const uint8_t  NB_DUREES  = sizeof(DUREES) / sizeof(DUREES[0]);

static const uint8_t  LUMI_AOD   = 38;      // ~15 % de 255
static const uint32_t CPU_VEILLE = 80;      // MHz : le minimum compatible avec le WiFi
static const uint32_t CPU_NORMAL = 240;

// Fenêtre de synchronisation WiFi pendant la veille
static const uint32_t PERIODE_FENETRE = 60UL * 60 * 1000;   // Une fois par heure
static const uint32_t DUREE_FENETRE   = 60UL * 1000;        // Au plus 1 minute

static bool      enVeille = false;
static lv_obj_t *voileAod = nullptr, *heureAod, *dateAod, *battAod;
static lv_obj_t *bandeMeteo, *icoMeteoAod, *tempMeteoAod;
static int       derniereMinuteAod = -2;
static lv_obj_t *haloAod, *eclairAod;       // En charge : halo vert sur le pourtour, éclair en haut
static int       haloPct = -1;              // Remplissage du halo (-1 = niveau inconnu : halo plein)
static int8_t    dernierUsbAod = -1;

static bool      wifiCoupe      = false;    // Le WiFi a-t-il été coupé par la veille ?
static bool      fenetreActive  = false;    // WiFi rallumé temporairement pour se synchroniser
static uint32_t  debutCoupure   = 0;
static uint32_t  debutFenetre   = 0;
static uint32_t  meteoAvant     = 0;        // Date de la météo au début de la fenêtre

const char *uiVeilleOptions() {
  return T("Jamais\n15 s\n30 s\n1 min\n2 min\n5 min", "Never\n15 s\n30 s\n1 min\n2 min\n5 min");
}

bool uiEnVeille() { return enVeille; }

// ---------- Halo de charge : un trait vert qui fait le tour de l'écran ----------
// Part du haut au centre (sous l'éclair) et tourne dans le sens horaire, proportionnel au %.
static void tracerTrait(lv_layer_t *layer, lv_draw_line_dsc_t *d, float x1, float y1, float x2, float y2) {
  d->p1.x = x1; d->p1.y = y1; d->p2.x = x2; d->p2.y = y2;
  lv_draw_line(layer, d);
}

static void tracerCoin(lv_layer_t *layer, lv_draw_arc_dsc_t *d, int32_t cx, int32_t cy,
                       float debut, float fin) {
  d->center.x = cx; d->center.y = cy;
  d->start_angle = debut; d->end_angle = fin;
  lv_draw_arc(layer, d);
}

// Trace le chemin du halo sur `fraction` (0..1) du tour
static void tracerHalo(lv_layer_t *layer, const lv_area_t *zone, int32_t ep, int32_t r,
                       lv_color_t c, lv_opa_t opa, float fraction) {
  float m  = ep / 2.0f;
  float x1 = zone->x1 + m, y1 = zone->y1 + m, x2 = zone->x2 - m, y2 = zone->y2 - m;
  float cx = (x1 + x2) / 2;
  float lh = (x2 - x1) - 2 * r, lv = (y2 - y1) - 2 * r, la = 3.14159f * r / 2;
  float reste = fraction * (2 * lh + 2 * lv + 4 * la);

  lv_draw_line_dsc_t dl; lv_draw_line_dsc_init(&dl);
  dl.color = c; dl.opa = opa; dl.width = ep;   // Bouts carrés : les tronçons se raccordent sans surépaisseur
  lv_draw_arc_dsc_t da; lv_draw_arc_dsc_init(&da);
  da.color = c; da.opa = opa; da.width = ep; da.radius = r + ep / 2;

  // Les 9 tronçons du tour : demi-haut droit, coin, droite, coin, bas, coin, gauche, coin, demi-haut gauche
  struct { bool arc; float l; } t[] = {
    { false, lh / 2 }, { true, la }, { false, lv }, { true, la }, { false, lh },
    { true, la }, { false, lv }, { true, la }, { false, lh / 2 },
  };
  for (int i = 0; i < 9 && reste > 0.5f; i++) {
    float f = reste >= t[i].l ? 1 : reste / t[i].l;
    reste -= t[i].l;
    bool bout = opa == LV_OPA_COVER && (reste <= 0.5f || i == 8);   // Seule la pointe est arrondie
    dl.round_end = bout; da.rounded = bout;
    switch (i) {
      case 0: tracerTrait(layer, &dl, cx, y1, cx + f * lh / 2, y1); break;
      case 1: tracerCoin(layer, &da, x2 - r, y1 + r, 270, 270 + 90 * f); break;
      case 2: tracerTrait(layer, &dl, x2, y1 + r, x2, y1 + r + f * lv); break;
      case 3: tracerCoin(layer, &da, x2 - r, y2 - r, 0, 90 * f); break;
      case 4: tracerTrait(layer, &dl, x2 - r, y2, x2 - r - f * lh, y2); break;
      case 5: tracerCoin(layer, &da, x1 + r, y2 - r, 90, 90 + 90 * f); break;
      case 6: tracerTrait(layer, &dl, x1, y2 - r, x1, y2 - r - f * lv); break;
      case 7: tracerCoin(layer, &da, x1 + r, y1 + r, 180, 180 + 90 * f); break;
      case 8: tracerTrait(layer, &dl, x1 + r, y1, x1 + r + f * lh / 2, y1); break;
    }
  }
}

static void dessinerHalo(lv_event_t *e) {
  lv_obj_t *o = (lv_obj_t *)lv_event_get_target(e);
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t zone;
  lv_obj_get_coords(o, &zone);
  int32_t ep = uiPx(8), r = uiPx(26);
  lv_color_t vert = lv_color_hex(COUL_VERT);
  tracerHalo(layer, &zone, ep, r, vert, LV_OPA_20, 1.0f);                       // Piste
  tracerHalo(layer, &zone, ep, r, vert, LV_OPA_COVER, haloPct < 0 ? 1.0f : haloPct / 100.0f);
}

// ---------- AOD : une horloge minimaliste sur le calque supérieur ----------
static void creerAod() {
  voileAod = uiCreerVoile();

  heureAod = lv_label_create(voileAod);       // Polices et marges : entrerVeille(), selon l'écran

  dateAod = lv_label_create(voileAod);

  // Bande météo : icône colorée + température, côte à côte
  bandeMeteo = lv_obj_create(voileAod);
  lv_obj_set_size(bandeMeteo, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_bg_opa(bandeMeteo, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(bandeMeteo, 0, 0);
  lv_obj_set_style_pad_all(bandeMeteo, 0, 0);
  lv_obj_set_scrollable(bandeMeteo, false);
  lv_obj_set_flex_flow(bandeMeteo, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bandeMeteo, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  icoMeteoAod = lv_label_create(bandeMeteo);
  tempMeteoAod = lv_label_create(bandeMeteo);

  battAod = lv_label_create(voileAod);

  // Halo de charge, hors de la mise en page (par-dessus tout l'écran)
  lv_obj_set_style_pad_all(voileAod, 0, 0);    // Le halo touche les bords (le contenu reste centré)
  haloAod = lv_obj_create(voileAod);
  lv_obj_remove_style_all(haloAod);
  lv_obj_add_flag(haloAod, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_remove_flag(haloAod, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(haloAod, dessinerHalo, LV_EVENT_DRAW_MAIN, nullptr);

  eclairAod = lv_label_create(voileAod);       // Fond noir : il coupe le halo, comme une encoche
  lv_obj_add_flag(eclairAod, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_label_set_text(eclairAod, LV_SYMBOL_CHARGE);

  lv_obj_set_hidden(voileAod, true);
}

// Ne redessine que quand la minute change : ~1 rafraîchissement par minute
static void majAod() {
  static const char *joursFr[] = { "Dim.", "Lun.", "Mar.", "Mer.", "Jeu.", "Ven.", "Sam." };
  static const char *joursEn[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
  const char **jours = langueAnglais() ? joursEn : joursFr;
  struct tm t;
  int minute = clockGet(&t) ? t.tm_hour * 60 + t.tm_min : -1;
  if (minute == derniereMinuteAod) return;
  derniereMinuteAod = minute;

  if (minute < 0) {
    lv_label_set_text(heureAod, "--:--");
    lv_label_set_text(dateAod, "");
  } else {
    lv_label_set_text_fmt(heureAod, "%02d:%02d", t.tm_hour, t.tm_min);
    lv_label_set_text_fmt(dateAod, "%s %d", jours[t.tm_wday], t.tm_mday);
  }

  // Bande météo : affichée seulement si on a des données
  Meteo m;
  if (meteoGet(&m)) {
    const char *ico;
    uint32_t couleur;
    iconeMeteo(m.code, &ico, &couleur);
    lv_label_set_text(icoMeteoAod, ico);
    lv_obj_set_style_text_color(icoMeteoAod, lv_color_hex(couleur), 0);
    lv_label_set_text_fmt(tempMeteoAod, "%d°", m.temp);
    lv_obj_set_hidden(bandeMeteo, false);
  } else {
    lv_obj_set_hidden(bandeMeteo, true);
  }

  if (batteryOnUsb()) {
    int p = batteryChargeEstimee();
    if (p != haloPct) { haloPct = p; lv_obj_invalidate(haloAod); }
    if (p < 0) lv_label_set_text(battAod, T("En charge", "Charging"));
    else       lv_label_set_text_fmt(battAod, "%d%%", p);
  } else {
    lv_label_set_text_fmt(battAod, "%d%%", batteryPercent());
  }
}

// Branchement / débranchement pendant la veille : halo, éclair, couleur du %
static void majCharge() {
  bool usb = batteryOnUsb();
  if (usb == dernierUsbAod) return;
  dernierUsbAod = usb;
  lv_obj_set_hidden(haloAod, !usb);
  lv_obj_set_hidden(eclairAod, !usb);
  lv_obj_set_style_text_color(battAod, lv_color_hex(usb ? COUL_VERT : COUL_TEXTE_2), 0);
  lv_obj_set_style_text_font(battAod, usb ? uiGabarit().texte : uiGabarit().mini, 0);
  derniereMinuteAod = -2;
}

// ---------- WiFi en veille : coupé, avec une courte fenêtre de synchro par heure ----------
static void gererFenetreWifi() {
  if (!wifiCoupe) return;
  uint32_t maintenant = millis();
  Meteo m;

  if (!fenetreActive) {
    if (maintenant - debutCoupure < PERIODE_FENETRE) return;

    // C'est l'heure : on rallume le WiFi (l'heure NTP se recale à la connexion)
    meteoGet(&m);
    meteoAvant = m.majMillis;
    netApply(reglages.modeWifi);
    meteoDemanderMaj();                     // Sera traité dès que la connexion est établie
    fenetreActive = true;
    debutFenetre  = maintenant;
    Serial.println("[Veille] Fenetre WiFi ouverte");
    return;
  }

  // Fenêtre ouverte : on referme dès que la météo est arrivée, ou au bout du délai maximal
  bool meteoRecue = meteoGet(&m) && m.majMillis != meteoAvant;
  if (meteoRecue || maintenant - debutFenetre > DUREE_FENETRE) {
    netApply(ATS_WIFI_OFF);
    fenetreActive = false;
    debutCoupure  = maintenant;
    derniereMinuteAod = -2;                 // L'AOD affichera la nouvelle météo tout de suite
    Serial.printf("[Veille] Fenetre WiFi fermee (%s)\n", meteoRecue ? "meteo recue" : "delai");
  }
}

// ---------- Entrée et sortie de veille ----------
static void entrerVeille() {
  enVeille = true;
  lvglSetVeille(true);

  if (reglages.aod) {
    if (!voileAod) creerAod();

    // Tailles : l'écran a pu tourner depuis la création de l'AOD
    const Gabarit &g = uiGabarit();
    lv_obj_set_style_text_font(heureAod, g.paysage ? g.chiffres : g.chiffresPetits, 0);
    lv_obj_set_style_text_font(dateAod, g.texte, 0);
    lv_obj_set_style_text_font(icoMeteoAod, g.icone, 0);
    lv_obj_set_style_text_font(tempMeteoAod, g.texte, 0);
    lv_obj_set_style_text_font(battAod, g.mini, 0);
    lv_obj_set_style_pad_column(bandeMeteo, uiPx(6), 0);
    lv_obj_set_style_pad_row(voileAod, uiPx(uiPaysage() ? 8 : 14), 0);

    // Couleurs du thème actif, posées à chaque entrée (le thème a pu changer)
    lv_obj_set_style_bg_color(voileAod, lv_color_hex(COUL_FOND), 0);
    lv_obj_set_style_text_color(heureAod, lv_color_hex(COUL_TEXTE), 0);
    lv_obj_set_style_text_color(dateAod,  lv_color_hex(COUL_ACCENT), 0);
    lv_obj_set_style_text_color(tempMeteoAod, lv_color_hex(COUL_TEXTE_2), 0);
    lv_obj_set_style_text_color(battAod,  lv_color_hex(COUL_TEXTE_2), 0);

    // Halo : tout l'écran ; éclair posé dessus, en haut au centre
    lv_obj_set_size(haloAod, lv_pct(100), lv_pct(100));
    lv_obj_align(haloAod, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_text_font(eclairAod, g.texte, 0);
    lv_obj_set_style_text_color(eclairAod, lv_color_hex(COUL_VERT), 0);
    lv_obj_set_style_bg_color(eclairAod, lv_color_hex(COUL_FOND), 0);
    lv_obj_set_style_bg_opa(eclairAod, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(eclairAod, uiPx(6), 0);
    lv_obj_align(eclairAod, LV_ALIGN_TOP_MID, 0, -uiPx(4));   // Centré sur le trait du haut
    dernierUsbAod = -1;

    derniereMinuteAod = -2;                 // Force l'affichage immédiat
    majCharge();
    majAod();
    lv_obj_set_hidden(voileAod, false);
    displaySetBrightness(LUMI_AOD);
  } else {
    displayEteindre();
  }

  setCpuFrequencyMhz(CPU_VEILLE);           // Moins vite = beaucoup moins de courant

  // Le WiFi est le plus gros consommateur : on le coupe pendant la veille
  // (en Auto, il est déjà éteint presque tout le temps : on le laisse faire)
  if (reglages.modeWifi != ATS_WIFI_OFF && reglages.modeWifi != ATS_WIFI_AUTO) {
    netApply(ATS_WIFI_OFF);
    wifiCoupe     = true;
    fenetreActive = false;
    debutCoupure  = millis();
  }
}

void veilleReveiller() {
  if (!enVeille) return;
  enVeille = false;
  lvglSetVeille(false);

  setCpuFrequencyMhz(CPU_NORMAL);

  if (wifiCoupe) {
    netApply(reglages.modeWifi);            // Reconnexion en tâche de fond : l'écran n'attend pas
    wifiCoupe     = false;
    fenetreActive = false;
  }

  if (voileAod) lv_obj_set_hidden(voileAod, true);
  displaySetBrightness(reglages.luminosite);
}

// autorisee = false pendant une mise à jour ou une alerte : on reste (ou on se remet) allumé
void veilleMaj(bool autorisee) {
  if (enVeille) {
    if (lvglPopReveil() || !autorisee) { veilleReveiller(); return; }
    if (reglages.aod) {
      majCharge();
      majAod();
    }
    gererFenetreWifi();
    return;
  }

  uint16_t duree = DUREES[reglages.veille < NB_DUREES ? reglages.veille : 0];
  if (!autorisee || duree == 0) return;

  if (lvglInactivite() > duree * 1000UL) entrerVeille();
}
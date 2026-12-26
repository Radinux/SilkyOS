#include <Arduino.h>
#include "../Langue.h"
#include <esp_ota_ops.h>
#include "../App.h"
#include "../Ui.h"
#include "../Config.h"
#include "../Fota.h"
#include "../Network.h"
#include "../Battery.h"
#include "../Theme.h"
#include "../Widgets.h"

// =====================================================================
//  Réglages > Mise a jour : la version installée, l'état du serveur,
//  et un bouton pour vérifier tout de suite (l'installation suit toute seule,
//  avec l'écran de progression habituel)
// =====================================================================
static lv_obj_t   *labelEtat, *labelDetail, *btnVerifier, *labelBouton;
static lv_timer_t *timerMaj = nullptr;
static int8_t      dernierEtat = -1;
static uint32_t    derniereMinute = UINT32_MAX;

static void majPage(lv_timer_t *) {
  FotaEtat e = fotaEtat();
  bool wifi = netIsConnected();
  uint32_t minutes = fotaDerniereVerif() ? (millis() - fotaDerniereVerif()) / 60000 : UINT32_MAX;
  int8_t cle = e * 2 + (wifi ? 1 : 0);
  if (cle == dernierEtat && minutes == derniereMinute) return;
  dernierEtat = cle;
  derniereMinute = minutes;

  uint32_t couleur = COUL_TEXTE;
  switch (e) {
    case FOTA_JAMAIS:
      lv_label_set_text(labelEtat, wifi ? T("Pas encore vérifié", "Not checked yet") : T("En attente du WiFi", "Waiting for WiFi"));
      couleur = COUL_TEXTE_2;
      break;
    case FOTA_VERIFICATION:
      lv_label_set_text(labelEtat, T("Vérification…", "Checking…"));
      couleur = COUL_TEXTE_2;
      break;
    case FOTA_A_JOUR:
      lv_label_set_text(labelEtat, langueAnglais() ? LV_SYMBOL_OK "  Up to date" : LV_SYMBOL_OK "  À jour");
      couleur = COUL_VERT;
      break;
    case FOTA_DISPONIBLE:
      lv_label_set_text_fmt(labelEtat, T("Version %s disponible", "Version %s available"), fotaVersionDistante());
      couleur = COUL_ACCENT;
      break;
    case FOTA_BATTERIE:
      lv_label_set_text_fmt(labelEtat, T("Version %s disponible", "Version %s available"), fotaVersionDistante());
      couleur = COUL_ATTENTION;
      break;
    case FOTA_ERREUR:
      lv_label_set_text(labelEtat, T("Serveur injoignable", "Server unreachable"));
      couleur = COUL_ROUGE;
      break;
  }
  lv_obj_set_style_text_color(labelEtat, lv_color_hex(couleur), 0);

  // Le détail : ce qu'il faut faire, ou quand on a vérifié
  if (e == FOTA_BATTERIE) {
    lv_label_set_text(labelDetail, T("Batterie trop faible : branche l'USB pour installer", "Battery too low: plug in USB to install"));
  } else if (!wifi && reglages.modeWifi == ATS_WIFI_AUTO && minutes == UINT32_MAX) {
    lv_label_set_text(labelDetail, T("Le WiFi s'allume juste le temps de vérifier", "WiFi turns on just to check"));
  } else if (!wifi && reglages.modeWifi != ATS_WIFI_AUTO) {
    lv_label_set_text(labelDetail, T("Active le WiFi (Réglages > WiFi) pour vérifier", "Turn on WiFi (Settings > Network) to check"));
  } else if (minutes == UINT32_MAX) {
    lv_label_set_text(labelDetail, "");
  } else if (minutes == 0) {
    lv_label_set_text(labelDetail, T("Vérifié à l'instant", "Checked just now"));
  } else if (minutes < 60) {
    lv_label_set_text_fmt(labelDetail, T("Vérifié il y a %lu min", "Checked %lu min ago"), (unsigned long)minutes);
  } else {
    lv_label_set_text_fmt(labelDetail, T("Vérifié il y a %lu h", "Checked %lu h ago"), (unsigned long)(minutes / 60));
  }

  bool installer = e == FOTA_DISPONIBLE || e == FOTA_BATTERIE;
  lv_label_set_text(labelBouton, installer ? (langueAnglais() ? LV_SYMBOL_DOWNLOAD "  Install" : LV_SYMBOL_DOWNLOAD "  Installer")
                                           : (langueAnglais() ? LV_SYMBOL_REFRESH "  Check" : LV_SYMBOL_REFRESH "  Vérifier"));
  bool possible = (wifi || reglages.modeWifi == ATS_WIFI_AUTO) && e != FOTA_VERIFICATION;
  lv_obj_set_state(btnVerifier, LV_STATE_DISABLED, !possible);
  lv_obj_set_style_text_color(labelBouton, lv_color_hex(possible ? COUL_ACCENT : COUL_TEXTE_2), 0);
}

static void verifierCb(lv_event_t *) {
  if (!netIsConnected() && reglages.modeWifi != ATS_WIFI_AUTO) return;
  netReveiller();                  // Mode Auto : le WiFi s'allume le temps de vérifier
  if (fotaEtat() == FOTA_DISPONIBLE || fotaEtat() == FOTA_BATTERIE) {
    fotaInstaller();               // L'écran de progression prend le relais
    return;
  }
  fotaVerifierMaintenant();        // La tâche réseau s'en charge
  dernierEtat = -1;
  lv_label_set_text(labelEtat, T("Vérification…", "Checking…"));
  lv_obj_set_style_text_color(labelEtat, lv_color_hex(COUL_TEXTE_2), 0);
}

void majPageCreate(lv_obj_t *contenu) {
  // --- Le cadran : la version installée ---
  lv_obj_t *cadran = creerCadran(contenu);

  lv_obj_t *nom = lv_label_create(cadran);
  lv_label_set_text(nom, "SilkyOS");
  lv_obj_set_style_text_color(nom, lv_color_hex(COUL_TEXTE_2), 0);

  lv_obj_t *version = lv_label_create(cadran);
  lv_label_set_text(version, SILKY_VERSION);
  lv_obj_set_style_text_font(version, uiGabarit().geante, 0);
  lv_obj_set_style_text_color(version, lv_color_hex(COUL_TEXTE), 0);

  lv_obj_t *build = lv_label_create(cadran);
  const esp_partition_t *part = esp_ota_get_running_partition();
  lv_label_set_text_fmt(build, "Build %d - %s", SILKY_BUILD, part ? part->label : "?");
  lv_obj_set_style_text_font(build, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(build, lv_color_hex(COUL_TEXTE_2), 0);

  // --- L'état du serveur ---
  lv_obj_t *carte = creerCarte(contenu);
  lv_obj_set_flex_align(carte, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(carte, uiPx(2), 0);

  labelEtat = lv_label_create(carte);
  lv_obj_set_width(labelEtat, lv_pct(100));
  lv_obj_set_style_text_align(labelEtat, LV_TEXT_ALIGN_CENTER, 0);

  labelDetail = lv_label_create(carte);
  lv_obj_set_width(labelDetail, lv_pct(100));
  lv_obj_set_style_text_align(labelDetail, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(labelDetail, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(labelDetail, lv_color_hex(COUL_TEXTE_2), 0);

  // --- Vérifier maintenant ---
  btnVerifier = lv_button_create(contenu);
  lv_obj_set_size(btnVerifier, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btnVerifier);
  labelBouton = lv_label_create(btnVerifier);
  lv_label_set_text(labelBouton, langueAnglais() ? LV_SYMBOL_REFRESH "  Check" : LV_SYMBOL_REFRESH "  Vérifier");
  lv_obj_center(labelBouton);
  lv_obj_add_event_cb(btnVerifier, verifierCb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *note = lv_label_create(contenu);
  lv_label_set_text(note, T("Quand une version plus récente est trouvée, Silky demande avant de l'installer. Si elle ne démarre pas, SilkyOS revient à celle-ci.",
                            "When a newer version is found, Silky asks before installing it. If it fails to start, SilkyOS goes back to this one."));
  lv_obj_set_width(note, lv_pct(100));
  lv_obj_set_style_pad_hor(note, uiPx(4), 0);
  lv_obj_set_style_text_font(note, uiGabarit().mini, 0);
  lv_obj_set_style_text_color(note, lv_color_hex(COUL_TEXTE_2), 0);

  dernierEtat = -1;
  derniereMinute = UINT32_MAX;
  majPage(nullptr);
  timerMaj = lv_timer_create(majPage, 500, nullptr);
}

void majPageExit() {
  if (timerMaj) { lv_timer_delete(timerMaj); timerMaj = nullptr; }
}

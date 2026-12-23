#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include "Battery.h"
#include "Config.h"
#include "Fota.h"
#include "Network.h"
#include "Rollback.h"

static const char *URL_VERSION =
  "https://raw.githubusercontent.com/Radinux/SilkyOS/master/version.json";

static const uint8_t BATTERIE_MIN = 30;    // % minimum pour installer hors USB

static volatile bool     dejaVerifie   = false;
static volatile FotaEtat etat          = FOTA_JAMAIS;
static volatile uint32_t derniereVerif = 0;
static char              versionDistante[12] = "";
static String            urlDisponible;
static volatile int      buildDistantVu = 0;
static volatile bool     installDemandee = false;

void        fotaVerifierMaintenant() { dejaVerifie = false; }
void        fotaInstaller()          { installDemandee = true; netReveiller(); }   // Mode Auto : WiFi
bool        fotaInstallationDemandee() { return installDemandee; }
int         fotaBuildDistant()       { return buildDistantVu; }
FotaEtat    fotaEtat()               { return etat; }
const char *fotaVersionDistante()    { return versionDistante; }
uint32_t    fotaDerniereVerif()      { return derniereVerif; }

// Télécharge et installe le firmware, en montrant la progression à l'écran
static void installer(const String &url) {
  WiFiClientSecure client;
  client.setInsecure();

  // GitHub redirige les téléchargements vers ses serveurs de fichiers : il faut suivre
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(false);          // On redémarre nous-mêmes, après avoir armé le rollback

  httpUpdate.onProgress([](int recu, int total) {
    uint8_t p = total > 0 ? (uint64_t)recu * 100 / total : 0;
    netOtaSignaler(OTA_EN_COURS, p > 99 ? 99 : p);
  });

  Serial.printf("[FOTA] Telechargement de %s\n", url.c_str());
  netOtaSignaler(OTA_EN_COURS, 0);
  t_httpUpdate_return resultat = httpUpdate.update(client, url);

  if (resultat == HTTP_UPDATE_OK) {
    rollbackArmer();                         // Le prochain démarrage sera à l'essai
    netOtaSignaler(OTA_REUSSI, 100);
    Serial.println("[FOTA] Installation reussie, redemarrage...");
    delay(2000);                             // Le temps de voir "Redémarrage…" à l'écran
    ESP.restart();
  } else {
    Serial.printf("[FOTA] Echec : %s\n", httpUpdate.getLastErrorString().c_str());
    netOtaSignaler(OTA_ECHEC, 0);
    etat = FOTA_ERREUR;
  }
}

static void verifier() {
  etat = FOTA_VERIFICATION;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;

  http.begin(client, URL_VERSION);
  int code = http.GET();

  if (code != HTTP_CODE_OK) {
    Serial.printf("[FOTA] Erreur HTTP %d\n", code);
    http.end();
    etat = FOTA_ERREUR;
    derniereVerif = millis();
    return;
  }

  String corps = http.getString();
  http.end();

  JsonDocument doc;
  derniereVerif = millis();
  if (deserializeJson(doc, corps) || doc["build"].isNull()) {
    Serial.println("[FOTA] version.json illisible");
    etat = FOTA_ERREUR;
    return;
  }

  int buildDistant = doc["build"].as<int>();
  strlcpy(versionDistante, doc["version"] | "", sizeof(versionDistante));
  Serial.printf("[FOTA] Local %d, distant %d\n", SILKY_BUILD, buildDistant);

  if (buildDistant <= SILKY_BUILD) {
    Serial.println("[FOTA] SilkyOS est a jour");
    etat = FOTA_A_JOUR;
    return;
  }

  String url = doc["url"].as<String>();
  if (url.length() == 0) {
    Serial.println("[FOTA] Pas d'URL de firmware dans version.json");
    etat = FOTA_ERREUR;
    return;
  }

  // On n'installe rien tout seul : l'écran demande d'abord (voir Superpositions)
  Serial.println("[FOTA] Mise a jour disponible, en attente de l'accord");
  urlDisponible  = url;
  buildDistantVu = buildDistant;
  etat = FOTA_DISPONIBLE;
}

static void installerSiDemande() {
  if (!installDemandee) return;
  installDemandee = false;
  if (urlDisponible.length() == 0) return;

  // Sécurité : jamais d'installation sur une batterie faible (une coupure en pleine écriture...)
  if (!batteryOnUsb() && batteryPercent() < BATTERIE_MIN) {
    Serial.println("[FOTA] Batterie trop faible, installation refusee");
    etat = FOTA_BATTERIE;
    return;
  }
  installer(urlDisponible);
}

void fotaTache() {
  if (!netIsConnected()) return;
  installerSiDemande();
  if (dejaVerifie) return;
  dejaVerifie = true;
  verifier();
}
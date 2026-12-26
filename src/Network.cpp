#include <WiFi.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ElegantOTA.h>
#include "Network.h"
#include "Langue.h"
#include "Storage.h"
#include "Clock.h"
#include "Meteo.h"
#include "Web.h"
#include "Rollback.h"
#include "Fota.h"
#include "Bluetooth.h"

enum Etat : uint8_t { ETAT_OFF, ETAT_CONNEXION, ETAT_CONNECTE, ETAT_ECHEC, ETAT_PORTAIL };

// Écrit par la tâche réseau, lu par l'interface
static volatile uint8_t etat = ETAT_OFF;

// État de l'OTA : écrit par la tâche réseau, lu par l'interface
static volatile uint8_t otaEtat     = OTA_AUCUN;
static volatile uint8_t otaPourcent = 0;

// Utilisés UNIQUEMENT par la tâche réseau
static WiFiManager wm;
static WebServer   serveur(80);
static bool    portailActif = false;
static bool    serveurActif = false;
static bool    serveurPret  = false;
static uint8_t modeActuel   = 255;

// Mode Auto : le WiFi ne s'allume que pour le FOTA
static const uint32_t AUTO_PREMIER  = 30000;              // Après le démarrage
static const uint32_t AUTO_PERIODE  = 6UL * 3600 * 1000;  // Puis toutes les 6 h
static const uint32_t AUTO_REESSAI  = 30UL * 60 * 1000;   // Box injoignable : on réessaie plus tard
static const uint32_t AUTO_MIN      = 15000;              // Le temps de recaler l'heure (NTP)
static const uint32_t AUTO_MAX      = 120000;             // Jamais plus de 2 min allumé pour rien
static bool     autoAllume   = false;
static uint32_t autoProchain = 0, autoDebut = 0;
static volatile bool reveilDemande = false;

// File de demandes de mode (UI → tâche réseau)
static QueueHandle_t fileModes = nullptr;

// ---------- Côté tâche réseau ----------
static void arreterServices() {
  if (portailActif) { wm.stopConfigPortal(); portailActif = false; }
  if (serveurActif) { serveur.stop();        serveurActif = false; }
}

// Prépare le serveur web une seule fois : page SilkyOS, API, et OTA
static void preparerServeur() {
  if (serveurPret) return;

  webInit(serveur);                 // "/" et "/api/..."
  ElegantOTA.begin(&serveur);       // "/update"

  // Ces callbacks tournent dans la tâche réseau : ils ne touchent PAS à LVGL
  ElegantOTA.onStart([]() {
    otaPourcent = 0;
    otaEtat = OTA_EN_COURS;
  });

  ElegantOTA.onProgress([](size_t recu, size_t) {
    // Vraie taille annoncée par le navigateur (en-tête Content-Length)
    uint32_t total = serveur.clientContentLength();
    if (total == 0) total = ESP.getSketchSize();
    uint32_t p = total ? (uint64_t)recu * 100 / total : 0;
    otaPourcent = p > 99 ? 99 : p;       // 100 % seulement quand c'est vraiment fini
  });

  ElegantOTA.onEnd([](bool succes) {
    if (succes) rollbackArmer();      // Le prochain démarrage sera à l'essai
    otaPourcent = 100;
    otaEtat = succes ? OTA_REUSSI : OTA_ECHEC;
  });

  serveurPret = true;
}

static void appliquerMode(uint8_t mode) {
  if (mode == modeActuel && etat != ETAT_ECHEC) return;   // Déjà dans ce mode
  modeActuel = mode;
  arreterServices();

  switch (mode) {
    case ATS_WIFI_AUTO:
      WiFi.disconnect(true);
      WiFi.mode(WIFI_MODE_NULL);
      etat = ETAT_OFF;
      autoAllume = false;
      autoProchain = millis() + AUTO_PREMIER;
      Serial.println("[WiFi] Auto : allume seulement pour les mises a jour");
      break;

    case ATS_WIFI_OFF:
      WiFi.disconnect(true);
      WiFi.mode(WIFI_MODE_NULL);
      etat = ETAT_OFF;
      Serial.println("[WiFi] Desactive");
      break;

    case ATS_WIFI_AP:
      WiFi.mode(WIFI_AP_STA);
      WiFi.setTxPower(WIFI_POWER_11dBm);
      wm.setConfigPortalBlocking(false);
      wm.startConfigPortal("SilkyOS-Setup");
      portailActif = true;
      etat = ETAT_PORTAIL;
      Serial.println("[WiFi] Portail : connecte-toi a SilkyOS-Setup");
      break;

    case ATS_WIFI_STA:
      etat = ETAT_CONNEXION;
      WiFi.mode(WIFI_STA);
      wm.setEnableConfigPortal(false);
      wm.setConnectTimeout(10);                // Abandon après 10 s

      if (wm.autoConnect()) {                  // Bloquant... mais seulement pour CETTE tâche
        WiFi.setTxPower(WIFI_POWER_11dBm);     // Moins de puissance = pics de courant plus faibles
        preparerServeur();
        clockDemarrerSynchro();                // Heure NTP dès qu'on a internet
        serveur.begin();
        serveurActif = true;
        etat = ETAT_CONNECTE;
        Serial.printf("[WiFi] Connecte a %s (%s)\n",
                      WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
        Serial.printf("[Web] http://%s\n", WiFi.localIP().toString().c_str());
      } else {
        etat = ETAT_ECHEC;
        Serial.println("[WiFi] Echec de connexion");
      }
      break;
  }
}

static void eteindreAuto(uint32_t dans) {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_MODE_NULL);
  etat = ETAT_OFF;
  autoAllume = false;
  autoProchain = millis() + dans;
}

static void gererAuto() {
  uint32_t t = millis();
  if (!autoAllume) {
    if (!reveilDemande && (int32_t)(t - autoProchain) < 0) return;
    reveilDemande = false;
    etat = ETAT_CONNEXION;
    WiFi.mode(WIFI_STA);
    wm.setEnableConfigPortal(false);
    wm.setConnectTimeout(10);
    if (!wm.autoConnect()) {
      Serial.println("[WiFi] Auto : box injoignable");
      eteindreAuto(AUTO_REESSAI);
      return;
    }
    WiFi.setTxPower(WIFI_POWER_11dBm);
    clockDemarrerSynchro();
    fotaVerifierMaintenant();
    etat = ETAT_CONNECTE;
    autoAllume = true;
    autoDebut = t;
    Serial.println("[WiFi] Auto : allume pour la mise a jour");
    return;
  }
  if (reveilDemande) { reveilDemande = false; autoDebut = t; }   // Encore besoin : on prolonge
  FotaEtat f = fotaEtat();
  bool fini = f != FOTA_JAMAIS && f != FOTA_VERIFICATION && !fotaInstallationDemandee();
  if ((fini && t - autoDebut > AUTO_MIN) || t - autoDebut > AUTO_MAX || !netIsConnected()) {
    Serial.println("[WiFi] Auto : eteint");
    eteindreAuto(AUTO_PERIODE);
  }
}

static void tacheReseau(void *) {
  for (;;) {
    uint8_t mode;
    // Attend une demande au plus 10 ms (ça sert aussi de pause), puis fait tourner les services
    if (xQueueReceive(fileModes, &mode, pdMS_TO_TICKS(10)) == pdTRUE) {
      appliquerMode(mode);
    }
    if (modeActuel == ATS_WIFI_AUTO) gererAuto();
    if (portailActif) wm.process();
    if (serveurActif) { serveur.handleClient(); ElegantOTA.loop(); }
    // Météo : en mode Auto, c'est le téléphone qui l'envoie
    if (etat == ETAT_CONNECTE && modeActuel != ATS_WIFI_AUTO) meteoTache();
    if (etat == ETAT_CONNECTE) fotaTache();       // Vérifie s'il existe un firmware plus récent

    // Diagnostic : plus petite marge de pile jamais atteinte par cette tâche
    // (sous ESP-IDF, uxTaskGetStackHighWaterMark renvoie directement des octets)
    static uint32_t dernierLog = 0;
    if (millis() - dernierLog > 10000) {
      dernierLog = millis();
      Serial.printf("[Reseau] pile libre min : %u octets\n",
                    (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    }
  }
}

// Bluetooth : sa propre tâche, pour ne jamais attendre le WiFi (connexion à la box : jusqu'à 10 s)
static void tacheBluetooth(void *) {
  for (;;) {
    btTache();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------- API (appelée depuis l'interface) ----------
void netInit() {
  if (xTaskCreatePinnedToCore(tacheBluetooth, "bluetooth", 12288, nullptr, 1, nullptr, 0) != pdPASS)
    Serial.println("[KO] Tache Bluetooth non creee !");
  fileModes = xQueueCreate(1, sizeof(uint8_t));

  BaseType_t ok = xTaskCreatePinnedToCore(
      tacheReseau, "reseau",
      20480,          // Pile : WiFiManager, réception OTA et HTTPS (TLS) sont gourmands
      nullptr,
      1,              // Priorité
      nullptr,
      0);             // Cœur 0 : l'UI garde le cœur 1

  if (ok != pdPASS) Serial.println("[KO] Tache reseau non creee !");

  netApply(reglages.modeWifi);
}

void netApply(uint8_t mode) {
  // File de taille 1 : une nouvelle demande remplace celle pas encore traitée
  if (fileModes) xQueueOverwrite(fileModes, &mode);
}

void netReveiller() { reveilDemande = true; }

bool netIsConnected() {
  return WiFi.status() == WL_CONNECTED;
}

String netGetIP() {
  if (etat == ETAT_PORTAIL) return WiFi.softAPIP().toString();
  if (netIsConnected())     return WiFi.localIP().toString();
  return "-";
}

String netGetSSID() {
  if (etat == ETAT_PORTAIL) return "SilkyOS-Setup";
  if (netIsConnected())     return WiFi.SSID();
  return "-";
}

const char *netGetStatusText() {
  switch (etat) {
    case ETAT_PORTAIL:   return T("Portail actif", "Setup portal on");
    case ETAT_CONNEXION: return T("Connexion…", "Connecting…");
    case ETAT_CONNECTE:  return netIsConnected() ? T("Connecté", "Connected") : T("Déconnecté", "Disconnected");
    case ETAT_ECHEC:     return T("Échec", "Failed");
    default:             return T("Désactivé", "Off");
  }
}

// ---------- État de l'OTA ----------
uint8_t netOtaEtat()      { return otaEtat; }
uint8_t netOtaPourcent()  { return otaPourcent; }
void    netOtaAcquitter() { otaEtat = OTA_AUCUN; }
void netOtaSignaler(uint8_t e, uint8_t p) { otaPourcent = p; otaEtat = e; }
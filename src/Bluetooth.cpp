#include <Arduino.h>
#include <NimBLEDevice.h>
#include <ArduinoJson.h>
#include <sys/time.h>
#include <string>
#include "Battery.h"
#include "Bluetooth.h"
#include "Config.h"
#include "Meteo.h"
#include "PsramAlloc.h"

// Service "Nordic UART" : la liaison série Bluetooth qu'utilise Gadgetbridge avec les Bangle.js
static const char *UUID_UART = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
static const char *UUID_RX   = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";   // Téléphone → SilkyOS
static const char *UUID_TX   = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";   // SilkyOS → téléphone

// Gadgetbridge reconnaît les montres Bangle.js à leur nom : on se présente comme l'une d'elles
static const char *NOM_BLE = "Bangle.js SilkyOS";

static const size_t   TAILLE_MAX_LIGNE = 8192;             // Protection contre un message sans fin
static const uint32_t PERIODE_STATUT   = 5UL * 60 * 1000;  // Batterie envoyée toutes les 5 min
static const uint32_t DELAI_ACCUEIL    = 2000;             // Le temps que le téléphone s'abonne

static NimBLECharacteristic *caracTx = nullptr;
static QueueHandle_t fileLignes      = nullptr;            // Lignes reçues, en attente de décodage
static volatile bool     connecte        = false;
static volatile bool     abonne          = false;          // Le téléphone écoute nos notifications
static volatile bool     accueilAFaire   = false;
static volatile uint32_t momentConnexion = 0;
static volatile uint16_t mtu             = 23;             // Taille max d'un paquet (négociée)

// ================= Tâche Bluetooth : callbacks courts, jamais de gros travail ici =================
class CallbacksServeur : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, NimBLEConnInfo &info) override {
    connecte        = true;
    abonne          = false;
    mtu             = info.getMTU();
    momentConnexion = millis();
    Serial.println("[BT] Telephone connecte");
  }

  void onMTUChange(uint16_t nouveau, NimBLEConnInfo &) override {
    mtu = nouveau;
    Serial.printf("[BT] MTU negocie : %u octets\n", nouveau);
  }

  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int raison) override {
    connecte = false;
    abonne   = false;
    Serial.printf("[BT] Telephone deconnecte (%d)\n", raison);
    NimBLEDevice::startAdvertising();          // On redevient visible tout de suite
  }
};

class CallbacksRx : public NimBLECharacteristicCallbacks {
  std::string tampon;                          // Les messages arrivent en morceaux : on les recolle

  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    NimBLEAttValue v = c->getValue();
    Serial.printf("[BT] Ecriture brute : %u octets (tampon %u)\n",
                  (unsigned)v.length(), (unsigned)tampon.size());   // Diagnostic : tout ce qui arrive
    tampon.append(v.c_str(), v.length());

    // Une ligne complète = un message : on la copie en PSRAM et on la confie à la tâche réseau
    size_t fin;
    while ((fin = tampon.find('\n')) != std::string::npos) {
      std::string ligne = tampon.substr(0, fin);
      tampon.erase(0, fin + 1);
      if (!ligne.empty() && ligne[0] == '\x10') ligne.erase(0, 1);   // Préfixe "\x10" de Gadgetbridge
      if (ligne.empty()) continue;

      char *copie = (char *)heap_caps_malloc(ligne.size() + 1, MALLOC_CAP_SPIRAM);
      if (!copie) continue;
      memcpy(copie, ligne.c_str(), ligne.size() + 1);
      if (xQueueSend(fileLignes, &copie, 0) != pdTRUE) heap_caps_free(copie);   // File pleine
    }
    if (tampon.size() > TAILLE_MAX_LIGNE) tampon.clear();
  }
};

// Le téléphone s'abonne à nos notifications : c'est seulement là qu'il peut nous lire.
// Envoyer avant = des bouts de messages perdus ("Malformed JSON" dans Gadgetbridge)
class CallbacksTx : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t valeur) override {
    abonne = (valeur != 0);
    if (abonne) {
      momentConnexion = millis();              // L'accueil part DELAI_ACCUEIL après l'abonnement
      accueilAFaire   = true;
    }
    Serial.printf("[BT] Notifications %s\n", abonne ? "activees" : "desactivees");
  }
};

// ================= Envoi vers le téléphone =================
static void envoyer(const char *json) {
  if (!connecte || !abonne || !caracTx) return;
  char ligne[256];
  int n = snprintf(ligne, sizeof(ligne), "%s\n", json);
  if (n >= (int)sizeof(ligne)) n = sizeof(ligne) - 1;

  // Par paquets de la taille négociée (MTU - 3 octets d'en-tête), au moins 20 octets
  int morceau = (mtu > 23) ? mtu - 3 : 20;

  for (int i = 0; i < n; i += morceau) {
    int taille = (n - i < morceau) ? n - i : morceau;

    // Si la pile Bluetooth est saturée, on réessaie un peu : un paquet perdu casse tout le message
    bool ok = false;
    for (int essai = 0; essai < 10 && !ok; essai++) {
      ok = caracTx->notify((const uint8_t *)ligne + i, taille);
      if (!ok) delay(10);
    }
    if (!ok) {
      Serial.println("[BT] Envoi abandonne (pile saturee)");
      return;
    }
    delay(5);
  }
}

static void envoyerStatut() {
  int mv = (int)(batteryVolts() * 1000);
  char json[96];
  snprintf(json, sizeof(json), "{\"t\":\"status\",\"bat\":%d,\"volt\":%d.%02d,\"chg\":%d}",
           batteryPercent(), mv / 1000, (mv % 1000) / 10, batteryOnUsb() ? 1 : 0);
  envoyer(json);
}

// ================= Décodage (tâche réseau) =================
// Les codes météo de Gadgetbridge sont ceux d'OpenWeatherMap : on les traduit en codes WMO,
// ceux qu'utilisent déjà Open-Meteo, l'app Météo et l'AOD
static uint8_t owmVersWmo(int c) {
  if (c >= 200 && c < 300) return 95;          // Orage
  if (c >= 300 && c < 400) return 51;          // Bruine
  if (c == 511)            return 66;          // Pluie verglaçante
  if (c >= 520 && c < 600) return 80;          // Averses
  if (c >= 500 && c < 600) return 61;          // Pluie
  if (c >= 620 && c < 700) return 85;          // Averses de neige
  if (c >= 600 && c < 700) return 71;          // Neige
  if (c >= 700 && c < 800) return 45;          // Brouillard, brume
  if (c == 800)            return 0;           // Ciel dégagé
  if (c == 801)            return 1;           // Peu nuageux
  if (c == 802)            return 2;
  return 3;                                    // 803, 804 : couvert
}

// Gadgetbridge envoie les températures en kelvins
static int16_t versCelsius(float t) { return lroundf(t > 150 ? t - 273.15f : t); }

// Nos polices n'ont pas d'accents : "Pont-à-Mousson" devient "Pont-a-Mousson"
static void sansAccents(char *dest, const char *src, size_t taille) {
  static const char MAJ[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs";   // Lettres Unicode 0xC0 à 0xDF
  static const char MIN[] = "aaaaaaaceeeeiiiidnooooo/ouuuuypy";   // Lettres Unicode 0xE0 à 0xFF
  size_t n = 0;
  while (*src && n < taille - 1) {
    uint8_t c = (uint8_t)*src++;
    if (c == 0xC3 && *src) {                   // En UTF-8, les lettres accentuées commencent par 0xC3
      uint8_t s = (uint8_t)*src++;
      if (s >= 0x80 && s <= 0x9F)      dest[n++] = MAJ[s - 0x80];
      else if (s >= 0xA0 && s <= 0xBF) dest[n++] = MIN[s - 0xA0];
    } else if (c < 0x80) {
      dest[n++] = c;                           // Caractère ASCII normal
    }
  }
  dest[n] = '\0';
}

static void traiterMeteo(JsonDocument &doc) {
  // Sans température, le message ne sert à rien : on ne remplace pas une météo valable par du vide
  if (doc["temp"].isNull()) {
    Serial.println("[BT] Meteo recue sans temperature : ignoree");
    return;
  }

  char ville[32];
  sansAccents(ville, doc["loc"] | "", sizeof(ville));

  int16_t temp = versCelsius(doc["temp"] | 273.15f);
  int16_t lo   = versCelsius(doc["lo"]   | 273.15f);
  int16_t hi   = versCelsius(doc["hi"]   | 273.15f);
  uint8_t hum  = doc["hum"] | 0;
  int16_t vent = lroundf(doc["wind"] | 0.0f);
  int     owm  = doc["code"] | 800;
  uint8_t wmo  = owmVersWmo(owm);
  uint8_t pluie = doc["rain"] | 0;             // Risque de pluie, %
  uint8_t uv    = lroundf(doc["uv"] | 0.0f);

  Serial.printf("[BT] Meteo : %s, %d C (min %d, max %d), hum %u %%, vent %d km/h, pluie %u %%, UV %u, "
                "code OWM %d -> WMO %u\n", ville, temp, lo, hi, hum, vent, pluie, uv, owm, wmo);

  meteoDepuisTelephone(ville, temp, lo, hi, hum, vent, wmo, pluie, uv);
}

// Gadgetbridge écrit du JSON "à la JavaScript" : "\xe0" pour "à", "\v", "\0"...
// Le JSON ne connaît pas ces formes (d'où "InvalidInput") : on les traduit en "\u00e0"..., que JSON
// comprend. ArduinoJson le décode ensuite en vrai "à" (UTF-8), puis sansAccents() en fait "a".
// Renvoie une copie en PSRAM, à libérer avec heap_caps_free().
static char *corrigerEchappements(const char *src) {
  // Chaque échappement grossit d'au plus 4 caractères ("\v" -> "\u000b") : on prévoit large
  size_t nbEchap = 0, longueur = 0;
  for (const char *p = src; *p; p++, longueur++) {
    if (*p == '\\') nbEchap++;
  }

  char *dest = (char *)heap_caps_malloc(longueur + 4 * nbEchap + 1, MALLOC_CAP_SPIRAM);
  if (!dest) return nullptr;

  char *d = dest;
  while (*src) {
    if (src[0] == '\\' && src[1] == 'x' && isxdigit((uint8_t)src[2]) && isxdigit((uint8_t)src[3])) {
      memcpy(d, "\\u00", 4);                   // "\xe0" -> "\u00e0"
      d[4] = src[2];
      d[5] = src[3];
      d   += 6;
      src += 4;
    } else if (src[0] == '\\' && src[1] == 'v') {
      memcpy(d, "\\u000b", 6);                 // "\v" (tabulation verticale) : inconnu du JSON
      d   += 6;
      src += 2;
    } else if (src[0] == '\\' && src[1] >= '0' && src[1] <= '7') {
      // "\0" à "\7" et "\20" : codes octaux à la JavaScript, inconnus du JSON
      int valeur = src[1] - '0';
      src += 2;
      if (*src >= '0' && *src <= '7') valeur = valeur * 8 + (*src++ - '0');
      snprintf(d, 7, "\\u%04x", valeur);
      d += 6;
    } else if (src[0] == '\\' && src[1]) {
      *d++ = *src++;                           // Autre échappement ("\n", "\"", "\\") : recopié tel quel,
      *d++ = *src++;                           // en entier, pour ne pas confondre "\\x" avec "\x"
    } else {
      *d++ = *src++;
    }
  }
  *d = '\0';
  return dest;
}

static void traiterLigne(char *ligne) {
  // Diagnostic : le début de chaque message reçu (les longs messages sont coupés)
  Serial.printf("[BT] Recu (%u octets) : %.160s\n", (unsigned)strlen(ligne), ligne);

  // 1. L'heure : "setTime(1727712345);E.setTimeZone(2);..."
  char *p = strstr(ligne, "setTime(");
  if (p) {
    double secondes = strtod(p + 8, nullptr);
    if (secondes > 1700000000) {               // Une vraie date, pas un message corrompu
      struct timeval tv = { (time_t)secondes, 0 };
      settimeofday(&tv, nullptr);
      Serial.println("[BT] Heure recue du telephone");
    }
  }
  char *tz = strstr(ligne, "E.setTimeZone(");
  if (tz) Serial.printf("[BT] Fuseau du telephone : UTC%+.1f\n", strtod(tz + 14, nullptr));

  // 2. Les messages JSON : "GB({...})"
  p = strstr(ligne, "GB(");
  if (!p) return;
  char *debut = p + 3;
  char *fin = strrchr(debut, ')');
  if (!fin) return;
  *fin = '\0';

  char *json = corrigerEchappements(debut);
  if (!json) return;

  JsonDocument doc(allocPsram());
  DeserializationError err = deserializeJson(doc, (const char *)json);
  heap_caps_free(json);                        // ArduinoJson a recopié ce dont il a besoin
  if (err) {
    Serial.printf("[BT] Message JSON invalide (%s)\n", err.c_str());
    return;
  }

  const char *type = doc["t"] | "";
  if (strcmp(type, "weather") == 0) traiterMeteo(doc);
  else Serial.printf("[BT] Message \"%s\" (pas encore gere)\n", type);
}

// ================= API =================
void btInit() {
  fileLignes = xQueueCreate(8, sizeof(char *));

  NimBLEDevice::init(NOM_BLE);
  NimBLEDevice::setMTU(247);                   // On propose de gros paquets : moins de découpage
  NimBLEServer *serveur = NimBLEDevice::createServer();
  serveur->setCallbacks(new CallbacksServeur());

  NimBLEService *service = serveur->createService(UUID_UART);
  caracTx = service->createCharacteristic(UUID_TX, NIMBLE_PROPERTY::NOTIFY);
  caracTx->setCallbacks(new CallbacksTx());
  NimBLECharacteristic *caracRx =
      service->createCharacteristic(UUID_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  caracRx->setCallbacks(new CallbacksRx());
  service->start();

  // Le nom et l'identifiant du service ne tiennent pas ensemble dans une annonce (31 octets max) :
  // réponse de scan activée AVANT setName(), pour que le nom parte dans la réponse
  NimBLEAdvertising *annonce = NimBLEDevice::getAdvertising();
  annonce->enableScanResponse(true);
  annonce->setName(NOM_BLE);
  annonce->addServiceUUID(UUID_UART);
  annonce->start();

  Serial.printf("[BT] Visible sous le nom \"%s\"\n", NOM_BLE);
}

void btTache() {
  if (!fileLignes) return;

  char *ligne;
  while (xQueueReceive(fileLignes, &ligne, 0) == pdTRUE) {
    traiterLigne(ligne);
    heap_caps_free(ligne);
  }

  // Accueil du téléphone : notre version et notre batterie
  static uint32_t dernierStatut = 0;
  if (accueilAFaire && millis() - momentConnexion > DELAI_ACCUEIL) {
    accueilAFaire = false;
    char ver[64];
    snprintf(ver, sizeof(ver), "{\"t\":\"ver\",\"fw\":\"%s\",\"hw\":\"SilkyOS\"}", SILKY_VERSION);
    envoyer(ver);
    envoyerStatut();
    dernierStatut = millis();
  }

  if (connecte && abonne && millis() - dernierStatut > PERIODE_STATUT) {
    envoyerStatut();
    dernierStatut = millis();
  }
}

bool btConnecte() { return connecte; }
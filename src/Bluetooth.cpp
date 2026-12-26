#include <Arduino.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <ArduinoJson.h>
#include <sys/time.h>
#include <mbedtls/base64.h>
#include <string>
#include <Update.h>
#include <freertos/stream_buffer.h>
#include "Battery.h"
#include "Bluetooth.h"
#include "Theme.h"
#include "Ui.h"
#include "Config.h"
#include "Meteo.h"
#include "Musique.h"
#include "Network.h"
#include "PsramAlloc.h"
#include "Lvgl.h"
#include "Rollback.h"

// =====================================================================================
//  Protocole SilkyOS <-> app Compagnon
//
//  Un service à nous, deux caractéristiques. Chaque message est UNE ligne de JSON
//  terminée par '\n', découpée en paquets BLE si besoin (et recollée à l'arrivée).
//
//  Téléphone -> SilkyOS (écriture sur RX) :
//    {"t":"bonjour"}                          Demande l'état de SilkyOS (réponse "info")
//    {"t":"heure","ts":1766236800}            Heure UTC, en secondes depuis 1970
//    {"t":"theme","graine":16711680}          Couleur dominante du fond d'écran (0xRRGGBB) : thème « Téléphone »
//    {"t":"meteo","ville":"Paris","lat":48.85,"lon":2.35,
//     "temp":12,"hum":80,"vent":15,"code":3,"uv":2,
//     "j":[[min,max,code,pluie],[...],[...]],   Météo d'une ville : codes WMO, 3 jours,
//     "h0":20,"h":[[temp,code,pluie],...]}      et 24 h à partir de l'heure locale h0 (facultatif)
//    {"t":"ville+","ville":"Paris","lat":48.85,"lon":2.35}   Ajoute une ville (6 max)
//    {"t":"ville-","ville":"Paris"}           Retire une ville
//    {"t":"ville1","ville":"Paris"}           En fait la ville principale (AOD, 1re carte)
//    {"t":"notif","app":"..","titre":"..","texte":".."}      Notification du téléphone (bandeau)
//    {"t":"musique","present":1,"lecture":1,"vol":60,"pos":ms,"duree":ms,
//     "app":"..","titre":"..","artiste":".."}  Musique du téléphone (present 0 : plus rien)
//    {"t":"pochette","n":3,"i":0,"d":"<base64>"}  Pochette (JPEG 88 px) en n morceaux ; n 0 : aucune
//    {"t":"icone","app":"..","n":3,"i":0,"d":".."} Icône d'une app (32 px, RGB565 brut), avant sa notif
//    {"t":"capture"}                          Demande une capture de l'écran (réponse "ecran")
//    {"t":"ota","taille":2315408,"md5":"<32 hex>"}  Mise à jour par Bluetooth : Silky répond "ota" pret,
//                                             puis le firmware brut arrive sur la caractéristique OTA
//                                             (écritures sans réponse, dans l'ordre)
//  Après une modification des villes, SilkyOS renvoie "info" (la liste à jour).
//
//  SilkyOS -> téléphone (notifications sur TX) :
//    {"t":"info","fw":"0.3","build":3,"bat":87,"chg":0,
//     "villes":[["Paris",48.85,2.35],...]}    Réponse à "bonjour", puis toutes les 5 min
//    {"t":"cmd","c":"lecture"}                Télécommande : lecture, suivant, precedent, vol+, vol-
//    {"t":"cmd","c":"synchro"}                Demande une synchro (heure, météo) : bouton Actualiser,
//                                             ou météo de plus de 30 min sans WiFi
//    {"t":"ecran","w":170,"h":320,"n":71,"i":0,"d":"<base64>"}
//                                             Capture de l'écran (RGB565 petit-boutiste) en n morceaux
//    {"t":"ota","pret":1}                     Prêt à recevoir le firmware
//    {"t":"ota","recu":16384}                 Octets écrits en flash (tous les 8 Ko) : le téléphone
//                                             n'a jamais plus de 32 Ko d'avance
//    {"t":"ota","fin":1}                      Firmware vérifié (MD5) et installé : Silky redémarre
//    {"t":"ota","err":".."}                   Échec : l'ancien firmware reste en place
// =====================================================================================

static const char *UUID_SERVICE = "C376A333-7D4F-4A0B-B71C-5C2C3BE779AD";
static const char *UUID_RX      = "DAA9C59C-9171-49A3-B25B-0AEE044B351C";   // Téléphone → SilkyOS
static const char *UUID_TX      = "FB68D424-9B93-434E-9331-C0D9072FE72F";   // SilkyOS → téléphone
static const char *UUID_OTA     = "5B1F0A7E-3C2D-4E8B-9A61-7D0C2B4F8E13";   // Firmware, octets bruts

static const char *NOM_BLE = "SilkyOS";

static const size_t   TAILLE_MAX_LIGNE = 4096;             // Protection contre un message sans fin
static const uint32_t PERIODE_INFO     = 5UL * 60 * 1000;  // État renvoyé toutes les 5 min

static NimBLECharacteristic *caracTx = nullptr;
static QueueHandle_t fileLignes      = nullptr;            // Lignes reçues, en attente de décodage
static volatile bool     connecte    = false;
static volatile bool     abonne      = false;              // Le téléphone écoute nos notifications
static volatile uint16_t mtu         = 23;                 // Taille max d'un paquet (négociée)
static volatile uint32_t derniereInfo = 0;
static volatile bool     synchroDemandee = false;
static volatile bool     captureDemandee = false;      // Le téléphone veut l'écran
static uint16_t *volatile captureImage = nullptr;      // Prise par la boucle LVGL, envoyée par btTache
static int32_t           captureW = 0, captureH = 0;
static const uint32_t    METEO_PERIMEE  = 30UL * 60 * 1000;   // Au-delà, on demande au téléphone
static const uint32_t    ECART_DEMANDES = 15UL * 60 * 1000;   // Pas plus souvent, sans réponse

// Mode association : ouvert depuis Réglages > Bluetooth, fermé après 60 s
static const uint32_t DUREE_ASSOCIATION = 60000;
static volatile uint32_t associationFin = 0;
static volatile bool     associationOuverte = false;
static volatile int32_t  codeAffiche = -1;
static volatile int8_t   resultatAssociation = 0;
static NimBLEServer     *serveurBle = nullptr;
static const uint16_t    AUCUNE = 0xFFFF;
// Connexions authentifiées : le téléphone, et parfois le PC (mise à jour par Bluetooth)
static const uint8_t     NB_POIGNEES = 3;
static volatile uint16_t poigneesOk[NB_POIGNEES] = { AUCUNE, AUCUNE, AUCUNE };
static bool poigneeAjouter(uint16_t h) {
  for (auto &p : poigneesOk) if (p == h) return true;
  for (auto &p : poigneesOk) if (p == AUCUNE) { p = h; return true; }
  return false;
}
static bool poigneeRetirer(uint16_t h) {          // Vrai si c'était une connexion authentifiée
  for (auto &p : poigneesOk) if (p == h) { p = AUCUNE; return true; }
  return false;
}
static bool aucunePoignee() {
  for (auto p : poigneesOk) if (p != AUCUNE) return false;
  return true;
}
static volatile uint16_t demande   = AUCUNE;       // Un inconnu qui attend qu'on accepte
static volatile uint32_t demandeDebut = 0, refusFin = 0;
static NimBLEAddress     adresseDemande;

// Anti-spam : un appareil refusé (ou code faux, ou demande sans réponse) est ignoré un moment,
// 2 min, puis le double à chaque récidive (30 min max)
struct Refus { NimBLEAddress adresse; uint32_t fin; uint8_t fois; };
static const uint8_t NB_REFUS = 8;
static Refus refus[NB_REFUS];
static portMUX_TYPE verrouRefus = portMUX_INITIALIZER_UNLOCKED;

static void bannir(const NimBLEAddress &a) {
  portENTER_CRITICAL(&verrouRefus);
  uint8_t place = 0;
  for (uint8_t i = 0; i < NB_REFUS; i++) {
    if (refus[i].fois && refus[i].adresse == a) { place = i; break; }
    if (refus[i].fin < refus[place].fin) place = i;           // Sinon la plus ancienne
  }
  if (!(refus[place].adresse == a)) refus[place].fois = 0;
  refus[place].adresse = a;
  if (refus[place].fois < 4) refus[place].fois++;
  refus[place].fin = millis() + (120000UL << (refus[place].fois - 1));   // 2, 4, 8, 16 min...
  if (refus[place].fin - millis() > 1800000UL) refus[place].fin = millis() + 1800000UL;
  portEXIT_CRITICAL(&verrouRefus);
  Serial.printf("[BT] %s ignore pendant %lu s\n", a.toString().c_str(),
                (unsigned long)((refus[place].fin - millis()) / 1000));
}

static bool banni(const NimBLEAddress &a) {
  bool b = false;
  portENTER_CRITICAL(&verrouRefus);
  for (uint8_t i = 0; i < NB_REFUS; i++)
    if (refus[i].fois && refus[i].adresse == a && (int32_t)(millis() - refus[i].fin) < 0) b = true;
  portEXIT_CRITICAL(&verrouRefus);
  return b;
}

static bool associationActive() {
  if (associationOuverte && (int32_t)(millis() - associationFin) >= 0) associationOuverte = false;
  return associationOuverte;
}

// Musique du téléphone : écrite par la tâche réseau, lue par l'UI
static portMUX_TYPE verrouMusique = portMUX_INITIALIZER_UNLOCKED;
static EtatMusique  musique = {};
static QueueHandle_t fileCmd = nullptr;                    // Commandes de l'UI, envoyées par la tâche réseau

// Pochette : assemblée morceau par morceau (tâche réseau), puis recopiée pour l'UI
static uint8_t          *pochetteRecue = nullptr, *pochetteFinie = nullptr;   // PSRAM
static size_t            pochetteRecueTaille = 0, pochetteFinieTaille = 0;
static bool              pochetteRecueOk = false;
static uint32_t          pochetteVersion = 0;
static SemaphoreHandle_t verrouPochette = nullptr;

// Icônes des apps : les 12 dernières reçues, en PSRAM (perdues au redémarrage)
static const uint8_t NB_ICONES = 12;
struct IconeApp { char app[24]; uint32_t quand; };
static IconeApp  icones[NB_ICONES];
static uint8_t  *iconesPixels = nullptr;     // NB_ICONES x ICONE_OCTETS
static uint8_t  *iconeRecue   = nullptr;     // En cours d'assemblage
static size_t    iconeRecueTaille = 0;
static bool      iconeRecueOk = false;
static char      iconeRecueApp[24];

// Télécommande HID (comme les boutons d'un casque) : une fois SilkyOS associé dans les réglages
// Bluetooth du téléphone, Android envoie lecture/pause, suivant... au lecteur actif, quel qu'il soit
static NimBLEHIDDevice      *hid       = nullptr;
static NimBLECharacteristic *hidEntree = nullptr;
static volatile bool         hidPret   = false;            // Liaison chiffrée avec un téléphone associé

// Rapport "Consumer Control" : 5 touches, un bit chacune, dans l'ordre de MusiqueCmd
static const uint8_t CARTE_HID[] = {
  0x05, 0x0C,        // Usage Page (Consumer)
  0x09, 0x01,        // Usage (Consumer Control)
  0xA1, 0x01,        // Collection (Application)
  0x85, 0x01,        //   Report ID 1
  0x15, 0x00,        //   Logical Minimum 0
  0x25, 0x01,        //   Logical Maximum 1
  0x75, 0x01,        //   Report Size 1
  0x95, 0x05,        //   Report Count 5
  0x09, 0xCD,        //   Play/Pause
  0x09, 0xB5,        //   Scan Next Track
  0x09, 0xB6,        //   Scan Previous Track
  0x09, 0xE9,        //   Volume Increment
  0x09, 0xEA,        //   Volume Decrement
  0x81, 0x02,        //   Input (Data, Variable, Absolute)
  0x95, 0x03,        //   Report Count 3 (bourrage jusqu'à l'octet)
  0x81, 0x01,        //   Input (Constant)
  0xC0               // End Collection
};

// ================= Tâche Bluetooth : callbacks courts, jamais de gros travail ici =================
class CallbacksServeur : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, NimBLEConnInfo &info) override {
    mtu = info.getMTU();
    // Un inconnu, hors du mode association : il patiente, Silky demande si on l'accepte.
    // Un seul à la fois, et pas de nouvelle demande juste après un refus.
    if (!NimBLEDevice::isBonded(info.getIdAddress()) && !associationActive()) {
      if (demande == AUCUNE && (int32_t)(millis() - refusFin) >= 0 && !banni(info.getAddress())) {
        adresseDemande = info.getAddress();
        demande = info.getConnHandle();
        demandeDebut = millis();
        Serial.println("[BT] Appareil inconnu : demande d'association");
      } else {
        Serial.println("[BT] Appareil non associe : refuse");
        s->disconnect(info);
      }
      return;
    }
    if (aucunePoignee()) abonne = false;         // Un 2e appareil ne coupe pas l'écoute du premier
    Serial.println("[BT] Appareil associe connecte");
    // Associé : chiffrement silencieux. Nouveau : association avec le code affiché par Silky
    NimBLEDevice::startSecurity(info.getConnHandle());
  }

  uint32_t onPassKeyDisplay() override {
    uint32_t code = esp_random() % 1000000;
    codeAffiche = (int32_t)code;
    associationFin = millis() + DUREE_ASSOCIATION;   // Le temps de taper le code
    return code;
  }

  void onAuthenticationComplete(NimBLEConnInfo &info) override {
    bool ok = info.isEncrypted() && info.isAuthenticated();
    codeAffiche = -1;
    if (!ok) {
      // Code faux, ou ancienne association "sans code" : on l'oublie, il faudra s'associer
      hidPret = false;
      if (associationActive()) resultatAssociation = -1;
      if (!NimBLEDevice::isBonded(info.getIdAddress())) bannir(info.getAddress());   // Code faux
      NimBLEDevice::deleteBond(info.getIdAddress());
      Serial.println("[BT] Liaison non authentifiee : refusee");
      if (serveurBle) serveurBle->disconnect(info);
      return;
    }
    hidPret   = true;
    connecte  = true;                            // Seulement maintenant : on peut lui parler
    poigneeAjouter(info.getConnHandle());
    if (associationActive()) {
      resultatAssociation = 1;
      associationOuverte = false;                // Un téléphone à la fois
    }
    Serial.println("[BT] Liaison chiffree et authentifiee : telecommande active");
    // Toujours visible, même connecté : Android doit voir Silky pour en faire un appareil
    // compagnon (il relance alors l'app tuée). Les inconnus restent refusés (onConnect).
    NimBLEDevice::startAdvertising();
  }

  void onMTUChange(uint16_t nouveau, NimBLEConnInfo &) override {
    mtu = nouveau;
  }

  void onDisconnect(NimBLEServer *, NimBLEConnInfo &info, int raison) override {
    if (info.getConnHandle() == demande) demande = AUCUNE;
    if (!poigneeRetirer(info.getConnHandle())) { // Un inconnu refusé : rien à défaire
      NimBLEDevice::startAdvertising();
      return;
    }
    if (!aucunePoignee()) {                      // Le PC part, le téléphone reste (ou l'inverse)
      Serial.printf("[BT] Un appareil deconnecte (%d), un autre reste\n", raison);
      NimBLEDevice::startAdvertising();
      return;
    }
    connecte = false;
    abonne   = false;
    hidPret  = false;
    portENTER_CRITICAL(&verrouMusique);
    musique.present = false;
    portEXIT_CRITICAL(&verrouMusique);
    Serial.printf("[BT] Telephone deconnecte (%d)\n", raison);
    NimBLEDevice::startAdvertising();          // On redevient visible tout de suite
  }
};

class CallbacksRx : public NimBLECharacteristicCallbacks {
  std::string tampon;                          // Les messages arrivent en morceaux : on les recolle

  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    NimBLEAttValue v = c->getValue();
    tampon.append(v.c_str(), v.length());

    // Une ligne complète = un message : on la copie en PSRAM et on la confie à la tâche réseau
    size_t fin;
    while ((fin = tampon.find('\n')) != std::string::npos) {
      std::string ligne = tampon.substr(0, fin);
      tampon.erase(0, fin + 1);
      if (ligne.empty()) continue;

      char *copie = (char *)heap_caps_malloc(ligne.size() + 1, MALLOC_CAP_SPIRAM);
      if (!copie) continue;
      memcpy(copie, ligne.c_str(), ligne.size() + 1);
      if (xQueueSend(fileLignes, &copie, 0) != pdTRUE) heap_caps_free(copie);   // File pleine
    }
    if (tampon.size() > TAILLE_MAX_LIGNE) tampon.clear();
  }
};

class CallbacksTx : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t valeur) override {
    abonne = (valeur != 0);
    derniereInfo = millis();                   // Le téléphone va dire "bonjour" : pas d'info en double
  }
};

// ================= Mise à jour par Bluetooth =================
// Les paquets arrivent dans la pile Bluetooth ; on les met de côté (64 Ko en PSRAM) et
// btTache les écrit en flash : jamais d'écriture flash dans le rappel Bluetooth.
static const size_t   TAILLE_FLUX_OTA = 64 * 1024;
static const uint32_t ECART_ACK_OTA   = 8 * 1024;
static StreamBufferHandle_t fluxOta = nullptr;
static StaticStreamBuffer_t fluxOtaStruct;
static volatile bool     otaActif = false;
static volatile bool     otaDebordement = false;
static uint32_t          otaTaille = 0, otaRecu = 0, otaAck = 0, otaDernier = 0;

class CallbacksOta : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    if (!otaActif) return;
    NimBLEAttValue v = c->getValue();
    if (xStreamBufferSend(fluxOta, v.data(), v.length(), 0) != v.length()) otaDebordement = true;
  }
};

// ================= Envoi vers le téléphone =================
static void envoyer(const String &json) {
  if (!connecte || !abonne || !caracTx) return;
  String ligne = json + "\n";
  int n = ligne.length();

  // Par paquets de la taille négociée (MTU - 3 octets d'en-tête), au moins 20 octets
  int morceau = (mtu > 23) ? mtu - 3 : 20;

  for (int i = 0; i < n; i += morceau) {
    int taille = (n - i < morceau) ? n - i : morceau;

    // Si la pile Bluetooth est saturée, on attend qu'elle se vide (2 s max) : un paquet perdu
    // casse tout le message (une capture d'écran en remplit vite les tampons)
    bool ok = false;
    for (int essai = 0; essai < 200 && !ok && connecte; essai++) {
      ok = caracTx->notify((const uint8_t *)ligne.c_str() + i, taille);
      if (!ok) delay(10);
    }
    if (!ok) {
      Serial.println("[BT] Envoi abandonne (pile saturee)");
      return;
    }
    delay(5);
  }
}

// L'état de SilkyOS, avec les villes que le téléphone doit télécharger pour nous
static void envoyerInfo() {
  JsonDocument doc(allocPsram());
  doc["t"]     = "info";
  doc["fw"]    = SILKY_VERSION;
  doc["build"] = SILKY_BUILD;
  doc["bat"]   = batteryPercent();
  doc["chg"]   = batteryOnUsb() ? 1 : 0;

  JsonArray villes = doc["villes"].to<JsonArray>();
  uint8_t n = meteoNbVilles();
  for (uint8_t i = 0; i < n; i++) {
    char nom[32];
    float lat, lon;
    if (!meteoCoordVille(i, nom, sizeof(nom), &lat, &lon)) continue;
    JsonArray v = villes.add<JsonArray>();
    v.add(nom);
    v.add(serialized(String(lat, 4)));
    v.add(serialized(String(lon, 4)));
  }

  String json;
  serializeJson(doc, json);
  envoyer(json);
  derniereInfo = millis();
}

// ================= Décodage (tâche réseau) =================
// Copie un texte UTF-8 en ne gardant que ce que nos polices savent dessiner (latin avec
// accents, guillemets, €…) et sans couper un caractère en deux. Le reste (emoji…) saute.
static bool dessinable(uint32_t c) {
  if (c == '\n' || (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0xFF)) return true;
  static const uint16_t EN_PLUS[] = { 0x152, 0x153, 0x178, 0x2013, 0x2014, 0x2018, 0x2019,
                                      0x201C, 0x201D, 0x2022, 0x2026, 0x20AC };
  for (uint16_t e : EN_PLUS) if (c == e) return true;
  return false;
}

static void sansAccents(char *dest, const char *src, size_t taille) {
  const uint8_t *p = (const uint8_t *)src;
  size_t n = 0;
  while (*p) {
    uint32_t c; int lg;
    if (*p < 0x80)                { c = *p;          lg = 1; }
    else if ((*p & 0xE0) == 0xC0) { c = *p & 0x1F;   lg = 2; }
    else if ((*p & 0xF0) == 0xE0) { c = *p & 0x0F;   lg = 3; }
    else if ((*p & 0xF8) == 0xF0) { c = *p & 0x07;   lg = 4; }
    else { p++; continue; }                     // Octet invalide
    int k = 1;
    for (; k < lg && (p[k] & 0xC0) == 0x80; k++) c = (c << 6) | (p[k] & 0x3F);
    if (k < lg) { p += k; continue; }           // Caractère tronqué
    if (dessinable(c)) {
      if (n + lg > taille - 1) break;
      memcpy(dest + n, p, lg);
      n += lg;
    }
    p += lg;
  }
  dest[n] = '\0';
}

static void traiterHeure(JsonDocument &doc) {
  double secondes = doc["ts"] | 0.0;
  if (secondes < 1700000000) return;           // Pas une vraie date
  struct timeval tv = { (time_t)secondes, 0 };
  settimeofday(&tv, nullptr);                  // Heure système en UTC, comme avec le NTP
  Serial.println("[BT] Heure recue du telephone");
}

static void traiterMeteo(JsonDocument &doc) {
  if (doc["temp"].isNull() || !doc["j"].is<JsonArray>()) {
    Serial.println("[BT] Meteo incomplete : ignoree");
    return;
  }

  Meteo m = {};
  sansAccents(m.ville, doc["ville"] | "", sizeof(m.ville));
  if (!m.ville[0]) return;

  m.temp     = doc["temp"] | 0;
  m.humidite = doc["hum"]  | 0;
  m.vent     = doc["vent"] | 0;
  m.code     = doc["code"] | 0;
  m.uv       = doc["uv"]   | 0;

  JsonArray jours = doc["j"];
  m.nbJours = min((size_t)3, jours.size());
  for (uint8_t i = 0; i < m.nbJours; i++) {
    JsonArray j = jours[i];
    m.tmin[i]      = j[0] | 0;
    m.tmax[i]      = j[1] | 0;
    m.codeJour[i]  = j[2] | 0;
    m.pluieJour[i] = j[3] | 0;
  }
  m.pluie = m.pluieJour[0];

  JsonArray heures = doc["h"];
  m.heure0   = doc["h0"] | 0;
  m.nbHeures = heures.isNull() ? 0 : min((size_t)METEO_HEURES, heures.size());
  for (uint8_t k = 0; k < m.nbHeures; k++) {
    JsonArray h = heures[k];
    m.tH[k]     = h[0] | 0;
    m.codeH[k]  = h[1] | 0;
    m.pluieH[k] = h[2] | 0;
  }

  meteoDepuisTelephone(m, doc["lat"] | 0.0f, doc["lon"] | 0.0f, !doc["lat"].isNull());
}

// Rang de la ville de ce nom dans la liste de SilkyOS, -1 si elle n'y est pas
static int8_t rangVille(const char *nom) {
  uint8_t n = meteoNbVilles();
  for (uint8_t i = 0; i < n; i++) {
    Meteo m;
    meteoGetVille(i, &m);                      // Le nom est rempli même sans données
    if (strcasecmp(m.ville, nom) == 0) return i;
  }
  return -1;
}

static void traiterVille(JsonDocument &doc, char action) {
  char nom[32];
  sansAccents(nom, doc["ville"] | "", sizeof(nom));
  if (!nom[0]) return;

  if (action == '+') {
    if (doc["lat"].isNull() || doc["lon"].isNull()) return;
    bool ok = meteoAjouterVille(nom, doc["lat"] | 0.0f, doc["lon"] | 0.0f);
    Serial.printf("[BT] Ville %s : %s\n", nom, ok ? "ajoutee" : "liste pleine");
  } else {
    int8_t i = rangVille(nom);
    if (i < 0) return;
    if (action == '-') meteoSupprimerVille(i);
    else               meteoMettreEnTete(i);
    Serial.printf("[BT] Ville %s : %s\n", nom, action == '-' ? "retiree" : "principale");
  }
  envoyerInfo();                               // Le téléphone voit tout de suite la liste à jour
}

static void traiterMusique(JsonDocument &doc) {
  EtatMusique m = {};
  m.present = (doc["present"] | 0) != 0;
  m.lecture = (doc["lecture"] | 0) != 0;
  m.vol     = constrain((int)(doc["vol"] | 0), 0, 100);
  m.pos     = doc["pos"] | 0u;
  m.duree   = doc["duree"] | 0u;
  m.recu    = millis();
  sansAccents(m.app,     doc["app"]     | "", sizeof(m.app));
  sansAccents(m.titre,   doc["titre"]   | "", sizeof(m.titre));
  sansAccents(m.artiste, doc["artiste"] | "", sizeof(m.artiste));
  portENTER_CRITICAL(&verrouMusique);
  musique = m;
  portEXIT_CRITICAL(&verrouMusique);
}

static void traiterPochette(JsonDocument &doc) {
  if (!pochetteRecue || !verrouPochette) return;
  int n = doc["n"] | 0, i = doc["i"] | 0;
  if (n <= 0) {                                // Ce morceau n'a pas de pochette
    xSemaphoreTake(verrouPochette, portMAX_DELAY);
    pochetteFinieTaille = 0;
    pochetteVersion++;
    xSemaphoreGive(verrouPochette);
    return;
  }
  if (i == 0) { pochetteRecueTaille = 0; pochetteRecueOk = true; }
  if (!pochetteRecueOk) return;                // Un morceau perdu : on attend la suivante

  const char *d = doc["d"] | "";
  size_t ecrit = 0;
  if (mbedtls_base64_decode(pochetteRecue + pochetteRecueTaille, MUSIQUE_POCHETTE_MAX - pochetteRecueTaille,
                            &ecrit, (const unsigned char *)d, strlen(d)) != 0) {
    pochetteRecueOk = false;
    return;
  }
  pochetteRecueTaille += ecrit;
  if (i == n - 1) {
    xSemaphoreTake(verrouPochette, portMAX_DELAY);
    memcpy(pochetteFinie, pochetteRecue, pochetteRecueTaille);
    pochetteFinieTaille = pochetteRecueTaille;
    pochetteVersion++;
    xSemaphoreGive(verrouPochette);
    pochetteRecueOk = false;
  }
}

static void traiterIcone(JsonDocument &doc) {
  if (!iconeRecue || !verrouPochette) return;
  int n = doc["n"] | 0, i = doc["i"] | 0;
  const char *app = doc["app"] | "";
  if (n <= 0 || !app[0]) return;
  if (i == 0) {
    iconeRecueTaille = 0;
    iconeRecueOk = true;
    strlcpy(iconeRecueApp, app, sizeof(iconeRecueApp));
  }
  if (!iconeRecueOk || strcmp(app, iconeRecueApp) != 0) { iconeRecueOk = false; return; }

  const char *d = doc["d"] | "";
  size_t ecrit = 0;
  if (mbedtls_base64_decode(iconeRecue + iconeRecueTaille, ICONE_OCTETS - iconeRecueTaille,
                            &ecrit, (const unsigned char *)d, strlen(d)) != 0) {
    iconeRecueOk = false;
    return;
  }
  iconeRecueTaille += ecrit;
  if (i < n - 1) return;
  iconeRecueOk = false;
  if (iconeRecueTaille != ICONE_OCTETS) return;

  // La place de cette app, sinon la plus ancienne
  xSemaphoreTake(verrouPochette, portMAX_DELAY);
  uint8_t place = 0;
  for (uint8_t k = 0; k < NB_ICONES; k++) {
    if (strcmp(icones[k].app, iconeRecueApp) == 0) { place = k; break; }
    if (icones[k].quand < icones[place].quand) place = k;
  }
  strlcpy(icones[place].app, iconeRecueApp, sizeof(icones[place].app));
  icones[place].quand = millis() | 1;
  memcpy(iconesPixels + place * ICONE_OCTETS, iconeRecue, ICONE_OCTETS);
  xSemaphoreGive(verrouPochette);
}

bool btIconeApp(const char *app, uint8_t *dest) {
  if (!iconesPixels || !verrouPochette || !app[0]) return false;
  bool ok = false;
  xSemaphoreTake(verrouPochette, portMAX_DELAY);
  for (uint8_t k = 0; k < NB_ICONES; k++) {
    if (icones[k].quand && strcmp(icones[k].app, app) == 0) {
      memcpy(dest, iconesPixels + k * ICONE_OCTETS, ICONE_OCTETS);
      ok = true;
      break;
    }
  }
  xSemaphoreGive(verrouPochette);
  return ok;
}

bool musiquePochette(uint32_t &version, uint8_t *dest, size_t max, size_t &taille) {
  if (!verrouPochette) return false;
  bool change = false;
  xSemaphoreTake(verrouPochette, portMAX_DELAY);
  if (pochetteVersion != version) {
    version = pochetteVersion;
    taille  = min(pochetteFinieTaille, max);
    memcpy(dest, pochetteFinie, taille);
    change  = true;
  }
  xSemaphoreGive(verrouPochette);
  return change;
}

uint32_t musiquePosition(const EtatMusique &e) {
  uint32_t p = e.pos + (e.lecture ? millis() - e.recu : 0);
  return (e.duree && p > e.duree) ? e.duree : p;
}

void musiqueEtat(EtatMusique &e) {
  portENTER_CRITICAL(&verrouMusique);
  e = musique;
  portEXIT_CRITICAL(&verrouMusique);
}

void musiqueCommande(MusiqueCmd c) {
  if (!fileCmd) return;
  xQueueSend(fileCmd, &c, 0);
  // Réponse immédiate à l'écran, le téléphone confirmera
  portENTER_CRITICAL(&verrouMusique);
  if (c == MUS_LECTURE) {                      // La position s'arrête (ou repart) d'ici
    musique.pos     = musiquePosition(musique);
    musique.recu    = millis();
    musique.lecture = !musique.lecture;
  }
  if (c == MUS_VOL_PLUS)  musique.vol = min(100, musique.vol + 7);
  if (c == MUS_VOL_MOINS) musique.vol = max(0, musique.vol - 7);
  portEXIT_CRITICAL(&verrouMusique);
}

static void otaErreur(const char *pourquoi) {
  Serial.printf("[OTA BT] Echec : %s\n", pourquoi);
  if (otaActif) Update.abort();
  otaActif = false;
  netOtaSignaler(OTA_ECHEC, 0);
  JsonDocument r;
  r["t"] = "ota";
  r["err"] = pourquoi;
  String s;
  serializeJson(r, s);
  envoyer(s);
}

static void traiterOta(JsonDocument &doc) {
  uint32_t taille = doc["taille"] | 0;
  const char *md5 = doc["md5"] | "";
  if (otaActif) { otaErreur("Déjà en cours"); return; }
  if (!taille || strlen(md5) != 32) { otaErreur("Demande invalide"); return; }
  if (!batteryOnUsb() && batteryPercent() < 15) { otaErreur("Batterie trop faible"); return; }
  if (!Update.begin(taille)) { otaErreur(Update.errorString()); return; }
  Update.setMD5(md5);
  if (!fluxOta) {
    uint8_t *mem = (uint8_t *)heap_caps_malloc(TAILLE_FLUX_OTA + 1, MALLOC_CAP_SPIRAM);
    if (!mem) { Update.abort(); otaErreur("Mémoire"); return; }
    fluxOta = xStreamBufferCreateStatic(TAILLE_FLUX_OTA, 1, mem, &fluxOtaStruct);
  }
  xStreamBufferReset(fluxOta);
  otaTaille = taille;
  otaRecu = otaAck = 0;
  otaDernier = millis();
  otaDebordement = false;
  otaActif = true;
  netOtaSignaler(OTA_EN_COURS, 0);
  Serial.printf("[OTA BT] Reception de %u octets\n", (unsigned)taille);
  envoyer("{\"t\":\"ota\",\"pret\":1}");
}

// Dans btTache : vide le tampon vers la flash, accuse réception, termine
static void otaTache() {
  if (!otaActif) return;
  if (!connecte)      { otaErreur("Téléphone déconnecté"); return; }
  if (otaDebordement) { otaErreur("Trop rapide (tampon plein)"); return; }
  static uint8_t bloc[4096];                       // En RAM interne : la flash n'écrit pas depuis la PSRAM
  for (int tour = 0; tour < 8 && otaRecu < otaTaille; tour++) {
    size_t voulu = min((uint32_t)sizeof(bloc), otaTaille - otaRecu);
    size_t n = xStreamBufferReceive(fluxOta, bloc, voulu, 0);
    if (!n) break;
    if (Update.write(bloc, n) != n) { otaErreur(Update.errorString()); return; }
    otaRecu += n;
    otaDernier = millis();
  }
  if (otaRecu - otaAck >= ECART_ACK_OTA || (otaRecu == otaTaille && otaAck != otaRecu)) {
    otaAck = otaRecu;
    netOtaSignaler(OTA_EN_COURS, min((uint64_t)99, (uint64_t)otaRecu * 100 / otaTaille));
    envoyer(String("{\"t\":\"ota\",\"recu\":") + otaRecu + "}");
  }
  if (otaRecu < otaTaille) {
    if (millis() - otaDernier > 15000) otaErreur("Plus rien reçu");
    return;
  }
  if (!Update.end()) { otaErreur(Update.errorString()); return; }   // MD5 vérifié ici
  otaActif = false;
  rollbackArmer();                                 // Le prochain démarrage sera à l'essai
  netOtaSignaler(OTA_REUSSI, 100);
  envoyer("{\"t\":\"ota\",\"fin\":1}");
  Serial.println("[OTA BT] Installation reussie, redemarrage...");
  delay(2500);                                     // Le temps de voir "Redémarrage…" et d'envoyer
  ESP.restart();
}

static void traiterLigne(char *ligne) {
  JsonDocument doc(allocPsram());
  DeserializationError err = deserializeJson(doc, (const char *)ligne);
  if (err) {
    Serial.printf("[BT] Message JSON invalide (%s) : %.80s\n", err.c_str(), ligne);
    return;
  }

  const char *type = doc["t"] | "";
  if      (strcmp(type, "bonjour") == 0) envoyerInfo();
  else if (strcmp(type, "heure")   == 0) traiterHeure(doc);
  else if (strcmp(type, "meteo")   == 0) traiterMeteo(doc);
  else if (strcmp(type, "ville+")  == 0) traiterVille(doc, '+');
  else if (strcmp(type, "ville-")  == 0) traiterVille(doc, '-');
  else if (strcmp(type, "ville1")  == 0) traiterVille(doc, '1');
  else if (strcmp(type, "musique") == 0) traiterMusique(doc);
  else if (strcmp(type, "pochette") == 0) traiterPochette(doc);
  else if (strcmp(type, "icone")   == 0) traiterIcone(doc);
  else if (strcmp(type, "notif")   == 0) uiNotifier(doc["app"] | "", doc["titre"] | "", doc["texte"] | "");
  else if (strcmp(type, "capture") == 0) captureDemandee = true;
  else if (strcmp(type, "theme")   == 0) themeGraineTelephone(doc["graine"] | 0x0A84FF);
  else if (strcmp(type, "ota")     == 0) traiterOta(doc);
  else Serial.printf("[BT] Message \"%s\" inconnu\n", type);
}

// ================= API =================
void btInit() {
  fileLignes = xQueueCreate(16, sizeof(char *));
  fileCmd    = xQueueCreate(8, sizeof(MusiqueCmd));
  pochetteRecue  = (uint8_t *)heap_caps_malloc(MUSIQUE_POCHETTE_MAX, MALLOC_CAP_SPIRAM);
  pochetteFinie  = (uint8_t *)heap_caps_malloc(MUSIQUE_POCHETTE_MAX, MALLOC_CAP_SPIRAM);
  verrouPochette = xSemaphoreCreateMutex();
  iconesPixels   = (uint8_t *)heap_caps_calloc(NB_ICONES, ICONE_OCTETS, MALLOC_CAP_SPIRAM);
  iconeRecue     = (uint8_t *)heap_caps_malloc(ICONE_OCTETS, MALLOC_CAP_SPIRAM);

  NimBLEDevice::init(NOM_BLE);
  NimBLEDevice::setMTU(247);                   // On propose de gros paquets : moins de découpage
  // Association mémorisée, protégée par un code que Silky affiche (contre l'espionnage),
  // en Secure Connections
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEServer *serveur = NimBLEDevice::createServer();
  serveurBle = serveur;
  serveur->setCallbacks(new CallbacksServeur());

  NimBLEService *service = serveur->createService(UUID_SERVICE);
  caracTx = service->createCharacteristic(UUID_TX, NIMBLE_PROPERTY::NOTIFY);
  caracTx->setCallbacks(new CallbacksTx());
  NimBLECharacteristic *caracRx =
      service->createCharacteristic(UUID_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR |
                                             NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  caracRx->setCallbacks(new CallbacksRx());
  NimBLECharacteristic *caracOta =
      service->createCharacteristic(UUID_OTA, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR |
                                              NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  caracOta->setCallbacks(new CallbacksOta());
  service->start();

  hid = new NimBLEHIDDevice(serveur);
  hid->setManufacturer("SilkyOS");
  hid->setPnp(0x02, 0x16C0, 0x05DF, 0x0100);
  hid->setHidInfo(0x00, 0x02);                 // Pas de pays, connectable
  hid->setReportMap((uint8_t *)CARTE_HID, sizeof(CARTE_HID));
  hidEntree = hid->getInputReport(1);
  hid->setBatteryLevel(batteryPercent());      // Android l'affiche dans ses réglages Bluetooth

  // Le nom et l'identifiant du service (128 bits) ne tiennent pas ensemble dans une annonce
  // (31 octets max) : réponse de scan activée AVANT setName(), pour que le nom parte dedans
  NimBLEAdvertising *annonce = NimBLEDevice::getAdvertising();
  annonce->enableScanResponse(true);
  annonce->setName(NOM_BLE);
  annonce->addServiceUUID(UUID_SERVICE);
  annonce->addServiceUUID(NimBLEUUID((uint16_t)0x1812));   // HID : le téléphone le propose à l'association
  annonce->setAppearance(0x0180);                           // Télécommande
  annonce->start();

  Serial.printf("[BT] Visible sous le nom \"%s\"\n", NOM_BLE);
}

void btAssociation(bool actif) {
  codeAffiche = -1;
  resultatAssociation = 0;
  associationFin = millis() + DUREE_ASSOCIATION;
  associationOuverte = actif;
}

uint32_t btAssociationRestant() {
  return associationActive() ? (associationFin - millis() + 999) / 1000 : 0;
}

int32_t btCodeAssociation()     { return codeAffiche; }
int8_t  btAssociationResultat() { return resultatAssociation; }
int     btNbAssocies()          { return NimBLEDevice::getNumBonds(); }

bool btDemandeAssociation() { return demande != AUCUNE; }

void btRepondreAssociation(bool accepter) {
  uint16_t h = demande;
  if (h == AUCUNE) return;
  if (accepter) {
    btAssociation(true);                         // Le code s'affichera quand le téléphone le demande
    NimBLEDevice::startSecurity(h);
  } else {
    refusFin = millis() + 3000;                  // Petit répit pour tout le monde
    bannir(adresseDemande);                      // Et lui, ignoré un bon moment
    if (serveurBle) serveurBle->disconnect(h);
  }
  demande = AUCUNE;
}

void btOublierTout() {
  NimBLEDevice::deleteAllBonds();
  if (serveurBle) for (uint16_t h : serveurBle->getPeerDevices()) serveurBle->disconnect(h);
}

static void envoyerCapture();

void btTache() {
  if (!fileLignes) return;

  // Demande d'association laissée sans réponse : on raccroche
  if (demande != AUCUNE && millis() - demandeDebut > 30000) {
    uint16_t h = demande;
    demande = AUCUNE;
    bannir(adresseDemande);
    if (serveurBle) serveurBle->disconnect(h);
  }

  char *ligne;
  while (xQueueReceive(fileLignes, &ligne, 0) == pdTRUE) {
    traiterLigne(ligne);
    heap_caps_free(ligne);
  }
  otaTache();

  static const char *const NOMS_CMD[] = { "lecture", "suivant", "precedent", "vol+", "vol-" };
  MusiqueCmd c;
  while (xQueueReceive(fileCmd, &c, 0) == pdTRUE) {
    // Le volume passe par l'app Compagnon quand elle est là (elle sait aussi régler un Chromecast)
    bool volume = (c == MUS_VOL_PLUS || c == MUS_VOL_MOINS);
    if (hidPret && hidEntree && !(volume && connecte && abonne)) {
      // Comme un bouton de casque : touche enfoncée, puis relâchée
      uint8_t touche = 1 << c;
      hidEntree->setValue(&touche, 1);
      hidEntree->notify();
      delay(30);
      touche = 0;
      hidEntree->setValue(&touche, 1);
      hidEntree->notify();
    } else if (connecte && abonne) {
      // Volume, ou pas encore associé : l'app Compagnon relaie la commande
      envoyer(String("{\"t\":\"cmd\",\"c\":\"") + NOMS_CMD[c] + "\"}");
    }
  }

  static uint32_t derniereBatterie = 0;
  if (hid && millis() - derniereBatterie > 60000) {
    derniereBatterie = millis();
    hid->setBatteryLevel(batteryPercent(), hidPret);
  }

  if (captureImage) envoyerCapture();

  // Connexion longue : on donne régulièrement des nouvelles (batterie, villes)
  if (connecte && abonne && millis() - derniereInfo > PERIODE_INFO) envoyerInfo();

  // Synchro demandée au téléphone : par le bouton, ou d'office quand la météo vieillit sans
  // WiFi (Android bride les tâches de fond de l'app : c'est Silky qui la relance)
  static uint32_t derniereDemande = 0;
  static bool     dejaDemande = false;
  if (connecte && abonne) {
    bool auto_ = !netIsConnected() && meteoPerimee() &&
                 (!dejaDemande || millis() - derniereDemande > ECART_DEMANDES);
    if (synchroDemandee || auto_) {
      synchroDemandee = false;
      dejaDemande = true;
      derniereDemande = millis();
      envoyer("{\"t\":\"cmd\",\"c\":\"synchro\"}");
    }
  }
}

void btDemanderSynchro() { synchroDemandee = true; }

// Boucle LVGL : la capture ne peut se faire que là (elle redessine l'écran)
void btCaptureMaj() {
  if (!captureDemandee || captureImage) return;
  captureDemandee = false;
  int32_t w, h;
  uint16_t *image = lvglCapturer(&w, &h);
  if (!image) return;
  captureW = w;
  captureH = h;
  captureImage = image;
}

// Tâche Bluetooth : l'image part en morceaux de base64, une ligne de JSON chacun
static void envoyerCapture() {
  uint16_t *image = captureImage;
  const size_t MORCEAU = 1536;                         // Octets bruts par ligne (2048 en base64)
  size_t total = (size_t)captureW * captureH * 2, n = (total + MORCEAU - 1) / MORCEAU;
  static char b64[2100];
  const uint8_t *octets = (const uint8_t *)image;
  for (size_t i = 0; i < n && connecte && abonne; i++) {
    size_t taille = min(MORCEAU, total - i * MORCEAU), ecrit = 0;
    mbedtls_base64_encode((unsigned char *)b64, sizeof(b64), &ecrit, octets + i * MORCEAU, taille);
    b64[ecrit] = 0;
    char tete[80];
    snprintf(tete, sizeof(tete), "{\"t\":\"ecran\",\"w\":%ld,\"h\":%ld,\"n\":%u,\"i\":%u,\"d\":\"",
             (long)captureW, (long)captureH, (unsigned)n, (unsigned)i);
    envoyer(String(tete) + b64 + "\"}");
  }
  captureImage = nullptr;
  heap_caps_free(image);
}

// Une ville sans données, ou mise à jour il y a plus de 30 min (sans ville : la position du
// téléphone, qu'il envoie comme une ville)
bool meteoPerimee() {
  uint8_t n = meteoNbVilles();
  if (n == 0) return true;
  for (uint8_t i = 0; i < n; i++) {
    Meteo m;
    if (!meteoGetVille(i, &m) || millis() - m.majMillis > METEO_PERIMEE) return true;
  }
  return false;
}

// Seule l'app Compagnon s'abonne à nos notifications : une autre app restée connectée
// (Gadgetbridge...) ne compte pas, elle n'apporte rien à SilkyOS
bool btConnecte() { return connecte && abonne; }

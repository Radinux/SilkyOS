#include "Langue.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "Meteo.h"
#include "Network.h"
#include "PsramAlloc.h"

static const uint32_t PERIODE_MAJ  = 30UL * 60 * 1000;      // Une mise à jour toutes les 30 min
static const uint32_t DELAI_ESSAI  = 60UL * 1000;           // Après un échec : nouvel essai 1 min plus tard

struct Ville {
  Meteo m;                    // Le nom de la ville est dans m.ville
  float lat, lon;
  bool  coord;                // Coordonnées connues : téléchargeable en WiFi
};

// Partagé entre la tâche réseau (qui écrit) et l'UI (qui lit) : protégé par un mutex
static Ville             villes[METEO_MAX_VILLES] = {};
static uint8_t           nbVilles = 0;
static SemaphoreHandle_t verrou   = nullptr;

// Utilisés uniquement dans la tâche réseau (page web, Bluetooth et téléchargement tournent dedans)
static volatile bool majDemandee     = false;   // Posé par l'UI, lu par la tâche réseau
static uint32_t      dernierEssai    = 0;
static uint32_t      derniereReussite = 0;
static bool          dejaEssaye      = false;
static bool          dejaReussi      = false;

static void verrouiller()   { xSemaphoreTake(verrou, portMAX_DELAY); }
static void deverrouiller() { xSemaphoreGive(verrou); }

// ---------- Sauvegarde en NVS ----------
static void sauver() {
  Preferences p;
  p.begin("meteo", false);
  p.clear();                                 // On réécrit toute la liste
  p.putUChar("n", nbVilles);
  for (uint8_t i = 0; i < nbVilles; i++) {
    char cle[4];
    snprintf(cle, sizeof(cle), "v%u", i);  p.putString(cle, villes[i].m.ville);
    snprintf(cle, sizeof(cle), "a%u", i);  p.putFloat(cle, villes[i].lat);
    snprintf(cle, sizeof(cle), "o%u", i);  p.putFloat(cle, villes[i].lon);
    snprintf(cle, sizeof(cle), "c%u", i);  p.putBool(cle, villes[i].coord);
  }
  p.end();
}

// ---------- Initialisation ----------
void meteoInit() {
  verrou = xSemaphoreCreateMutex();

  Preferences p;
  p.begin("meteo", true);                    // Espace NVS propre à la météo, en lecture seule
  uint8_t n = p.getUChar("n", 255);

  if (n == 255) {
    // Ancien format (une seule ville) : on le reprend comme 1re ville de la liste
    if (p.getBool("ok", false)) {
      p.getString("ville", villes[0].m.ville, sizeof(villes[0].m.ville));
      villes[0].lat   = p.getFloat("lat", 0);
      villes[0].lon   = p.getFloat("lon", 0);
      villes[0].coord = true;
      nbVilles = 1;
    }
    p.end();
    if (nbVilles) sauver();                  // Passage au nouveau format
    return;
  }

  nbVilles = min(n, METEO_MAX_VILLES);
  for (uint8_t i = 0; i < nbVilles; i++) {
    char cle[4];
    snprintf(cle, sizeof(cle), "v%u", i);  p.getString(cle, villes[i].m.ville, sizeof(villes[i].m.ville));
    snprintf(cle, sizeof(cle), "a%u", i);  villes[i].lat   = p.getFloat(cle, 0);
    snprintf(cle, sizeof(cle), "o%u", i);  villes[i].lon   = p.getFloat(cle, 0);
    snprintf(cle, sizeof(cle), "c%u", i);  villes[i].coord = p.getBool(cle, false);
  }
  p.end();
}

// ---------- Lecture protégée ----------
bool meteoGetVille(uint8_t i, Meteo *copie) {
  verrouiller();
  if (i < nbVilles) *copie = villes[i].m;
  else              *copie = {};
  deverrouiller();
  return copie->valide;
}

bool meteoGet(Meteo *copie) { return meteoGetVille(0, copie); }

uint8_t meteoNbVilles() {
  verrouiller();
  uint8_t n = nbVilles;
  deverrouiller();
  return n;
}

bool meteoVilleDefinie() {
  bool ok = false;
  verrouiller();
  for (uint8_t i = 0; i < nbVilles; i++) ok |= villes[i].coord;
  deverrouiller();
  return ok;
}

void meteoDemanderMaj() { majDemandee = true; }

// ---------- Liste des villes ----------
static int8_t chercherVille(const char *nom) {
  for (uint8_t i = 0; i < nbVilles; i++) {
    if (strcasecmp(villes[i].m.ville, nom) == 0) return i;
  }
  return -1;
}

bool meteoAjouterVille(const char *nom, float lat, float lon) {
  verrouiller();
  int8_t i = chercherVille(nom);
  if (i < 0) {                               // Nouvelle ville
    if (nbVilles >= METEO_MAX_VILLES) { deverrouiller(); return false; }
    i = nbVilles++;
    villes[i] = {};
    strlcpy(villes[i].m.ville, nom, sizeof(villes[i].m.ville));
  }
  // Ville déjà là (par exemple reçue du téléphone) : on lui donne juste ses coordonnées
  villes[i].lat   = lat;
  villes[i].lon   = lon;
  villes[i].coord = true;
  deverrouiller();

  sauver();
  majDemandee = true;                        // On télécharge sa météo tout de suite
  return true;
}

void meteoSupprimerVille(uint8_t i) {
  verrouiller();
  if (i >= nbVilles) { deverrouiller(); return; }
  for (uint8_t k = i; k + 1 < nbVilles; k++) villes[k] = villes[k + 1];
  nbVilles--;
  villes[nbVilles] = {};
  deverrouiller();
  sauver();
}

void meteoMettreEnTete(uint8_t i) {
  verrouiller();
  if (i == 0 || i >= nbVilles) { deverrouiller(); return; }
  Ville v = villes[i];
  for (uint8_t k = i; k > 0; k--) villes[k] = villes[k - 1];   // Les autres descendent d'un cran
  villes[0] = v;
  deverrouiller();
  sauver();
}

// ---------- App Compagnon (Bluetooth) ----------
bool meteoCoordVille(uint8_t i, char *nom, size_t taille, float *lat, float *lon) {
  verrouiller();
  bool ok = i < nbVilles && villes[i].coord;
  if (ok) {
    strlcpy(nom, villes[i].m.ville, taille);
    *lat = villes[i].lat;
    *lon = villes[i].lon;
  }
  deverrouiller();
  return ok;
}

void meteoDepuisTelephone(const Meteo &recue, float lat, float lon, bool avecCoord) {
  verrouiller();
  int8_t i = chercherVille(recue.ville);
  bool aSauver = false;
  if (i < 0) {
    if (nbVilles >= METEO_MAX_VILLES) {
      deverrouiller();
      Serial.printf("[Meteo] %s ignoree : liste pleine\n", recue.ville);
      return;
    }
    i = nbVilles++;
    villes[i] = {};
    aSauver = true;                          // Le nom reste dans la liste après un redémarrage
  }
  if (avecCoord && !villes[i].coord) {
    villes[i].lat   = lat;
    villes[i].lon   = lon;
    villes[i].coord = true;
    aSauver = true;
  }

  villes[i].m           = recue;
  villes[i].m.source    = SOURCE_TELEPHONE;
  villes[i].m.valide    = true;
  villes[i].m.majMillis = millis();
  deverrouiller();

  if (aSauver) sauver();
  Serial.printf("[Meteo] %s (telephone) : %d C, %s\n", recue.ville, recue.temp, meteoDescription(recue.code));
}

// ---------- Téléchargement (tâche réseau) ----------
// Lit les données d'UNE ville dans la réponse d'Open-Meteo
static void lireVille(JsonObject o, Meteo &m) {
  JsonObject c = o["current"];
  m.temp     = lroundf(c["temperature_2m"].as<float>());
  m.humidite = c["relative_humidity_2m"].as<uint8_t>();
  m.vent     = lroundf(c["wind_speed_10m"].as<float>());
  m.code     = c["weather_code"].as<uint8_t>();

  JsonObject d = o["daily"];
  for (int j = 0; j < 3; j++) {
    m.tmin[j]      = lroundf(d["temperature_2m_min"][j].as<float>());
    m.tmax[j]      = lroundf(d["temperature_2m_max"][j].as<float>());
    m.codeJour[j]  = d["weather_code"][j].as<uint8_t>();
    m.pluieJour[j] = d["precipitation_probability_max"][j] | 0;   // Peut manquer : 0
  }
  m.pluie   = m.pluieJour[0];
  m.uv      = lroundf(d["uv_index_max"][0] | 0.0f);
  m.nbJours = 3;

  // Heure par heure, à partir de l'heure en cours : "2026-12-26T20:00" → 20
  JsonObject h = o["hourly"];
  JsonArray  ht = h["time"];
  m.nbHeures = min((size_t)METEO_HEURES, ht.size());
  const char *t0 = ht[0] | "";
  m.heure0 = strlen(t0) >= 13 ? (t0[11] - '0') * 10 + (t0[12] - '0') : 0;
  for (uint8_t k = 0; k < m.nbHeures; k++) {
    m.tH[k]     = lroundf(h["temperature_2m"][k] | 0.0f);
    m.codeH[k]  = h["weather_code"][k] | 0;
    m.pluieH[k] = h["precipitation_probability"][k] | 0;
  }
  m.source  = SOURCE_WIFI;
}

// Une seule requête pour toutes les villes : Open-Meteo accepte des listes de coordonnées
static bool telecharger() {
  uint8_t index[METEO_MAX_VILLES];           // Rang dans la réponse -> rang dans "villes"
  uint8_t nb = 0;
  char lats[80] = "", lons[80] = "";

  for (uint8_t i = 0; i < nbVilles; i++) {   // Seule cette tâche modifie la liste : lecture sans verrou
    if (!villes[i].coord) continue;
    char t[16];
    snprintf(t, sizeof(t), "%s%.4f", nb ? "," : "", villes[i].lat);  strlcat(lats, t, sizeof(lats));
    snprintf(t, sizeof(t), "%s%.4f", nb ? "," : "", villes[i].lon);  strlcat(lons, t, sizeof(lons));
    index[nb++] = i;
  }
  if (nb == 0) return false;

  char url[512];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
           "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
           "precipitation_probability_max,uv_index_max"
           "&hourly=temperature_2m,weather_code,precipitation_probability&forecast_hours=24"
           "&timezone=auto&forecast_days=3",
           lats, lons);

  WiFiClientSecure client;
  client.setInsecure();                      // Données publiques : on ne vérifie pas le certificat
  HTTPClient http;
  http.setTimeout(8000);

  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("[Meteo] Erreur HTTP %d\n", code);
    http.end();
    return false;
  }
  String corps = http.getString();
  http.end();

  JsonDocument doc(allocPsram());            // Les données JSON sont rangées en PSRAM
  if (deserializeJson(doc, corps)) {
    Serial.println("[Meteo] Reponse JSON invalide");
    return false;
  }

  // Plusieurs villes : un tableau. Une seule : un objet tout seul.
  JsonArray liste = doc.as<JsonArray>();
  uint8_t recues  = liste.isNull() ? 1 : min((size_t)nb, liste.size());

  for (uint8_t k = 0; k < recues; k++) {
    JsonObject o = liste.isNull() ? doc.as<JsonObject>() : liste[k].as<JsonObject>();
    Meteo m = villes[index[k]].m;            // On part de l'existant (le nom...)
    lireVille(o, m);                         // Décodage HORS du verrou : l'UI n'attend jamais
    m.valide    = true;
    m.majMillis = millis();

    verrouiller();
    villes[index[k]].m = m;                  // Mise à jour d'un seul coup, en quelques µs
    deverrouiller();

    Serial.printf("[Meteo] %s : %d C, %s\n", m.ville, m.temp, meteoDescription(m.code));
  }
  return true;
}

void meteoTache() {
  if (!netIsConnected()) return;

  bool perimee     = !dejaReussi || millis() - derniereReussite > PERIODE_MAJ;
  bool peutEssayer = !dejaEssaye || millis() - dernierEssai > DELAI_ESSAI;
  if (!majDemandee && !(perimee && peutEssayer)) return;

  majDemandee  = false;
  dejaEssaye   = true;
  dernierEssai = millis();

  if (telecharger()) {
    dejaReussi       = true;
    derniereReussite = millis();
  }
}

// ---------- Codes météo WMO ----------
const char *meteoDescription(uint8_t c) {
  if (c == 0)  return T("Ciel dégagé", "Clear sky");
  if (c <= 2)  return T("Peu nuageux", "Partly cloudy");
  if (c == 3)  return T("Couvert", "Overcast");
  if (c <= 48) return T("Brouillard", "Fog");
  if (c <= 57) return T("Bruine", "Drizzle");
  if (c <= 67) return T("Pluie", "Rain");
  if (c <= 77) return T("Neige", "Snow");
  if (c <= 82) return T("Averses", "Showers");
  if (c <= 86) return T("Averses de neige", "Snow showers");
  return T("Orage", "Thunderstorm");
}

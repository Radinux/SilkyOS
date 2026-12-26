#ifndef METEO_H
#define METEO_H

#include <Arduino.h>

static const uint8_t METEO_MAX_VILLES = 6;
static const uint8_t METEO_HEURES     = 24;   // Prévision heure par heure, à partir de l'heure en cours

enum SourceMeteo : uint8_t {
  SOURCE_WIFI      = 0,       // Open-Meteo, téléchargé par SilkyOS (3 jours de prévisions)
  SOURCE_TELEPHONE = 1,       // App Compagnon en Bluetooth (Open-Meteo aussi, via le téléphone)
};

struct Meteo {
  bool     valide;            // Au moins une mise à jour réussie pour cette ville
  char     ville[32];
  int16_t  temp;              // °C, arrondi
  uint8_t  humidite;          // %
  int16_t  vent;              // km/h, arrondi
  uint8_t  code;              // Code météo WMO (ciel dégagé, pluie...)
  uint8_t  pluie;             // Risque de pluie aujourd'hui, %
  uint8_t  uv;                // Indice UV max aujourd'hui
  int16_t  tmin[3], tmax[3];  // Aujourd'hui, demain, après-demain
  uint8_t  codeJour[3];
  uint8_t  pluieJour[3];      // Risque de pluie par jour, %
  uint8_t  nbJours;           // Jours de prévisions valables (3 normalement)
  uint8_t  heure0;            // Heure locale (0-23) de la 1re prévision horaire
  uint8_t  nbHeures;          // Prévisions horaires valables (24 normalement, 0 : aucune)
  int8_t   tH[METEO_HEURES];  // °C
  uint8_t  codeH[METEO_HEURES];
  uint8_t  pluieH[METEO_HEURES];   // Risque de pluie, %
  uint8_t  source;            // SourceMeteo de la dernière mise à jour
  uint32_t majMillis;         // millis() de la dernière mise à jour réussie
};

void    meteoInit();                          // Mutex + villes sauvegardées (avant netInit)

// ---------- Lecture (UI, page web) : copies protégées par le mutex ----------
bool    meteoGet(Meteo *copie);               // Ville principale (la 1re). false = pas de données
uint8_t meteoNbVilles();
bool    meteoGetVille(uint8_t i, Meteo *copie);   // false = pas de données (le nom est rempli)
bool    meteoVilleDefinie();                  // Au moins une ville téléchargeable en WiFi

// ---------- Liste des villes (page web, tâche réseau) ----------
bool    meteoAjouterVille(const char *nom, float lat, float lon);   // false = liste pleine
void    meteoSupprimerVille(uint8_t i);
void    meteoMettreEnTete(uint8_t i);         // Devient la ville principale (AOD, téléphone)

// ---------- Mises à jour ----------
void    meteoDemanderMaj();                   // Force un téléchargement (n'importe quelle tâche)
void    meteoTache();                         // Appelée par la tâche réseau UNIQUEMENT

// ---------- App Compagnon (Bluetooth, tâche réseau uniquement) ----------
// Coordonnées de la ville i, pour que le téléphone télécharge sa météo. false = pas de coordonnées
bool    meteoCoordVille(uint8_t i, char *nom, size_t taille, float *lat, float *lon);
// Météo complète reçue du téléphone. Met à jour la ville du même nom, ou l'ajoute
// (avec ses coordonnées si elles sont fournies : le WiFi pourra ensuite la rafraîchir aussi)
void    meteoDepuisTelephone(const Meteo &m, float lat, float lon, bool avecCoord);

const char *meteoDescription(uint8_t code);

#endif

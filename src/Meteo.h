#ifndef METEO_H
#define METEO_H

#include <Arduino.h>

static const uint8_t METEO_MAX_VILLES = 6;

enum SourceMeteo : uint8_t {
  SOURCE_WIFI      = 0,       // Open-Meteo, téléchargé par SilkyOS (3 jours de prévisions)
  SOURCE_TELEPHONE = 1,       // Gadgetbridge en Bluetooth (seulement aujourd'hui)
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
  uint8_t  nbJours;           // Jours de prévisions valables : 3 (WiFi) ou 1 (téléphone seul)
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

// Météo reçue du téléphone en Bluetooth (tâche réseau uniquement).
// Met à jour la ville du même nom, ou l'ajoute si elle n'est pas dans la liste.
void    meteoDepuisTelephone(const char *ville, int16_t temp, int16_t tmin, int16_t tmax,
                             uint8_t humidite, int16_t vent, uint8_t code,
                             uint8_t pluie, uint8_t uv);

const char *meteoDescription(uint8_t code);

#endif

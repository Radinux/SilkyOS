#ifndef RADIO_H
#define RADIO_H

#include <Arduino.h>

// Pilote du SI4732, en FM uniquement.
// Les fréquences sont en dizaines de kHz, comme dans la bibliothèque : 10390 = 103,9 MHz

static const uint16_t RADIO_F_MIN  = 8750;
static const uint16_t RADIO_F_MAX  = 10800;
static const uint16_t RADIO_PAS    = 10;                 // 100 kHz
static const uint16_t RADIO_NB_CANAUX = (RADIO_F_MAX - RADIO_F_MIN) / RADIO_PAS + 1;   // 206
static const uint8_t  RADIO_MAX_FAVORIS  = 10;
static const uint8_t  RADIO_MAX_STATIONS = 30;

bool        radioAllumer();                  // false = puce introuvable sur le bus I2C
void        radioEteindre();
bool        radioEstAllumee();

void        radioSetFrequence(uint16_t f);   // Mémorisée même radio éteinte ; arrête une recherche
uint16_t    radioFrequence();
void        radioSetVolume(uint8_t v);       // 0 à 63
uint8_t     radioVolume();

// Mesures (rafraîchies par radioTick, deux fois par seconde)
uint8_t     radioRssi();                     // dBµV, 0 si éteinte
uint8_t     radioSnr();                      // dB
bool        radioStereo();                   // Pilote stéréo reçu (et pas forcé en mono)
const char *radioNomStation();               // Nom RDS, "" si inconnu
const char *radioTexte();                    // Texte RDS (titre, animateur...), "" si aucun
const char *radioNomConnu(uint16_t f);       // Dernier nom RDS entendu sur cette fréquence, ou ""

// Recherche et scan : avancent dans radioTick (son coupé pendant ce temps)
void        radioChercher(int8_t sens);      // Station suivante (+1) ou précédente (-1)
void        radioScanner();                  // Toute la bande : spectre et liste des stations
void        radioArreterRecherche();         // Revient où l'on était (scan) ou reste là (recherche)
bool        radioRechercheEnCours();
bool        radioScanEnCours();
int         radioScanProgres();              // 0 à 1000 pendant un scan
const uint8_t *radioSpectre();               // RSSI du dernier scan, par canal (0 = jamais scanné)
uint8_t     radioStations(uint16_t *f, uint8_t max);   // Trouvées au dernier scan, par fréquence

// Favoris (gardés en NVS)
bool        radioEstFavori(uint16_t f);
void        radioBasculerFavori(uint16_t f);
uint8_t     radioFavoris(uint16_t *f, uint8_t max);

// Signal faible : mono forcé et gain d'entrée au maximum (antenne de fortune)
void        radioSetSignalFaible(bool actif);
bool        radioSignalFaible();

void        radioHorlogeInit();              // Sort l'horloge de référence du SI4732 sur SI_RCLK_PIN
void        radioDiagnostic();
void        radioBrouillage();               // Port série : la réception selon l'état de l'écran et du CPU               // Port série : identité de la puce, accord, balayage de la bande
void        radioTick();                     // Toutes les 50 ms tant qu'une page radio est ouverte
void        radioSauver();                   // Fréquence, volume, noms appris en NVS

#endif

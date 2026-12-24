#ifndef MUSIQUE_H
#define MUSIQUE_H

#include <stdint.h>

// Télécommande de la musique du téléphone (app Compagnon, liaison Bluetooth gardée pendant la lecture)
enum MusiqueCmd : uint8_t { MUS_LECTURE, MUS_SUIVANT, MUS_PRECEDENT, MUS_VOL_PLUS, MUS_VOL_MOINS };

struct EtatMusique {
  bool     present;                       // Le téléphone a une musique (en lecture ou en pause)
  bool     lecture;
  uint8_t  vol;                           // 0..100
  uint32_t pos;                           // Position du morceau (ms) au moment recu (millis())
  uint32_t duree;                         // Durée du morceau (ms), 0 : inconnue
  uint32_t recu;
  char     app[24];
  char     titre[64];
  char     artiste[48];
};

// Pochette : JPEG carré de MUSIQUE_POCHETTE_COTE px envoyé par le téléphone
static const int    MUSIQUE_POCHETTE_COTE = 88;
static const size_t MUSIQUE_POCHETTE_MAX  = 24 * 1024;
// Copie la dernière pochette dans dest si elle a changé depuis "version" (taille 0 : aucune)
bool musiquePochette(uint32_t &version, uint8_t *dest, size_t max, size_t &taille);

void musiqueEtat(EtatMusique &e);         // Copie de l'état reçu (n'importe quelle tâche)
uint32_t musiquePosition(const EtatMusique &e);   // Position actuelle (ms), avancée pendant la lecture
void musiqueCommande(MusiqueCmd c);       // Envoyée au téléphone par la tâche Bluetooth

#endif

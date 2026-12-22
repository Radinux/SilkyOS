#ifndef MUSIQUE_H
#define MUSIQUE_H

#include <stdint.h>

// Télécommande de la musique du téléphone (app Compagnon, liaison Bluetooth gardée pendant la lecture)
enum MusiqueCmd : uint8_t { MUS_LECTURE, MUS_SUIVANT, MUS_PRECEDENT, MUS_VOL_PLUS, MUS_VOL_MOINS };

struct EtatMusique {
  bool     present;                       // Le téléphone a une musique (en lecture ou en pause)
  bool     lecture;
  uint8_t  vol;                           // 0..100
  char     app[24];
  char     titre[64];
  char     artiste[48];
};

void musiqueEtat(EtatMusique &e);         // Copie de l'état reçu (n'importe quelle tâche)
void musiqueCommande(MusiqueCmd c);       // Envoyée au téléphone par la tâche Bluetooth

#endif

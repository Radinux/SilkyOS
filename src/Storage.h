#ifndef STORAGE_H
#define STORAGE_H

#include <Arduino.h>

// Réglages persistants. ⚠️ L'ordre des champs doit correspondre
// à celui des valeurs par défaut { ... } dans Storage.cpp
struct Reglages {
  int     compteur;      // (Ancien POC, plus utilisé)
  uint8_t luminosite;    // 0-255
  bool    sensEncodeur;  // false = CW, true = CCW
  uint8_t modeWifi;      // 0 = OFF, 1 = AP, 2 = Box, 3 = Auto (seulement pour les mises à jour)
  uint8_t rotation;      // 0=0°, 1=90°, 2=180°, 3=270° (relatif à ROTATION_BASE)
  uint8_t theme;         // Index de la palette de couleurs
  uint8_t fuseau;        // Index du fuseau (0 = UTC-12 ... 12 = UTC+0 ... 26 = UTC+14)
  uint8_t veille;        // Index de la durée de veille (voir uiVeilleOptions)
  uint8_t launcher;      // Style du menu : 0 = liste, 1 = grille, 2 = molette, 3 = cartes
  bool    heureEte;      // Heure d'été automatique (règles de l'UE)
  bool    aod;           // En veille : horloge atténuée au lieu d'un écran noir
  uint8_t langue;        // 0 = français, 1 = anglais (voir Langue.h)
};

extern Reglages reglages;

void storageInit();
void storageSave();
void storageReset();

#endif
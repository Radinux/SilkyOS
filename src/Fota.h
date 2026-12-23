#ifndef FOTA_H
#define FOTA_H

#include <Arduino.h>

enum FotaEtat : uint8_t {
  FOTA_JAMAIS,            // Pas encore vérifié (pas de WiFi depuis le démarrage)
  FOTA_VERIFICATION,      // Lecture de version.json en cours
  FOTA_A_JOUR,
  FOTA_DISPONIBLE,        // Plus récente que nous : on attend que l'utilisateur accepte
  FOTA_BATTERIE,          // Disponible, mais batterie trop faible pour installer
  FOTA_ERREUR,            // Serveur injoignable ou réponse illisible
};

void        fotaTache();               // Appelée en boucle par la tâche réseau

// ---------- Pour la page "Mise a jour" (n'importe quelle tâche) ----------
void        fotaVerifierMaintenant();  // Nouvelle vérification (sans rien installer)
void        fotaInstaller();           // L'utilisateur accepte : téléchargement et installation
bool        fotaInstallationDemandee();
int         fotaBuildDistant();        // Build vu sur le serveur (0 = aucun)
FotaEtat    fotaEtat();
const char *fotaVersionDistante();     // "0.6" : dernière version vue sur le serveur ("" si aucune)
uint32_t    fotaDerniereVerif();       // millis() de la dernière vérification (0 = jamais)

#endif

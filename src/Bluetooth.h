#ifndef BLUETOOTH_H
#define BLUETOOTH_H

// Bluetooth basse consommation : liaison avec l'app Android "SilkyOS Compagnon" (dossier android/).
// Le protocole (lignes JSON) est décrit en tête de Bluetooth.cpp et dans android/README.md.

void btInit();          // Démarre le Bluetooth et le rend visible
void btTache();         // Appelée par la tâche réseau : traite les messages reçus
bool btConnecte();      // L'app Compagnon est-elle connectée (et à l'écoute) ?

// Icônes des apps du téléphone (envoyées avec leurs notifications) : 32 x 32, RGB565 brut
static const int ICONE_COTE   = 32;
static const int ICONE_OCTETS = ICONE_COTE * ICONE_COTE * 2;
bool btIconeApp(const char *app, uint8_t *dest);   // Copie l'icône de l'app ; false : pas reçue

#endif

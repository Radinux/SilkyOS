#ifndef BLUETOOTH_H
#define BLUETOOTH_H

// Bluetooth basse consommation : SilkyOS se présente comme une montre Bangle.js,
// pour recevoir l'heure et la météo du téléphone via Gadgetbridge (même sans WiFi)

void btInit();          // Démarre le Bluetooth et le rend visible
void btTache();         // Appelée par la tâche réseau : traite les messages reçus
bool btConnecte();      // Un téléphone est-il connecté ?

#endif
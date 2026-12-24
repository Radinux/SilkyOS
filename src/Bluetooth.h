#ifndef BLUETOOTH_H
#define BLUETOOTH_H

// Bluetooth basse consommation : liaison avec l'app Android "SilkyOS Compagnon" (dossier android/).
// Le protocole (lignes JSON) est décrit en tête de Bluetooth.cpp et dans android/README.md.

void btInit();          // Démarre le Bluetooth et le rend visible
void btTache();         // Appelée en boucle par sa propre tâche : traite les messages reçus
bool btConnecte();      // L'app Compagnon est-elle connectée (et à l'écoute) ?
void btDemanderSynchro();   // Demande au téléphone l'heure et la météo, tout de suite
void btCaptureMaj();        // Boucle LVGL : prend la capture demandée par le téléphone
bool meteoPerimee();        // Une ville sans données ou de plus de 30 min

// Association sécurisée : seuls les téléphones associés se connectent. Pour en associer un
// nouveau, on ouvre le mode association (60 s) ; Silky affiche alors un code à 6 chiffres
// que l'on tape sur le téléphone.
void     btAssociation(bool actif);   // Ouvre / ferme le mode association
uint32_t btAssociationRestant();      // Secondes restantes (0 : fermé)
int32_t  btCodeAssociation();         // Code à afficher (-1 : aucun pour l'instant)
int8_t   btAssociationResultat();     // 1 : associé, -1 : échec, 0 : rien encore
int      btNbAssocies();              // Téléphones associés
void     btOublierTout();             // Supprime toutes les associations
// Un téléphone inconnu demande à s'associer (Silky n'était pas en mode association) :
// il patiente connecté, le temps qu'on accepte ou refuse sur Silky (30 s max)
bool     btDemandeAssociation();
void     btRepondreAssociation(bool accepter);

// Icônes des apps du téléphone (envoyées avec leurs notifications) : 32 x 32, RGB565 brut
static const int ICONE_COTE   = 32;
static const int ICONE_OCTETS = ICONE_COTE * ICONE_COTE * 2;
bool btIconeApp(const char *app, uint8_t *dest);   // Copie l'icône de l'app ; false : pas reçue

#endif

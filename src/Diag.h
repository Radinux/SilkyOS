#ifndef DIAG_H
#define DIAG_H

const char *diagRaisonReset();   // Pourquoi la carte a-t-elle (re)démarré ?

// Commandes par le port série (outil de développement) :
//   + / -  un cran d'encodeur      c  clic      r  retour (appui moyen)
//   m  menu (appui long)           s  capture d'écran
void diagSerie();   // Appelée par loop()

#endif
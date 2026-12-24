#ifndef DIAG_H
#define DIAG_H

const char *diagRaisonReset();   // Pourquoi la carte a-t-elle (re)démarré ?

// Commandes par le port série (outil de développement) :
//   + / -  un cran d'encodeur      c  clic      r  retour (appui moyen)
//   m  menu (appui long)           s  capture d'écran
//   n  notification d'exemple      f  diagnostic de la radio FM
//   b  brouillage de la radio par l'écran et le CPU
//   v  batterie : mesure brute et calibrée, courant estimé, tension à vide
//   h  batterie : les 2 dernières minutes de mesures brutes
//   p  affichage : temps moyens par image (rendu, attente du balayage, envoi) depuis le dernier p
void diagSerie();   // Appelée par loop()

#endif
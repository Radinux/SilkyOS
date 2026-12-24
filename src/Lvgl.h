#ifndef LVGL_GLUE_H
#define LVGL_GLUE_H

#include <stdint.h>

void     lvglInit();
void     lvglSetRotation(uint8_t rotation);   // Tourne l'écran et prévient LVGL
bool     lvglPopRetour();                     // Vrai une fois après un appui moyen
bool     lvglPopMenu();                       // Vrai une fois après un appui long
int32_t  lvglPopScroll();                     // Crans de défilement (pages sans widget)
int32_t  lvglPopRoue();                       // Crans bruts pour la molette du menu
bool     lvglBoutonPresse();                  // Pour la barre d'appui
uint32_t lvglDebutAppui();

// Veille
uint32_t lvglInactivite();                    // ms depuis la dernière action de l'utilisateur
void     lvglSetVeille(bool enVeille);        // En veille, les entrées ne servent qu'à réveiller
bool     lvglPopReveil();                     // Vrai une fois si l'utilisateur a réveillé l'écran
void     lvglGarderEveille();                 // Repousse la veille, comme si l'utilisateur agissait (lampe...)

// Capture de l'encodeur (jeux) : les crans et les clics vont à l'app, plus à LVGL.
// L'appui moyen (retour) et long (menu) continuent de fonctionner normalement.
void    lvglCaptureEncodeur(bool active);
bool    lvglCaptureActive();
int32_t lvglPopRotation();    // Crans depuis le dernier appel (signés)
bool    lvglPopClic();        // Vrai une fois après un clic court

// Outil de diagnostic (port série) : entrées simulées et capture d'écran
void    lvglSimuler(int32_t crans, bool clic, bool retour, bool menu);
void    lvglEnvoyerCapture();
uint16_t *lvglCapturer(int32_t *w, int32_t *h);   // Image de l'écran (PSRAM, à libérer)
void    lvglPerf();             // Diag : temps moyens par image depuis le dernier appel

#endif
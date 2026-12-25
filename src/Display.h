#ifndef DISPLAY_H
#define DISPLAY_H

#include <LovyanGFX.hpp>

struct Theme {
  uint16_t fond, entete, texte, accent1, accent2, accent3;
};
extern const Theme TH;

void displayInit();
void displaySetBrightness(uint8_t niveau);
void displaySetMiroir(bool miroir);   // Miroir horizontal de la dalle (MX), seule « rotation » matérielle
int  displayWidth();
int  displayHeight();
void displayFlush(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t *px);
void displayEteindre();        // Veille sans AOD : rétroéclairage coupé, dalle en sommeil
int  displayLigneBalayage();   // Ligne balayée par la dalle (0..~333)

#endif
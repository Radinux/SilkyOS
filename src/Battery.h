#ifndef BATTERY_H
#define BATTERY_H

#include <Arduino.h>

void  batteryInit();
void  batteryTick();          // À appeler dans loop() : mesure une fois par seconde
float batteryVolts();         // Tension lissée (V)
int   batteryPercent();       // Estimation 0-100 %
bool  batteryOnUsb();         // Alimenté par l'USB : le niveau batterie n'est plus lisible
int   batteryChargeEstimee(); // Sur USB : % estimé d'après le niveau au branchement et le temps (-1 = inconnu)
void  batteryDiagnostic();
void  batteryHistorique();    // Port série : les 2 dernières minutes de mesures brutes    // Port série : mesure brute, calibrée, courant estimé

#endif
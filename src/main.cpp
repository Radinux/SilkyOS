#include <Arduino.h>
#include <lvgl.h>
#include "Config.h"
#include "Diag.h"
#include "Display.h"
#include "Encoder.h"
#include "Storage.h"
#include "Battery.h"
#include "Bluetooth.h"
#include "Meteo.h"
#include "Radio.h"
#include "Alim.h"
#include "Theme.h"

// LVGL dessine dans la tâche loop() : 8 Ko (le défaut) ne suffisent pas pour certains écrans
// (rouleaux + anneaux de sélection : "Stack canary watchpoint triggered (loopTask)")
SET_LOOP_TASK_STACK_SIZE(16 * 1024);
#include "Network.h"
#include "Rollback.h"
#include "Lvgl.h"
#include "Ui.h"

void setup() {
  alimDemarrage();      // Batterie vide au réveil : on se rendort aussitôt

  // L'ampli audio éteint dès la première milliseconde : sinon sa broche flotte,
  // et il peut rester allumé (et consommer) sans que personne ne s'en serve
  pinMode(AMP_EN_PIN, OUTPUT);
  digitalWrite(AMP_EN_PIN, LOW);

  Serial.begin(115200);
  while (!Serial && millis() < 3000) delay(10);   // Laisse le moniteur se reconnecter

  Serial.println("=== SilkyOS boot ===");
  Serial.printf("Dernier reset : %s\n", diagRaisonReset());

  rollbackVerifier();   // En PREMIER : si ce firmware plante en boucle, on revient à l'ancien

  storageInit();        // Réglages NVS (avant tout le reste)
  displayInit();        // Écran + rétroéclairage
  encoderInit();        // Encodeur + bouton
  radioHorlogeInit();   // Horloge de référence de la radio, sur GPIO14
  batteryInit();        // Première mesure de la batterie
  meteoInit();          // Mutex + ville sauvegardée (AVANT la tâche réseau qui s'en sert)
  netInit();            // Tâche réseau sur le cœur 0
  btInit();             // Bluetooth : visible par l'app Compagnon
  lvglInit();           // LVGL : affichage, thème, entrées
  uiInit();             // Démarrage puis launcher

  if (rollbackEffectue()) {
    uiAlerte("Mise à jour annulée", "Ancien firmware restauré");
  }
}

void loop() {
  lv_timer_handler();   // Moteur LVGL : rendu, animations, lecture encodeur
  uiUpdate();           // Interface : barres, veille, apps en fond, navigation
  batteryTick();        // Mesure batterie (5 fois par seconde)
  alimTick();           // Batterie vide : extinction propre
  themeTick();          // Couleur du fond d'écran reçue du téléphone
  rollbackTick();       // Valide un nouveau firmware après 30 s sans problème
  diagSerie();          // Outil de développement : captures et encodeur simulé par USB
  btCaptureMaj();       // Capture d'écran demandée par l'app Compagnon

  // En veille, la boucle tourne 10 fois moins vite
  delay(uiEnVeille() ? 50 : 5);
}
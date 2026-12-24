#include <esp_system.h>
#include <Arduino.h>
#include "Langue.h"
#include "Diag.h"
#include "Lvgl.h"
#include "Radio.h"
#include "Battery.h"

const char *diagRaisonReset() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return T("Mise sous tension", "Power on");
    case ESP_RST_SW:       return T("Redémarrage logiciel", "Software restart");
    case ESP_RST_PANIC:    return T("PANIC (crash)", "PANIC (crash)");
    case ESP_RST_INT_WDT:  return T("Watchdog interruption", "Interrupt watchdog");
    case ESP_RST_TASK_WDT: return T("Watchdog tâche", "Task watchdog");
    case ESP_RST_WDT:      return T("Autre watchdog", "Other watchdog");
    case ESP_RST_BROWNOUT: return T("BROWNOUT (tension)", "BROWNOUT (voltage)");
    default:               return T("Inconnue", "Unknown");
  }
}

void notifsMemoriser(const char *app, const char *titre, const char *texte);   // AppNotifs.cpp

// Notification d'exemple (tests de l'écran Notifs, sans téléphone ni bandeau)
static void notifExemple() {
  static uint8_t i = 0;
  static const char *ex[][3] = {
    { "Messages", "Léa",     "On se retrouve à 19 h ?" },
    { "Discord",  "#général", "Nouveau message de Tom" },
    { "Messages", "Maman",   "N'oublie pas le pain" },
    { "Gmail",    "Facture", "Votre facture de décembre est disponible" },
    { "Discord",  "#jeux",   "Partie ce soir ?" },
  };
  const char **n = ex[i++ % 5];
  notifsMemoriser(n[0], n[1], n[2]);
}

void diagSerie() {
  while (Serial.available()) {
    switch (Serial.read()) {
      case '+': lvglSimuler( 1, false, false, false); break;
      case '-': lvglSimuler(-1, false, false, false); break;
      case 'c': lvglSimuler( 0, true,  false, false); break;
      case 'r': lvglSimuler( 0, false, true,  false); break;
      case 'm': lvglSimuler( 0, false, false, true);  break;
      case 's': lvglEnvoyerCapture();                 break;
      case 'n': notifExemple();                       break;
      case 'f': radioDiagnostic();                    break;
      case 'b': radioBrouillage();                    break;
      case 'v': batteryDiagnostic();                  break;
      case 'h': batteryHistorique();                  break;
      case 'p': lvglPerf();                           break;
    }
  }
}

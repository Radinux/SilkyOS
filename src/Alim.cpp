#include <Arduino.h>
#include <lvgl.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include "Alim.h"
#include "Config.h"
#include "Battery.h"
#include "Radio.h"
#include "Network.h"
#include "Langue.h"
#include "Ui.h"

// Batterie vide : extinction propre plutôt que de laisser la tension s'effondrer (la LiPo
// s'abîme sous ~3 V). Silky dort (quelques dizaines de µA), se réveille toutes les 2 min
// ou sur le bouton, et ne redémarre que si la batterie a repris assez (recharge, USB).

#define VIDE_DEPUIS_MS   30000    // 0 % tenu 30 s avant d'éteindre
#define REVEIL_S         120      // Réveil périodique pour voir si on recharge
#define REPRISE_PCT      10       // Il faut remonter jusque-là pour redémarrer (évite le yoyo)

RTC_DATA_ATTR static bool endormiVide = false;   // Survit au sommeil profond

static const gpio_num_t TENUES[] = {
  (gpio_num_t)PIN_POWER_ON, (gpio_num_t)PIN_LCD_BL, (gpio_num_t)AMP_EN_PIN, (gpio_num_t)SI_RESET_PIN,
};

static void dormir() {
  for (gpio_num_t p : TENUES) {          // Tout coupé, et maintenu coupé pendant le sommeil
    gpio_reset_pin(p);
    gpio_set_direction(p, GPIO_MODE_OUTPUT);
    gpio_set_level(p, 0);
    gpio_hold_en(p);
  }
  gpio_deep_sleep_hold_en();

  rtc_gpio_pullup_en((gpio_num_t)ENCODER_PUSH_BUTTON);
  rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)ENCODER_PUSH_BUTTON, 0);
  esp_sleep_enable_timer_wakeup((uint64_t)REVEIL_S * 1000000ULL);

  endormiVide = true;
  esp_deep_sleep_start();
}

void alimDemarrage() {
  // Les broches tenues pendant le sommeil le restent après : on les libère avant tout
  gpio_deep_sleep_hold_dis();
  for (gpio_num_t p : TENUES) gpio_hold_dis(p);
  if (rtc_gpio_is_valid_gpio((gpio_num_t)ENCODER_PUSH_BUTTON))
    rtc_gpio_deinit((gpio_num_t)ENCODER_PUSH_BUTTON);

  if (!endormiVide) return;

  // Réveil après une extinction pour batterie vide : on ne redémarre que si ça a rechargé
  batteryInit();
  if (!batteryOnUsb() && batteryPercent() < REPRISE_PCT) dormir();
  endormiVide = false;
}

void alimTick() {
  static uint32_t videDepuis = 0;
  bool vide = !batteryOnUsb() && batteryPercent() == 0 && netOtaEtat() == OTA_AUCUN;
  if (!vide) { videDepuis = 0; return; }
  if (!videDepuis) { videDepuis = millis() ? millis() : 1; return; }
  if (millis() - videDepuis < VIDE_DEPUIS_MS) return;

  Serial.printf("[Alim] Batterie vide (%.2f V) : extinction\n", batteryVolts());
  radioEteindre();
  uiAlerte(T("Batterie vide", "Battery empty"), T("Extinction…", "Shutting down…"));
  uint32_t t0 = millis();
  while (millis() - t0 < 3000) { lv_timer_handler(); delay(5); }   // Le temps de lire le message
  Serial.flush();
  dormir();
}

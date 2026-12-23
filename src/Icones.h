#ifndef ICONES_H
#define ICONES_H

#include <lvgl.h>

// Polices d'icônes générées depuis Material Symbols Rounded (Google, licence Apache 2.0),
// version pleine (FILL=1, graisse 500), avec lv_font_conv en 4 bits d'anticrénelage.
LV_FONT_DECLARE(silky_icones_20);   // Liste du launcher (pastilles de 30 px), bande météo de l'AOD
LV_FONT_DECLARE(silky_icones_32);   // Grille du launcher, app Météo (pastilles de 48 px)

// Chaque icône est un caractère Unicode de la zone privée, écrit ici en UTF-8
#define ICO_HORLOGE     "\xEE\xBF\x96"   // schedule (U+EFD6)
#define ICO_CHRONO      "\xEE\x90\xA5"   // timer (U+E425)
#define ICO_MINUTEUR    "\xEE\xA9\x9B"   // hourglass_top (U+EA5B)
#define ICO_JEU         "\xEE\xA8\xA8"   // sports_esports (U+EA28)
#define ICO_SERPENT     "\xEE\x85\x95"   // gesture (U+E155) : un serpent qui ondule
#define ICO_BRIQUES     "\xEF\x8E\x88"   // brick (U+F388) : casse-briques
#define ICO_FUSEE       "\xEE\xAE\xA5"   // rocket (U+EBA5) : Esquive
#define ICO_RAQUETTE    "\xEE\xA8\xB2"   // sports_tennis (U+EA32) : Duel
#define ICO_EXPLOSION   "\xEF\x9A\x85"   // explosion (U+F685) : Tanks
#define ICO_VOITURE     "\xEE\x94\xB1"   // directions_car (U+E531) : Rallye
#define ICO_ETOILE      "\xEE\xA0\xB8"   // star (U+E838) : favori (Radio)
#define ICO_LISTE       "\xEE\xA2\x96"   // list (U+E896) : stations (Radio)
#define ICO_RADAR       "\xEF\x81\x8E"   // radar (U+F04E) : scan (Radio)
#define ICO_METEO       "\xEF\x85\xB2"   // partly_cloudy_day (U+F172)
#define ICO_RADIO       "\xEE\x80\xBE"   // radio (U+E03E)
#define ICO_REGLAGES    "\xEE\xA2\xB8"   // settings (U+E8B8)
#define ICO_LAMPE       "\xEF\x80\x8B"   // flashlight_on (U+F00B)
#define ICO_NOTIF       "\xEE\x9F\xB4"   // notifications (U+E7F4)
#define ICO_MUSIQUE     "\xEE\x90\x85"   // music_note (U+E405)
#define ICO_BLUETOOTH   "\xEE\x86\xA7"   // bluetooth (U+E1A7)

// Météo
#define ICO_SOLEIL      "\xEE\xA0\x9A"   // sunny (U+E81A)
#define ICO_NUAGE       "\xEF\x85\x9C"   // cloud (U+F15C)
#define ICO_BROUILLARD  "\xEE\xA0\x98"   // foggy (U+E818)
#define ICO_PLUIE       "\xEF\x85\xB6"   // rainy (U+F176)
#define ICO_NEIGE       "\xEE\x8B\x8D"   // weather_snowy (U+E2CD)
#define ICO_ORAGE       "\xEE\xAF\x9B"   // thunderstorm (U+EBDB)
#define ICO_BRUINE      "\xEE\x8F\xAA"   // grain (U+E3EA)
#define ICO_HUMIDITE    "\xEE\x9E\x98"   // water_drop (U+E798)
#define ICO_VENT        "\xEE\xBF\x98"   // air (U+EFD8)

// Icône et couleur selon le code météo WMO (partagé par l'app Météo et l'AOD)
static inline void iconeMeteo(uint8_t c, const char **ico, uint32_t *couleur) {
  if (c == 0)       { *ico = ICO_SOLEIL;     *couleur = 0xFFD60A; }
  else if (c <= 2)  { *ico = ICO_METEO;      *couleur = 0xFFD60A; }
  else if (c == 3)  { *ico = ICO_NUAGE;      *couleur = 0xAEAEB2; }
  else if (c <= 48) { *ico = ICO_BROUILLARD; *couleur = 0xAEAEB2; }
  else if (c <= 57) { *ico = ICO_BRUINE;     *couleur = 0x64D2FF; }
  else if (c <= 67) { *ico = ICO_PLUIE;      *couleur = 0x0A84FF; }
  else if (c <= 77) { *ico = ICO_NEIGE;      *couleur = 0xFFFFFF; }
  else if (c <= 82) { *ico = ICO_PLUIE;      *couleur = 0x0A84FF; }
  else if (c <= 86) { *ico = ICO_NEIGE;      *couleur = 0xFFFFFF; }
  else              { *ico = ICO_ORAGE;      *couleur = 0xBF5AF2; }
}

#endif
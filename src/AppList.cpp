#include "App.h"
#include "Icones.h"

void horlogeCreate(lv_obj_t *contenu);
void horlogeExit();
void chronoCreate(lv_obj_t *contenu);
void chronoExit();
void minuteurCreate(lv_obj_t *contenu);
void minuteurExit();
void minuteurFond();
void reglagesCreate(lv_obj_t *contenu);
void reglagesExit();
void jeuxCreate(lv_obj_t *contenu);
void jeuxExit();
void meteoCreate(lv_obj_t *contenu);
void meteoExit();
void radioCreate(lv_obj_t *contenu);
void radioExit();
void lampeCreate(lv_obj_t *contenu);
void lampeExit();
void notifsCreate(lv_obj_t *contenu);
void notifsExit();
void musiqueCreate(lv_obj_t *contenu);
void musiqueExit();

const App apps[] = {
  //  nom         en           icone          couleur   onCreate        onExit        onFond
  { "Horloge",   "Clock",     ICO_HORLOGE,   0x5E5CE6, horlogeCreate,  horlogeExit,  nullptr      },
  { "Météo",     "Weather",   ICO_METEO,     0x64D2FF, meteoCreate,    meteoExit,    nullptr      },
  { "Notifs",    "Alerts",    ICO_NOTIF,     0xFF453A, notifsCreate,   notifsExit,   nullptr      },
  { "Musique",   "Music",     ICO_MUSIQUE,   0xBF5AF2, musiqueCreate,  musiqueExit,  nullptr      },
  { "Chrono",    "Stopwatch", ICO_CHRONO,    0x30D158, chronoCreate,   chronoExit,   nullptr      },
  { "Minuteur",  "Timer",     ICO_MINUTEUR,  0xFF375F, minuteurCreate, minuteurExit, minuteurFond },
  //{ "Radio",     "Radio",     ICO_RADIO,     0xBF5AF2, radioCreate,    radioExit,    nullptr      },
  { "Lampe",     "Torch",     ICO_LAMPE,     0xFFB340, lampeCreate,    lampeExit,    nullptr      },
  { "Jeux",      "Games",     ICO_JEU,       0xFFD60A, jeuxCreate,     jeuxExit,     nullptr      },
  { "Réglages",  "Settings",  ICO_REGLAGES,  0xFF9800, reglagesCreate, reglagesExit, nullptr      },
};

const uint8_t NB_APPS = sizeof(apps) / sizeof(apps[0]);
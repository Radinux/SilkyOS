#ifndef LANGUE_H
#define LANGUE_H

#include "Storage.h"

// =====================================================================
//  Langue de l'interface. Chaque texte affiché s'écrit T("francais", "english") :
//  le choix se fait à l'affichage, donc changer de langue = reconstruire l'écran.
//  (Les polices n'ont pas d'accents : le français s'écrit sans.)
// =====================================================================
enum Langue : uint8_t { LANGUE_FR = 0, LANGUE_EN = 1 };

inline bool        langueAnglais()                         { return reglages.langue == LANGUE_EN; }
inline const char *T(const char *fr, const char *en)       { return langueAnglais() ? en : fr; }

#endif

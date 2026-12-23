#ifndef THEME_H
#define THEME_H

#include <lvgl.h>

struct Palette {
  const char *nom;
  uint32_t fond, carte, carteFocus, texte, texte2, accent, vert, rouge;
};

extern const Palette  palettes[];
extern const uint8_t  NB_PALETTES;
extern const Palette *paletteActive;

// Les couleurs lisent la palette active : tout le code existant suit automatiquement
#define COUL_FOND         (paletteActive->fond)
#define COUL_CARTE        (paletteActive->carte)
#define COUL_CARTE_FOCUS  (paletteActive->carteFocus)
#define COUL_TEXTE        (paletteActive->texte)
#define COUL_TEXTE_2      (paletteActive->texte2)
#define COUL_ACCENT       (paletteActive->accent)
#define COUL_VERT         (paletteActive->vert)
#define COUL_ROUGE        (paletteActive->rouge)
#define COUL_ATTENTION    0xFF9F0A   // Orange : avertissement (fixe, quel que soit le thème)

void        themeInit();                    // Styles + palette sauvegardée
void        themeAppliquer(uint8_t index);  // Change de palette
void        themeAccentApp(uint32_t couleur);   // Accent de l'app ouverte (0 : celui du thème)
void        themeAdapter();                 // Après une rotation : marges et police à la nouvelle taille
void        themeCarte(lv_obj_t *obj);      // Style carte + surbrillance au focus
const char *themeOptions();
void        themeFocusCb(lv_group_t *g);    // Allume la ligne qui contient le widget sélectionné
void        themeLigneReglage(lv_obj_t *carte);   // Carte à un seul réglage : elle s'allume pour lui                 // "Bleu\nOrange\n..." pour un dropdown
lv_color_t  themeTeinteFocus();             // Fond d'une carte sélectionnée (teintée d'accent)

#endif
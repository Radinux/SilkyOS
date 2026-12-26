#ifndef THEME_H
#define THEME_H

#include <lvgl.h>

// Rôles de couleur Material You (Material 3, sombre), tous calculés à partir d'UNE couleur
// de départ (la « graine ») : voir themeGenerer() dans Theme.cpp
struct Palette {
  uint32_t fond;          // Noir OLED
  uint32_t carte;         // surfaceContainer : cartes et listes
  uint32_t carteFocus;    // surfaceContainerHighest : pistes, pilules au repos
  uint32_t texte;         // onSurface
  uint32_t texte2;        // onSurfaceVariant : textes secondaires
  uint32_t accent;        // primary
  uint32_t surAccent;     // onPrimary : texte posé sur l'accent
  uint32_t conteneur;     // primaryContainer : élément sélectionné
  uint32_t surConteneur;  // onPrimaryContainer
  uint32_t secondaire;    // secondaryContainer : boutons tonals, choix d'une liste
  uint32_t surSecondaire; // onSecondaryContainer
  uint32_t contour;       // outline
  uint32_t vert, rouge;
};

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
#define COUL_SUR_ACCENT   (paletteActive->surAccent)
#define COUL_CONTENEUR    (paletteActive->conteneur)
#define COUL_SUR_CONTENEUR (paletteActive->surConteneur)
#define COUL_SECONDAIRE   (paletteActive->secondaire)
#define COUL_SUR_SECONDAIRE (paletteActive->surSecondaire)
#define COUL_CONTOUR      (paletteActive->contour)
#define COUL_ATTENTION    0xFF9F0A   // Orange : avertissement (fixe, quel que soit le thème)

void        themeInit();                    // Styles + palette sauvegardée
void        themeAppliquer(uint8_t index);  // Change de palette
void        themeGraineTelephone(uint32_t graine);   // Couleur du fond d'écran du téléphone (thème « Téléphone »), toute tâche
void        themeTick();                    // Dans loop() : applique une couleur reçue du téléphone
uint32_t    themeTon(uint32_t graine, float ton, float chroma);   // Une couleur de la gamme tonale de la graine
void        themeBouton(lv_obj_t *obj);      // Bouton d'action tonal (rempli au repos)
void        themeAccentApp(uint32_t couleur);   // Accent de l'app ouverte (0 : celui du thème)
void        themeAdapter();                 // Après une rotation : marges et police à la nouvelle taille
void        themeCarte(lv_obj_t *obj);      // Style carte + surbrillance au focus
const char *themeOptions();
void        themeFocusCb(lv_group_t *g);    // Allume la ligne qui contient le widget sélectionné
void        themeLigneReglage(lv_obj_t *carte);   // Carte à un seul réglage : elle s'allume pour lui
lv_color_t  themeTeinteFocus();             // Fond d'une carte sélectionnée (teintée d'accent)

#endif
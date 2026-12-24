#ifndef KITJEU_H
#define KITJEU_H

#include <lvgl.h>

// =====================================================================
//  Kit graphique des jeux : style plat et coloré, commun aux six jeux.
//  Aplats vifs aux coins arrondis, avec une "lèvre" plus sombre en bas
//  qui donne du relief sans ombre (rapide à dessiner).
// =====================================================================

// Couleur assombrie : f = 0 noir, 255 la couleur d'origine
lv_color_t kitFonce(uint32_t couleur, uint8_t f);
uint16_t   kitFonce16(uint32_t couleur, uint8_t f);

// Barre du haut : pastille à la couleur du jeu (icône + score), record à droite (étoile + nombre).
// Renvoie la barre ; *score et *record reçoivent les labels des nombres.
lv_obj_t *kitBarre(lv_obj_t *contenu, uint32_t couleur, const char *icone,
                   lv_obj_t **score, lv_obj_t **record);

// Ce qui reste sous la barre pour le plateau, en pixels
int32_t kitHauteurPlateau(lv_obj_t *contenu, lv_obj_t *barre);

// Le plateau : un grand aplat arrondi, à la couleur de fond du jeu
lv_obj_t *kitPlateau(lv_obj_t *contenu, int32_t w, int32_t h, uint32_t fond);

// Une forme pleine, avec sa lèvre sombre en bas (levre = 0 : aucune)
lv_obj_t *kitForme(lv_obj_t *parent, int32_t w, int32_t h, uint32_t couleur,
                   int32_t rayon, int32_t levre);

// Le message par-dessus le plateau : une carte à la couleur du jeu.
// kitMessageTexte : 1re ligne en titre, le reste en dessous ; nullptr le cache.
lv_obj_t *kitMessage(lv_obj_t *plateau, uint32_t couleur);
void      kitMessageTexte(lv_obj_t *boite, const char *texte);

// Petite étiquette sombre posée sur le plateau (vent, angle, chrono...)
lv_obj_t *kitEtiquette(lv_obj_t *parent, const lv_font_t *police);

#endif

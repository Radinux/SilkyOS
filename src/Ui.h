#ifndef UI_H
#define UI_H

#include <lvgl.h>

// ---------- Pour main.cpp ----------
void uiInit();
void uiUpdate();

// ---------- Pour les apps ----------
// Ouvre une sous-page depuis une app. Moyen = retour à l'app, long = menu.
void uiOuvrirPage(const char *titre, void (*onCreate)(lv_obj_t *),
                  void (*onExit)());
void uiRecharger(); // Reconstruit l'écran courant
void uiFermerPage(); // Revient de la sous-page à son app (traité hors de tout callback)
void uiAlerte(const char *titre,
              const char *texte, bool flash = false);   // flash : tout l'écran clignote (alarme) // Alerte plein écran bloquante
// Notification du téléphone : rangée dans l'app Notifs. Appelable depuis n'importe quelle tâche
void uiNotifier(const char *app, const char *titre, const char *texte);
bool notifsNonLues();             // Point dans la barre d'état
bool uiPaysage();                 // L'écran est-il plus large que haut ?

// ---------- Gabarit : la place disponible et l'échelle de texte ----------
// L'écran est fixe (170 x 320), mais sa largeur et sa hauteur s'échangent avec la rotation :
// les mises en page se calculent d'après largeur / hauteur plutôt qu'avec des pixels en dur.
// uiPx(v) : pixels de référence (dalle de 170 px de petit côté, donc uiPx(v) == v aujourd'hui).
struct Gabarit {
  int32_t largeur, hauteur;       // Résolution actuelle (rotation comprise)
  int32_t court;                  // Petit côté : c'est lui qui fixe l'échelle
  bool    paysage;
  const lv_font_t *mini;          // Mentions, détails           (12 sur la dalle d'origine)
  const lv_font_t *texte;         // Texte courant, titres d'écran (14)
  const lv_font_t *titre;         // Valeurs, boutons             (20)
  const lv_font_t *grande;        // Titres d'alerte, logo        (28)
  const lv_font_t *geante;        // Heure, chrono, température   (48)
  const lv_font_t *icone;         // Icônes dans le texte         (20)
  const lv_font_t *iconeGrande;   // Icônes vedettes              (32)
  // Grands chiffres fins (Inter Display Light, chiffres de même largeur) : 0-9 : - et peu d'autres
  const lv_font_t *chiffres;      // Heure de l'horloge           (96, "0123456789:-" seulement)
  const lv_font_t *chiffresMoyens;// Température                  (64)
  const lv_font_t *chiffresPetits;// Minuteur, veille             (52)
  const lv_font_t *chiffresAnneau;// Dans un anneau (chrono...)   (40, 32 en paysage)
};
const Gabarit &uiGabarit();       // Recalculé tout seul quand la résolution change
int32_t uiPx(int32_t v);          // v pixels "de référence" → pixels réels
const char *uiVeilleOptions();    // "Jamais\n15 s\n..." pour un dropdown
bool uiEnVeille(); // En veille (écran éteint ou AOD) ? Pour ralentir la boucle

#endif
#include <Arduino.h>
#include <lvgl.h>
#include "../Ui.h"
#include "../Theme.h"
#include "../Langue.h"

// =====================================================================================
//  Notifs : les 6 dernières notifications reçues du téléphone (en mémoire, perdues au
//  redémarrage). Mises à jour en direct si l'app est ouverte ; sinon, un point dans la
//  barre d'état signale qu'il y en a de nouvelles.
// =====================================================================================

static const uint8_t NB_MAX = 6;

struct Notif {
  char     app[24];
  char     titre[48];
  char     texte[160];
  uint32_t quand;                       // millis() à la réception
};

static Notif   notifs[NB_MAX];
static uint8_t nb      = 0;
static bool    ouverte = false;
static bool    nonLues = false;

bool notifsNonLues() { return nonLues; }

// Appelée par la tâche de l'UI quand le bandeau s'affiche
void notifsMemoriser(const char *app, const char *titre, const char *texte) {
  memmove(&notifs[1], &notifs[0], sizeof(Notif) * (NB_MAX - 1));
  strlcpy(notifs[0].app, app, sizeof(notifs[0].app));
  strlcpy(notifs[0].titre, titre, sizeof(notifs[0].titre));
  strlcpy(notifs[0].texte, texte, sizeof(notifs[0].texte));
  notifs[0].quand = millis();
  if (nb < NB_MAX) nb++;
  if (ouverte) uiRecharger();
  else         nonLues = true;
}

static void age(char *dest, size_t taille, uint32_t quand) {
  uint32_t s = (millis() - quand) / 1000;
  if (s < 60)         strlcpy(dest, T("A l'instant", "Just now"), taille);
  else if (s < 3600)  snprintf(dest, taille, T("il y a %lu min", "%lu min ago"), (unsigned long)(s / 60));
  else if (s < 86400) snprintf(dest, taille, T("il y a %lu h", "%lu h ago"), (unsigned long)(s / 3600));
  else                snprintf(dest, taille, T("il y a %lu j", "%lu d ago"), (unsigned long)(s / 86400));
}

static lv_obj_t *creerTexte(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

static void effacerCb(lv_event_t *) {
  nb = 0;
  uiRecharger();
}

void notifsCreate(lv_obj_t *contenu) {
  ouverte = true;
  nonLues = false;

  if (nb == 0) {
    lv_obj_set_flex_align(contenu, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = creerTexte(contenu, uiGabarit().titre, COUL_TEXTE);
    lv_label_set_text(t, T("Aucune notification", "No notifications"));
    lv_obj_t *s = creerTexte(contenu, uiGabarit().mini, COUL_TEXTE_2);
    lv_obj_set_width(s, lv_pct(90));
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s, T("Celles du telephone s'affichent ici",
                           "Your phone's notifications show up here"));
    return;
  }

  for (uint8_t i = 0; i < nb; i++) {
    const Notif &n = notifs[i];
    lv_obj_t *carte = lv_button_create(contenu);    // Focusable : la molette fait défiler la liste
    lv_obj_set_size(carte, lv_pct(100), LV_SIZE_CONTENT);
    themeCarte(carte);
    lv_obj_set_flex_flow(carte, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(carte, uiPx(2), 0);
    lv_obj_add_flag(carte, LV_OBJ_FLAG_SCROLL_ON_FOCUS);

    lv_obj_t *haut = lv_obj_create(carte);
    lv_obj_remove_style_all(haut);
    lv_obj_set_size(haut, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(haut, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(haut, uiPx(6), 0);
    lv_obj_remove_flag(haut, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *app = creerTexte(haut, uiGabarit().mini, COUL_ACCENT);
    lv_label_set_text(app, n.app);
    lv_obj_set_flex_grow(app, 1);
    lv_label_set_long_mode(app, LV_LABEL_LONG_MODE_DOTS);
    char quand[24];
    age(quand, sizeof(quand), n.quand);
    lv_label_set_text(creerTexte(haut, uiGabarit().mini, COUL_TEXTE_2), quand);

    if (n.titre[0]) {
      lv_obj_t *titre = creerTexte(carte, uiGabarit().texte, COUL_TEXTE);
      lv_obj_set_width(titre, lv_pct(100));
      lv_label_set_long_mode(titre, LV_LABEL_LONG_MODE_DOTS);
      lv_label_set_text(titre, n.titre);
    }
    if (n.texte[0]) {
      lv_obj_t *texte = creerTexte(carte, uiGabarit().mini, COUL_TEXTE_2);
      lv_obj_set_width(texte, lv_pct(100));           // Passe à la ligne : tout le message
      lv_label_set_text(texte, n.texte);
    }
  }

  lv_obj_t *btn = lv_button_create(contenu);
  lv_obj_set_size(btn, lv_pct(100), LV_SIZE_CONTENT);
  themeCarte(btn);
  lv_obj_set_style_margin_top(btn, uiPx(4), 0);
  lv_obj_add_flag(btn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
  lv_obj_t *l = creerTexte(btn, uiGabarit().texte, COUL_ROUGE);
  lv_label_set_text_fmt(l, LV_SYMBOL_TRASH "  %s", T("Tout effacer", "Clear all"));
  lv_obj_center(l);
  lv_obj_add_event_cb(btn, effacerCb, LV_EVENT_CLICKED, nullptr);
}

void notifsExit() {
  ouverte = false;
}

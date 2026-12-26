#include <Arduino.h>
#include "../Langue.h"
#include "../Ui.h"
#include "../Theme.h"
#include "../Widgets.h"
#include "../Bluetooth.h"

// =====================================================================
//  Réglages > Bluetooth : les téléphones associés, le mode association
//  (60 s, avec le code à taper sur le téléphone) et "Oublier"
// =====================================================================
static lv_obj_t   *labelEtat, *labelNb, *panneau, *labelCode, *labelConsigne, *labelRestant;
static lv_obj_t   *btnAssocier, *labelAssocier, *labelOublier;
static lv_timer_t *timerBt = nullptr;
static bool        oublierArme = false;

static void majPage(lv_timer_t *) {
  bool co = btConnecte();
  lv_label_set_text(labelEtat, co ? T("Téléphone connecté", "Phone connected")
                                  : T("Aucun téléphone connecté", "No phone connected"));
  lv_obj_set_style_text_color(labelEtat, lv_color_hex(co ? COUL_VERT : COUL_TEXTE_2), 0);
  int n = btNbAssocies();
  if (n == 0) lv_label_set_text(labelNb, T("Aucun appareil associé", "No paired device"));
  else        lv_label_set_text_fmt(labelNb, T("%d appareil(s) associé(s)", "%d paired device(s)"), n);

  uint32_t restant = btAssociationRestant();
  int8_t   res     = btAssociationResultat();
  int32_t  code    = btCodeAssociation();
  bool visible = restant > 0 || res != 0;
  lv_obj_set_hidden(panneau, !visible);
  lv_obj_set_hidden(btnAssocier, restant > 0);
  if (!visible) return;

  const Gabarit &g = uiGabarit();
  lv_obj_set_style_text_font(labelCode, (code >= 0 && res == 0) ? g.chiffresAnneau : g.grande, 0);
  if (res == 1) {
    lv_label_set_text(labelCode, LV_SYMBOL_OK);
    lv_obj_set_style_text_color(labelCode, lv_color_hex(COUL_VERT), 0);
    lv_label_set_text(labelConsigne, T("Téléphone associé", "Phone paired"));
    lv_label_set_text(labelRestant, "");
  } else if (res == -1 && restant == 0) {
    lv_label_set_text(labelCode, LV_SYMBOL_CLOSE);
    lv_obj_set_style_text_color(labelCode, lv_color_hex(COUL_ROUGE), 0);
    lv_label_set_text(labelConsigne, T("Code refusé", "Wrong code"));
    lv_label_set_text(labelRestant, "");
  } else if (code >= 0 && res == 0) {
    lv_label_set_text_fmt(labelCode, "%03ld %03ld", (long)(code / 1000), (long)(code % 1000));
    lv_obj_set_style_text_color(labelCode, lv_color_hex(COUL_TEXTE), 0);
    lv_label_set_text(labelConsigne, T("Tape ce code sur le téléphone", "Enter this code on the phone"));
    lv_label_set_text_fmt(labelRestant, "%lu s", (unsigned long)restant);
  } else if (restant > 0) {
    lv_label_set_text(labelCode, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_color(labelCode, lv_color_hex(COUL_ACCENT), 0);
    lv_label_set_text(labelConsigne, res == -1 ? T("Code refusé : réessaie depuis l'app", "Wrong code: retry from the app")
                                               : T("Associe Silky depuis l'app Compagnon", "Pair Silky from the Companion app"));
    lv_label_set_text_fmt(labelRestant, T("Visible encore %lu s", "Visible for %lu s"), (unsigned long)restant);
  } else {
    lv_obj_set_hidden(panneau, true);           // Délai écoulé sans rien
  }
}

static void associerCb(lv_event_t *) {
  btAssociation(true);
  majPage(nullptr);
  lv_group_focus_obj(labelOublier ? lv_obj_get_parent(labelOublier) : nullptr);
}

// Double validation : 1er clic arme, 2e clic oublie, quitter le bouton désarme
static void oublierCb(lv_event_t *e) {
  if (lv_event_get_code(e) == LV_EVENT_DEFOCUSED) oublierArme = false;
  else if (!oublierArme) oublierArme = true;
  else { btOublierTout(); oublierArme = false; }
  lv_label_set_text(labelOublier, oublierArme ? T("Confirmer ?", "Confirm?")
                                              : T("Oublier les appareils", "Forget devices"));
  majPage(nullptr);
}

static lv_obj_t *texteCentre(lv_obj_t *parent, const lv_font_t *police, uint32_t couleur) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_width(l, lv_pct(100));
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(l, police, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(couleur), 0);
  return l;
}

void btPageCreate(lv_obj_t *c) {
  const Gabarit &g = uiGabarit();
  lv_obj_t *etat = creerCarte(c);
  lv_obj_set_flex_align(etat, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  labelEtat = texteCentre(etat, g.texte, COUL_TEXTE);
  labelNb   = texteCentre(etat, g.mini, COUL_TEXTE_2);

  // Le panneau d'association : code en grand, consigne, temps restant
  panneau = creerCadran(c);
  labelCode     = texteCentre(panneau, g.chiffresAnneau, COUL_TEXTE);
  labelConsigne = texteCentre(panneau, g.mini, COUL_TEXTE);
  labelRestant  = texteCentre(panneau, g.mini, COUL_TEXTE_2);
  lv_obj_set_style_pad_ver(panneau, uiPx(10), 0);

  btnAssocier = lv_button_create(c);
  lv_obj_set_size(btnAssocier, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btnAssocier);
  lv_obj_set_style_radius(btnAssocier, LV_RADIUS_CIRCLE, 0);
  labelAssocier = texteCentre(btnAssocier, g.texte, COUL_ACCENT);
  lv_label_set_text_fmt(labelAssocier, LV_SYMBOL_PLUS "  %s", T("Associer un téléphone", "Pair a phone"));
  lv_obj_add_event_cb(btnAssocier, associerCb, LV_EVENT_CLICKED, nullptr);

  lv_obj_t *btnOublier = lv_button_create(c);
  lv_obj_set_size(btnOublier, lv_pct(100), LV_SIZE_CONTENT);
  themeBouton(btnOublier);
  lv_obj_set_style_radius(btnOublier, LV_RADIUS_CIRCLE, 0);
  labelOublier = texteCentre(btnOublier, g.texte, COUL_ROUGE);
  lv_label_set_text(labelOublier, T("Oublier les appareils", "Forget devices"));
  lv_obj_add_event_cb(btnOublier, oublierCb, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(btnOublier, oublierCb, LV_EVENT_DEFOCUSED, nullptr);
  oublierArme = false;

  lv_obj_t *aide = texteCentre(c, g.mini, COUL_TEXTE_2);
  lv_label_set_text(aide, T("Seuls les téléphones associés peuvent se connecter à Silky.",
                            "Only paired phones can connect to Silky."));

  majPage(nullptr);
  timerBt = lv_timer_create(majPage, 250, nullptr);
}

void btPageExit() {
  btAssociation(false);                         // En quittant la page, on ferme la porte
  if (timerBt) { lv_timer_delete(timerBt); timerBt = nullptr; }
}

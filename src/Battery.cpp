#include <WiFi.h>
#include <Preferences.h>
#include "Battery.h"
#include "Radio.h"

// ---------- Matériel ----------
#define VBAT_MON         4        // GPIO4 = ADC1 : compatible avec le WiFi
#define RAPPORT_PONT     2.062f   // mV à la broche (calibrés par l'eFuse) → mV batterie : pont diviseur, recalé au multimètre (4,14 V)
// ---------- Détection de l'USB ----------
// Aucune broche ne signale l'USB (TP4056 seul) : GPIO4 lit ~4,2 à 4,55 V sur USB, la batterie
// jamais plus de 4,2 V. Brancher ou débrancher fait sauter la mesure d'environ 450 mV.
#define SEUIL_USB        4.25f    // Au-delà : forcément l'USB
#define PLANCHER_USB     4.15f    // En dessous, plus d'USB possible
#define SAUT_USB         0.15f    // Saut brusque (en 1 s) que la consommation ne peut pas expliquer

// ---------- Compensation de la charge ----------
// La tension chute sous la consommation (résistance interne + protection + fils) :
// on estime le courant d'après ce qui est allumé, et on remonte à la tension à vide.
#define R_INTERNE_MOHM   200      // LiPo 800 mAh, circuit de protection et fils compris

// ---------- Réglages de la mesure ----------
#define NB_ECHANTILLONS  32       // Moyenne sur 32 lectures pour gommer le bruit de l'ADC
#define PERIODE_MS       200      // 5 mesures par seconde
#define ALPHA            0.2f     // Lissage : 20 % de nouveau à chaque mesure (~1 s de constante de temps)

#define STABILISATION_MS 5000     // Après débranchement USB : attente avant de figer un %
#define BAISSE_CONFIRMEE 25       // Baisse maintenue 25 mesures (5 s) avant de descendre d'1 %
#define HAUSSE_FRANCHE   5        // On ne remonte que pour +5 % d'un coup (après une recharge...)

// ---------- Courbe LiPo à vide (V → %) ----------
// Courbe type d'une LiPo au repos ; 0 % calé là où la 3,3 V de l'ATS décroche.
struct PointCourbe { float volts; int pct; };

static const PointCourbe courbe[] = {
  { 3.50f,   0 },
  { 3.61f,   5 },
  { 3.69f,  10 },
  { 3.73f,  20 },
  { 3.77f,  30 },
  { 3.80f,  40 },
  { 3.84f,  50 },
  { 3.87f,  60 },
  { 3.95f,  70 },
  { 4.02f,  80 },
  { 4.08f,  85 },
  { 4.11f,  90 },
  { 4.15f,  95 },
  { 4.19f, 100 },
};
static const int NB_POINTS = sizeof(courbe) / sizeof(courbe[0]);

// ---------- État ----------
static float    volts        = 0;     // Tension lissée, mesurée aux bornes
static float    vVide        = 0;     // Tension lissée, ramenée à vide (sert au %)
static uint32_t derniereMes  = 0;
static int      pctAffiche   = -1;    // -1 = pas encore figé
static uint32_t finUsb       = 0;     // Instant du débranchement USB
static int      compteBaisse = 0;

// Historique brut (2 min) pour mettre au point la détection de l'USB
#define NB_HISTO 600
static uint16_t histo[NB_HISTO];
static uint16_t posHisto = 0;
static uint16_t nbMesures = 0;
static bool     usb = false;
static uint8_t  sousPlancher = 0;

// ---------- Estimation de la charge ----------
// Sur USB la tension ne dit plus rien (TP4056 seul, sans broche d'état) : on part du niveau
// au branchement et on ajoute le temps × vitesse de charge. La vitesse est réapprise à chaque
// débranchement, d'après le vrai niveau mesuré une fois la tension stabilisée.
#define VITESSE_DEFAUT   0.8f     // %/min (800 mAh, ~400 mA en charge à courant constant)
#define PALIER_CV        80       // Au-delà, le TP4056 passe à tension constante : plus lent
#define RALENTI_CV       2.5f
static float    vitesseCharge = VITESSE_DEFAUT;
static int      pctAvantCharge = -1;  // -1 = branché au démarrage, niveau de départ inconnu
static uint32_t debutCharge    = 0;
static bool     apprendre      = false;   // Une charge vient de finir : apprendre au prochain % figé

static int estimerCharge(int depart, float minutes) {
  float p = depart;
  if (p < PALIER_CV) {
    float jusquAuPalier = (PALIER_CV - p) / vitesseCharge;
    if (minutes <= jusquAuPalier) return (int)(p + minutes * vitesseCharge);
    minutes -= jusquAuPalier;
    p = PALIER_CV;
  }
  p += minutes * vitesseCharge / RALENTI_CV;
  return p > 100 ? 100 : (int)p;
}

static void apprendreVitesse(int pctApres) {
  float minutes = (finUsb - debutCharge) / 60000.0f;
  int   gain    = pctApres - pctAvantCharge;
  if (minutes < 10 || gain < 10 || pctApres > PALIER_CV) return;   // Trop court, ou palier atteint
  float v = gain / minutes;
  if (v < 0.2f || v > 3.0f) return;                                 // Mesure aberrante
  vitesseCharge = v;
  Preferences p;
  p.begin("batterie", false);
  p.putFloat("vitesse", v);
  p.end();
  Serial.printf("[Batterie] Vitesse de charge apprise : %.2f %%/min\n", v);
}

// Moyenne (V) de n mesures, en partant de `recul` mesures en arrière
static float moyenneHisto(int recul, int n) {
  uint32_t s = 0;
  for (int i = 0; i < n; i++) s += histo[(posHisto + NB_HISTO - 1 - recul - i) % NB_HISTO];
  return s / (float)n / 1000.0f;
}

// USB branché ? Hôte USB vu par la puce, tension impossible pour une batterie, ou saut brusque
static bool detecterUsb(float v) {
  if (HWCDC::isPlugged() || v >= SEUIL_USB) { sousPlancher = 0; return true; }
  if (nbMesures >= 15) {                     // Moyenne de la dernière seconde contre celle d'il y a 2 s
    float saut = moyenneHisto(0, 5) - moyenneHisto(10, 5);
    if (saut >= SAUT_USB)  return true;
    if (saut <= -SAUT_USB) return false;
  }
  if (usb && v < PLANCHER_USB) {             // Débranchement raté : on finit par le voir
    if (++sousPlancher >= 25) { sousPlancher = 0; return false; }
  } else sousPlancher = 0;
  return usb;
}

// ---------- Outils ----------
static float mesurer() {
  uint32_t somme = 0;
  for (int i = 0; i < NB_ECHANTILLONS; i++) somme += analogReadMilliVolts(VBAT_MON);
  return (float)somme / NB_ECHANTILLONS * RAPPORT_PONT / 1000.0f;
}

// Courant tiré de la batterie (mA), estimé d'après ce qui est allumé
static int courantEstime() {
  uint32_t cpu = getCpuFrequencyMhz();
  int i = cpu >= 240 ? 104 : cpu >= 160 ? 94 : 84;        // ESP32-S3, PSRAM, BLE, écran : recalé sur l'AOD (≈ 90 mA mesurés)
  i += ledcRead(0) * 40 / 255;                              // Rétroéclairage
  if (radioEstAllumee()) i += 25 + 15 + radioVolume() / 2;  // SI4732, ampli
  if (WiFi.getMode() != WIFI_MODE_NULL) i += 90;
  return i;
}

static float aVide(float v) { return v + courantEstime() * R_INTERNE_MOHM / 1e6f; }

// Interpolation linéaire sur la courbe de décharge
static int pourcentageDe(float v) {
  if (v <= courbe[0].volts)             return 0;
  if (v >= courbe[NB_POINTS - 1].volts) return 100;

  for (int i = 1; i < NB_POINTS; i++) {
    if (v < courbe[i].volts) {
      const PointCourbe &a = courbe[i - 1];
      const PointCourbe &b = courbe[i];
      return a.pct + (int)((v - a.volts) * (b.pct - a.pct) / (b.volts - a.volts));
    }
  }
  return 100;
}

// ---------- API ----------
void batteryInit() {
  volts = mesurer();
  vVide = aVide(volts);
  derniereMes = millis();
  usb = HWCDC::isPlugged() || volts >= SEUIL_USB;
  if (!usb) pctAffiche = pourcentageDe(vVide);                  // Au boot : valeur directe

  Preferences p;
  if (p.begin("batterie", true)) {
    vitesseCharge = p.getFloat("vitesse", VITESSE_DEFAUT);
    p.end();
  }
}

void batteryHistorique() {
  Serial.printf("[Batterie] %d mesures (200 ms), de la plus ancienne a la plus recente, en mV :\n", NB_HISTO);
  for (int i = 0; i < NB_HISTO; i++) {
    Serial.printf("%u%c", histo[(posHisto + i) % NB_HISTO], (i % 20 == 19) ? '\n' : ' ');
  }
}

void batteryDiagnostic() {
  uint32_t brut = 0, mv = 0;
  for (int i = 0; i < NB_ECHANTILLONS; i++) { brut += analogRead(VBAT_MON); mv += analogReadMilliVolts(VBAT_MON); }
  brut /= NB_ECHANTILLONS; mv /= NB_ECHANTILLONS;
  Serial.printf("[Batterie] brut %u, broche %u mV, ancien calcul %.3f V, nouveau %.3f V\n",
                brut, mv, brut * 1.702f / 1000, mv * RAPPORT_PONT / 1000);
  Serial.printf("[Batterie] courant estime %d mA, a vide %.3f V, %d %%%s\n",
                courantEstime(), vVide, batteryPercent(), batteryOnUsb() ? " (USB)" : "");
}

void batteryTick() {
  if (millis() - derniereMes < PERIODE_MS) return;
  derniereMes = millis();

  float v = mesurer();
  histo[posHisto] = (uint16_t)(v * 1000);
  posHisto = (posHisto + 1) % NB_HISTO;
  if (nbMesures < NB_HISTO) nbMesures++;
  bool usbAvant = usb;
  bool usbMaint = usb = detecterUsb(v);

  if (usbAvant != usbMaint) {
    if (usbMaint) {                  // On vient de brancher : niveau de départ de la charge
      pctAvantCharge = batteryPercent();
      debutCharge    = millis();
    }
    apprendre = !usbMaint && pctAvantCharge >= 0;
    // Branchement ou débranchement : on suit immédiatement
    volts = v;
    vVide = aVide(v);
    if (!usbMaint) {                 // On vient de débrancher
      finUsb = millis();
      pctAffiche = -1;               // On attendra que la tension se stabilise
    }
    compteBaisse = 0;
    return;
  }

  volts += ALPHA * (v - volts);      // Lissage exponentiel
  vVide += ALPHA * (aVide(v) - vVide);
  if (usbMaint) return;              // Sur USB, le niveau batterie n'est pas lisible

  int mesure = pourcentageDe(vVide);

  // Pas encore de valeur figée : on attend la fin de la stabilisation
  if (pctAffiche < 0) {
    if (millis() - finUsb >= STABILISATION_MS) {
      pctAffiche = mesure;
      if (apprendre) { apprendre = false; apprendreVitesse(mesure); }
    }
    return;
  }

  // Remontée : seulement si elle est franche (évite le yoyo quand la charge diminue)
  if (mesure >= pctAffiche + HAUSSE_FRANCHE) {
    pctAffiche = mesure;
    compteBaisse = 0;
    return;
  }

  // Baisse : seulement si elle dure (un pic de WiFi ne suffit pas)
  if (mesure < pctAffiche) {
    if (++compteBaisse >= BAISSE_CONFIRMEE) {
      pctAffiche--;                  // Une marche à la fois, en douceur
      compteBaisse = 0;
    }
  } else {
    compteBaisse = 0;
  }
}

float batteryVolts() { return volts; }

bool batteryOnUsb() { return usb; }

int batteryChargeEstimee() {
  if (!usb || pctAvantCharge < 0) return -1;
  return estimerCharge(pctAvantCharge, (millis() - debutCharge) / 60000.0f);
}

int batteryPercent() {
  // Pendant la stabilisation, on donne quand même une estimation
  return pctAffiche >= 0 ? pctAffiche : pourcentageDe(vVide);
}
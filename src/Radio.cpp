#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <SI4735.h>
#include "Config.h"
#include "Radio.h"
#include <lvgl.h>
#include "Display.h"
#include "Storage.h"

static SI4735   rx;
static bool     allumee   = false;
static bool     charge    = false;
static uint16_t frequence = 10000;       // 100,0 MHz par défaut
static uint8_t  volume    = 30;
static bool     faible    = false;       // Mode signal faible
static char     nomStation[9] = "";      // Le nom RDS fait 8 caractères au maximum
static char     texteRds[65]  = "";      // Le texte RDS, 64 au maximum
static uint8_t  rssi, snr;
static bool     stereo;

// Recherche et scan
enum Mode : uint8_t { LIBRE, CHERCHE, SCAN };
static Mode     mode = LIBRE;
static int8_t   sens;
static uint16_t depart, candidat;        // Point de départ ; meilleure station vue (0 : aucune)
static uint8_t  rssiCandidat;
static uint16_t indexScan;
static uint8_t  spectre[RADIO_NB_CANAUX];
static uint8_t  snrScan[RADIO_NB_CANAUX];
static uint16_t stations[RADIO_MAX_STATIONS];
static uint8_t  nbStations;
static uint16_t favoris[RADIO_MAX_FAVORIS];
static uint8_t  nbFavoris;

// Noms RDS appris en écoutant : la liste des stations les affiche
struct NomConnu { uint16_t f; char nom[9]; };
static const uint8_t MAX_NOMS = 24;
static NomConnu noms[MAX_NOMS];
static uint8_t  nbNoms;
static bool     nomsModifies;
static char     nomPrecedent[9];
static uint8_t  nomStable;               // Lectures identiques d'affilée
static uint8_t  compteurMesure;

// ---------- NVS ----------
static void charger() {
  if (charge) return;
  Preferences p;
  p.begin("radio", true);
  frequence  = p.getUShort("freq", 10000);
  volume     = p.getUChar("vol", 30);
  faible     = p.getBool("faible", false);
  nbFavoris  = p.getBytes("fav", favoris, sizeof(favoris)) / sizeof(uint16_t);
  nbStations = p.getBytes("st", stations, sizeof(stations)) / sizeof(uint16_t);
  nbNoms     = p.getBytes("noms", noms, sizeof(noms)) / sizeof(NomConnu);
  if (p.getBytes("spec", spectre, sizeof(spectre)) != sizeof(spectre)) memset(spectre, 0, sizeof(spectre));
  p.end();
  if (frequence < RADIO_F_MIN || frequence > RADIO_F_MAX) frequence = 10000;
  charge = true;
}

void radioSauver() {
  // Appelée en quittant l'app, pas à chaque cran : on ménage la flash
  Preferences p;
  p.begin("radio", false);
  p.putUShort("freq", frequence);
  p.putUChar("vol", volume);
  if (nomsModifies) p.putBytes("noms", noms, nbNoms * sizeof(NomConnu));
  p.end();
  nomsModifies = false;
}

static void sauverScan() {
  Preferences p;
  p.begin("radio", false);
  p.putBytes("st", stations, nbStations * sizeof(uint16_t));
  p.putBytes("spec", spectre, sizeof(spectre));
  p.end();
}

// ---------- Réglages de réception ----------
static void appliquerSignal() {
  // Le mélange stéréo/mono suit le niveau du signal : seuils à 127 dBµV = toujours mono.
  // (setFmStereoOff/On de la bibliothèque sont vides : on règle les propriétés nous-mêmes.)
  // Les deux jeux de propriétés, selon la génération de puce ; valeurs d'usine 49 et 30
  uint8_t seuilStereo = faible ? 127 : 49, seuilMono = faible ? 127 : 30;
  rx.setFmBlendRssiStereoThreshold(seuilStereo);
  rx.setFmBLendRssiMonoThreshold(seuilMono);
  rx.setFmBlendStereoThreshold(seuilStereo);
  rx.setFmBlendMonoThreshold(seuilMono);
  rx.setAutomaticGainControl(faible ? 1 : 0, 0);  // Faible : AGC coupé, atténuation nulle = gain maximal
}

// Seuils d'une "vraie" station : plus bas en mode signal faible
static bool estStation(uint8_t r, uint8_t s) {
  return faible ? (s >= 5 && r >= 8) : (s >= 9 && r >= 16);
}

// ---------- Marche / arrêt ----------
bool radioAllumer() {
  if (allumee) return true;
  charger();

  // 1. Ampli coupé pendant tout le démarrage : pas de "clac" dans les écouteurs
  pinMode(AMP_EN_PIN, OUTPUT);
  digitalWrite(AMP_EN_PIN, LOW);

  // 2. Bus I2C, puis on cherche la puce (son adresse dépend du câblage : 0x11 ou 0x63)
  Wire.begin(SI_I2C_SDA, SI_I2C_SCL);
  if (!rx.getDeviceI2CAddress(SI_RESET_PIN)) {
    Serial.println("[Radio] SI4732 introuvable");
    return false;
  }

  // 3. Démarrage en FM
  // Horloge externe : la référence vient de l'ESP32 (radioHorlogeInit) par un fil sur la
  // patte 13 (RCLK), le quartz d'origine est retiré. Prédiviseur 1, référence SI_RCLK_HZ
  rx.setRefClock(SI_RCLK_HZ);
  rx.setRefClockPrescaler(1);
  rx.setup(SI_RESET_PIN, 0, 0, SI473X_ANALOG_AUDIO, XOSCEN_RCLK);   // FM, sortie analogique
  rx.setAudioMuteMcuPin(AUDIO_MUTE_PIN);        // La bibliothèque gère le mute matériel
  rx.setFM(RADIO_F_MIN, RADIO_F_MAX, frequence, RADIO_PAS);
  rx.setFMDeEmphasis(1);                        // 50 µs : la norme européenne
  rx.RdsInit();
  rx.setRdsConfig(1, 2, 2, 2, 2);               // RDS actif, tolérance d'erreurs moyenne
  rx.setVolume(volume);
  appliquerSignal();
  rx.setHardwareAudioMute(false);

  // 4. L'ampli en DERNIER, une fois tout le reste en place
  delay(50);
  digitalWrite(AMP_EN_PIN, HIGH);

  nomStation[0] = texteRds[0] = '\0';
  rssi = snr = 0;
  stereo = false;
  allumee = true;
  Serial.printf("[Radio] Allumee sur %u.%u MHz\n", frequence / 100, (frequence / 10) % 10);
  return true;
}

void radioEteindre() {
  if (!allumee) return;
  radioArreterRecherche();
  digitalWrite(AMP_EN_PIN, LOW);                // L'ampli en PREMIER : extinction silencieuse
  rx.setHardwareAudioMute(true);
  rx.powerDown();                               // La puce ne consomme presque plus rien
  allumee = false;
  rssi = snr = 0;
  stereo = false;
  Serial.println("[Radio] Eteinte");
}

bool radioEstAllumee() { return allumee; }

// ---------- Réglages ----------
static void accorder(uint16_t f) {
  frequence = f;
  nomStation[0] = texteRds[0] = '\0';           // Nouvelle station : l'ancien nom ne vaut plus
  nomPrecedent[0] = '\0';
  nomStable = 0;
  if (allumee) {
    rx.setFrequency(f);                         // Bloque ~30 ms le temps de l'accord
    rx.RdsInit();                               // On vide les restes RDS de l'ancienne station
  }
}

void radioSetFrequence(uint16_t f) {
  charger();
  if (mode != LIBRE) {                          // L'utilisateur reprend la main
    mode = LIBRE;
    if (allumee) rx.setAudioMute(false);
  }
  f = constrain(f, RADIO_F_MIN, RADIO_F_MAX);
  if (f != frequence) accorder(f);
}

uint16_t radioFrequence() { charger(); return frequence; }

void radioSetVolume(uint8_t v) {
  charger();
  volume = v > 63 ? 63 : v;
  if (allumee) rx.setVolume(volume);
}

uint8_t radioVolume() { charger(); return volume; }

void radioSetSignalFaible(bool actif) {
  charger();
  faible = actif;
  if (allumee) appliquerSignal();
  Preferences p;
  p.begin("radio", false);
  p.putBool("faible", faible);
  p.end();
}

bool radioSignalFaible() { charger(); return faible; }

// ---------- Mesures ----------
uint8_t radioRssi()   { return rssi; }
uint8_t radioSnr()    { return snr; }
bool    radioStereo() { return stereo && !faible; }
const char *radioNomStation() { return nomStation; }
const char *radioTexte()      { return texteRds; }

static void mesurer() {
  rx.getCurrentReceivedSignalQuality();
  rssi   = rx.getCurrentRSSI();
  snr    = rx.getCurrentSNR();
  stereo = rx.getCurrentPilot();
}

const char *radioNomConnu(uint16_t f) {
  charger();
  for (uint8_t i = 0; i < nbNoms; i++) if (noms[i].f == f) return noms[i].nom;
  return "";
}

static void retenirNom(uint16_t f, const char *nom) {
  for (uint8_t i = 0; i < nbNoms; i++) {
    if (noms[i].f != f) continue;
    if (strcmp(noms[i].nom, nom) != 0) { strlcpy(noms[i].nom, nom, sizeof(noms[i].nom)); nomsModifies = true; }
    return;
  }
  if (nbNoms == MAX_NOMS) {                     // Plein : on oublie le plus ancien
    memmove(noms, noms + 1, (MAX_NOMS - 1) * sizeof(NomConnu));
    nbNoms--;
  }
  noms[nbNoms].f = f;
  strlcpy(noms[nbNoms].nom, nom, sizeof(noms[nbNoms].nom));
  nbNoms++;
  nomsModifies = true;
}

// Caractères affichables seulement (le RDS reçu peut être bruité), espaces en trop retirés
static void nettoyer(char *dst, size_t taille, const char *src) {
  size_t n = 0;
  for (size_t i = 0; src[i] && src[i] != '\r' && n + 1 < taille; i++) {
    char c = (src[i] >= ' ' && src[i] <= '~') ? src[i] : ' ';
    if (c == ' ' && (n == 0 || dst[n - 1] == ' ')) continue;
    dst[n++] = c;
  }
  while (n > 0 && dst[n - 1] == ' ') n--;
  dst[n] = '\0';
}

static void lireRds() {
  rx.getRdsStatus();
  if (!(rx.getRdsReceived() && rx.getRdsSync() && rx.getRdsSyncFound())) return;

  const char *nom = rx.getRdsStationName();
  if (nom) {
    char propre[9];
    nettoyer(propre, sizeof(propre), nom);
    if (propre[0]) {
      strcpy(nomStation, propre);
      // Lu plusieurs fois à l'identique : c'est bien le nom de la station, on le retient
      if (strcmp(propre, nomPrecedent) == 0) {
        if (nomStable < 255 && ++nomStable == 6) retenirNom(frequence, propre);
      } else {
        strcpy(nomPrecedent, propre);
        nomStable = 0;
      }
    }
  }
  const char *texte = rx.getRdsText2A();
  if (texte) {
    char propre[65];
    nettoyer(propre, sizeof(propre), texte);
    if (strlen(propre) >= 3) strcpy(texteRds, propre);
  }
}

// ---------- Recherche et scan ----------
void radioChercher(int8_t s) {
  charger();
  if (!allumee) return;
  mode = CHERCHE;
  sens = s > 0 ? 1 : -1;
  depart = frequence;
  candidat = 0;
  rx.setAudioMute(true);
  uint16_t f = frequence + sens * RADIO_PAS;
  if (f > RADIO_F_MAX) f = RADIO_F_MIN;
  if (f < RADIO_F_MIN) f = RADIO_F_MAX;
  accorder(f);
}

void radioScanner() {
  charger();
  if (!allumee) return;
  mode = SCAN;
  depart = frequence;
  indexScan = 0;
  rx.setAudioMute(true);
  accorder(RADIO_F_MIN);
}

void radioArreterRecherche() {
  if (mode == LIBRE) return;
  if (mode == SCAN) accorder(depart);
  mode = LIBRE;
  if (allumee) rx.setAudioMute(false);
}

bool radioRechercheEnCours() { return mode == CHERCHE; }
bool radioScanEnCours()      { return mode == SCAN; }
int  radioScanProgres()      { return mode == SCAN ? indexScan * 1000 / RADIO_NB_CANAUX : 0; }
const uint8_t *radioSpectre() { charger(); return spectre; }

uint8_t radioStations(uint16_t *f, uint8_t max) {
  charger();
  uint8_t n = min(max, nbStations);
  memcpy(f, stations, n * sizeof(uint16_t));
  return n;
}

static void finRecherche(uint16_t f) {
  if (f != frequence) accorder(f);
  mode = LIBRE;
  rx.setAudioMute(false);
}

// Un pas de recherche : la fréquence accordée au pas précédent est mesurée, puis on avance.
// On ne s'arrête pas au premier canal qui passe le seuil, mais au sommet du pic
static void pasRecherche() {
  mesurer();
  if (estStation(rssi, snr)) {
    if (candidat == 0 || rssi > rssiCandidat) { candidat = frequence; rssiCandidat = rssi; }
  } else if (candidat) {
    finRecherche(candidat);                     // Le pic est passé : on revient à son sommet
    return;
  }
  uint16_t f = frequence + sens * RADIO_PAS;
  if (f > RADIO_F_MAX) f = RADIO_F_MIN;
  if (f < RADIO_F_MIN) f = RADIO_F_MAX;
  if (f == depart) { finRecherche(candidat ? candidat : depart); return; }   // Tour complet
  accorder(f);
}

static void pasScan() {
  mesurer();
  spectre[indexScan] = max<uint8_t>(1, rssi);   // 0 = pas encore scanné
  snrScan[indexScan] = snr;
  if (++indexScan < RADIO_NB_CANAUX) {
    accorder(RADIO_F_MIN + indexScan * RADIO_PAS);
    return;
  }
  // Fin : une station = un canal au-dessus des seuils et plus fort que ses voisins
  nbStations = 0;
  for (uint16_t i = 0; i < RADIO_NB_CANAUX && nbStations < RADIO_MAX_STATIONS; i++) {
    uint8_t avant = i > 0 ? spectre[i - 1] : 0, apres = i + 1 < RADIO_NB_CANAUX ? spectre[i + 1] : 0;
    if (estStation(spectre[i], snrScan[i]) && spectre[i] >= avant && spectre[i] > apres) {
      stations[nbStations++] = RADIO_F_MIN + i * RADIO_PAS;
    }
  }
  sauverScan();
  mode = LIBRE;
  accorder(depart);
  rx.setAudioMute(false);
  Serial.printf("[Radio] Scan : %u stations\n", nbStations);
}

// ---------- Favoris ----------
bool radioEstFavori(uint16_t f) {
  charger();
  for (uint8_t i = 0; i < nbFavoris; i++) if (favoris[i] == f) return true;
  return false;
}

void radioBasculerFavori(uint16_t f) {
  charger();
  uint8_t i = 0;
  while (i < nbFavoris && favoris[i] != f) i++;
  if (i < nbFavoris) {                          // Déjà favori : on le retire
    memmove(favoris + i, favoris + i + 1, (nbFavoris - i - 1) * sizeof(uint16_t));
    nbFavoris--;
  } else {
    if (nbFavoris == RADIO_MAX_FAVORIS) return;
    uint8_t j = nbFavoris++;                    // Rangés par fréquence
    while (j > 0 && favoris[j - 1] > f) { favoris[j] = favoris[j - 1]; j--; }
    favoris[j] = f;
  }
  Preferences p;
  p.begin("radio", false);
  p.putBytes("fav", favoris, nbFavoris * sizeof(uint16_t));
  p.end();
}

uint8_t radioFavoris(uint16_t *f, uint8_t max) {
  charger();
  uint8_t n = min(max, nbFavoris);
  memcpy(f, favoris, n * sizeof(uint16_t));
  return n;
}

// ---------- Horloge de référence ----------
// Le quartz d'origine démarre mal : l'ESP32 fournit l'horloge (LEDC sur le quartz 40 MHz, canal 2 =
// timer 1 ; le canal 0 du rétroéclairage reste sur le timer 0). 32 768 Hz demanderait un diviseur
// fractionnaire : une période sur deux plus longue de 25 ns, que la PLL de la radio multiplie par
// ~3000 (±80 kHz de « décalage », station qui dérive). 32 000 Hz = 40 MHz / 1250 exactement, et
// la puce accepte toute référence entre 31 130 et 34 406 Hz si on la lui annonce (REFCLK_FREQ)
void radioHorlogeInit() {
  double f = ledcSetup(2, SI_RCLK_HZ, 1);   // 1 bit : rapport cyclique 50 %
  ledcAttachPin(SI_RCLK_PIN, 2);
  ledcWrite(2, 1);
  Serial.printf("[Radio] Horloge %.1f Hz sur GPIO%d\n", f, SI_RCLK_PIN);
}

// ---------- Diagnostic (port série, commande 'f') ----------
static void afficherRsq(const char *quoi) {
  rx.getCurrentReceivedSignalQuality();
  Serial.printf("  %s : RSSI %u dBuV, SNR %u dB, valide %d, pilote %d, multitrajet %u, decalage %d, AFC en butee %d\n",
                quoi, rx.getCurrentRSSI(), rx.getCurrentSNR(), rx.getCurrentValidChannel(), rx.getCurrentPilot(),
                rx.getCurrentMultipath(), (int8_t)rx.getCurrentSignedFrequencyOffset(), rx.getCurrentAfcRailIndicator());
}

void radioDiagnostic() {
  bool etaitAllumee = allumee;
  Serial.println("[Radio] ===== Diagnostic =====");
  if (mode != LIBRE) radioArreterRecherche();
  if (!allumee && !radioAllumer()) { Serial.println("  Puce introuvable sur le bus I2C"); return; }

  rx.getFirmware();
  Serial.printf("  Puce : Si47%02u, firmware %c.%c, revision %c\n", rx.getFirmwarePN(),
                rx.getFirmwareFWMAJOR(), rx.getFirmwareFWMINOR(), rx.getFirmwareCHIPREV());
  rx.getStatus(0, 1);
  Serial.printf("  Demande %u.%02u MHz, puce accordee sur %u.%02u MHz, condensateur d'accord %u, erreur %d\n",
                frequence / 100, frequence % 100, rx.getFrequency() / 100, rx.getFrequency() % 100,
                rx.getAntennaTuningCapacitor(), rx.getStatusError());
  rx.getAutomaticGainControl();
  Serial.printf("  AGC %s, indice de gain %u, mode signal faible %d\n", rx.isAgcEnabled() ? "auto" : "force",
                rx.getAgcGainIndex(), faible);
  afficherRsq("Maintenant");

  // Balayage : le niveau de chaque canal, son coupé
  rx.setAudioMute(true);
  uint16_t depart = frequence;
  uint8_t  rMax = 0, sMax = 0, nonNuls = 0;
  uint16_t fMax = 0;
  uint32_t somme = 0;
  for (uint16_t f = RADIO_F_MIN; f <= RADIO_F_MAX; f += RADIO_PAS) {
    rx.setFrequency(f);
    rx.getCurrentReceivedSignalQuality();
    uint8_t r = rx.getCurrentRSSI(), s = rx.getCurrentSNR();
    somme += r;
    if (r) nonNuls++;
    if (r > rMax) { rMax = r; fMax = f; }
    if (s > sMax) sMax = s;
    if (r >= 10 || s >= 5) Serial.printf("    %u.%u MHz : RSSI %u, SNR %u\n", f / 100, (f / 10) % 10, r, s);
  }
  Serial.printf("  Bande : RSSI max %u (%u.%u MHz), moyen %lu, canaux non nuls %u/%u, SNR max %u\n",
                rMax, fMax / 100, (fMax / 10) % 10, (unsigned long)(somme / RADIO_NB_CANAUX), nonNuls, RADIO_NB_CANAUX, sMax);
  rx.setFrequency(depart);
  rx.RdsInit();
  rx.setAudioMute(false);
  afficherRsq("Retour");
  if (!etaitAllumee) radioEteindre();
  Serial.println("[Radio] ===== Fin =====");
}

// ---------- Brouillage (port série, commande 'b') ----------
// Silky se brouille-t-il lui-même ? Même canal, sans réaccorder, dans plusieurs états
static void mesurerEtat(const char *etat, bool redessiner) {
  uint32_t r = 0, s = 0;
  uint8_t  sMin = 255, sMax = 0;
  for (int i = 0; i < 20; i++) {
    if (redessiner) { lv_obj_invalidate(lv_screen_active()); lv_refr_now(NULL); }
    else delay(50);
    rx.getCurrentReceivedSignalQuality();
    uint8_t sn = rx.getCurrentSNR();
    r += rx.getCurrentRSSI(); s += sn;
    if (sn < sMin) sMin = sn;
    if (sn > sMax) sMax = sn;
  }
  Serial.printf("  %-28s RSSI %2lu dBuV, SNR moyen %2lu dB (%u a %u)\n", etat,
                (unsigned long)(r / 20), (unsigned long)(s / 20), sMin, sMax);
}

void radioBrouillage() {
  if (!allumee || mode != LIBRE) { Serial.println("[Radio] Allume la radio sur une station d'abord"); return; }
  Serial.printf("[Radio] ===== Brouillage sur %u.%02u MHz =====\n", frequence / 100, frequence % 100);
  Serial.printf("  %-28s RSSI %2u dBuV, SNR %2u dB\n", "App en marche (derniere)", rssi, snr);
  mesurerEtat("Ecran qui redessine", true);
  mesurerEtat("Ecran fige", false);
  displaySetBrightness(0);
  mesurerEtat("Ecran fige + eclairage coupe", false);
  uint32_t cpu = getCpuFrequencyMhz();
  setCpuFrequencyMhz(80);
  mesurerEtat("... + CPU a 80 MHz", false);
  setCpuFrequencyMhz(cpu);
  displaySetBrightness(reglages.luminosite);
  Serial.println("[Radio] ===== Fin =====");
}

// ---------- Boucle ----------
void radioTick() {
  if (!allumee) return;
  switch (mode) {
    case CHERCHE: pasRecherche(); return;
    case SCAN:    pasScan();      return;
    case LIBRE:   break;
  }
  lireRds();
  if (++compteurMesure >= 10) { compteurMesure = 0; mesurer(); }
}

# ATS big : schéma de principe

Récepteur AM/FM/OC/SSB conçu pour SilkyOS. Carte assemblée par JLCPCB : les références
`Cxxxx` sont celles du catalogue LCSC/JLCPCB, vérifiées le 23/12/2026 (stock à revérifier
avant la commande).

## Les leçons de l'ATS-Mini

- Plus de quartz pour la radio : l'ESP32 fournit l'horloge de référence (32 000 Hz, déjà
  éprouvée en 0.21 sur GPIO14 de l'ATS actuel).
- Antenne sur un connecteur u.FL, puis pigtail vers une SMA vissée dans le boîtier : la carte
  ne prend jamais d'effort. Protection ESD juste derrière le u.FL.
- Composants passifs en 0603 au minimum, points de test sur les signaux importants
  (RCLK, I2S, I2C, 3V3, VSYS, BAT).

## Blocs

```
USB-C ──► BQ24074 ──► VSYS ──┬──► TPS63020 ──► 3V3 ──► ESP32-S3, SI4732, écran, carte SD
           │                 │       ▲ EN (verrou marche)      └──► LDO 1,8 V ──► DVDD du DAC
          18650              └──► SPKVDD du TLV320DAC3100 (haut-parleur)
           │
        MAX17048 (jauge, I2C)

Antenne ─ SMA ─ pigtail ─ u.FL ─ ESD ─┬─► réseau FM ─► FMI (patte 6)
                                      └─► réseau OC ─► AMI (patte 8) ◄─ barreau de ferrite (PO/GO)

SI4732 ──DOUT──► ESP32-S3 ──DIN──► TLV320DAC3100 ─┬─► jack 3,5 mm (stéréo, détection)
  ▲  DCLK/DFS ◄── BCLK/WS (ESP32 maître, un seul   └─► haut-parleur mono (classe D)
  └── RCLK 32 kHz (LEDC)     port I2S, BCLK/WS partagés par les deux puces)
```

### Changement par rapport au plan initial

Le PCM5102A est une sortie ligne : il demande une charge d'au moins 1 kΩ, il ne peut pas
attaquer un casque. Le **TLV320DAC3100** remplace à lui seul MAX98357A + PCM5102A :
convertisseur, ampli casque stéréo et ampli haut-parleur classe D mono, volume et égaliseur
internes, et sa PLL se cale sur BCLK (pas besoin d'horloge MCLK). Adafruit en fait une carte,
ce qui servira pour la table de test.

## Composants principaux

| Bloc | Pièce | LCSC | Notes |
|---|---|---|---|
| Processeur | ESP32-S3-WROOM-1-N16R8 | C2913202 | Le même que l'ATS-Mini, antenne PCB : la placer au bord, sans cuivre dessous |
| Radio | SI4732-A10-GSR (SOIC-16) | C2155558 | **Stock LCSC à 0** : à acheter sur AliExpress et souder à la main (pas de 1,27 mm, faisable), ou réserver via JLCPCB |
| Audio | TLV320DAC3100IRHBR (QFN-32) | C179677 | DVDD en 1,8 V, AVDD/HPVDD en 3,3 V, SPKVDD sur VSYS |
| Chargeur | BQ24074RGTR | C54313 | Chemin d'alimentation : l'appareil marche pendant la charge |
| 3,3 V | TPS63020DSJR (abaisseur-élévateur) | C15483 | Tient 3V3 jusqu'à 2,5 V de batterie : toute la 18650 est utilisable |
| Jauge | MAX17048G+T10 | C2682616 | Pourcentage fiable, sans pont diviseur ni ADC |
| Écran | Waveshare 2,8" capacitive touch LCD | — | ST7789 SPI 240×320 IPS, tactile CST328 en I2C, câble GH1.25 13 broches : brochage à confirmer sur le wiki Waveshare avant de dessiner le connecteur |

À choisir au moment du dessin (pièces de base JLCPCB de préférence) : prise USB-C 16 broches,
protection USB (USBLC6-2SC6), diode ESD d'antenne à très faible capacité (< 1 pF), u.FL,
support 18650, LDO 1,8 V, jack 3,5 mm avec contact de détection, connecteur haut-parleur
JST PH 2 broches, support microSD, encodeur, 2 boutons.

## Bus I2C (SDA 8, SCL 9, pull-ups 4,7 kΩ)

| Puce | Adresse |
|---|---|
| SI4732 (SENB à la masse) | 0x11 |
| TLV320DAC3100 | 0x18 |
| CST328 (tactile) | 0x1A |
| MAX17048 | 0x36 |

## Brochage de l'ESP32-S3

Interdites : 35–37 (PSRAM octale), 19/20 (USB). Prudence : 0, 3, 45, 46 (broches de
démarrage).

| GPIO | Signal | Notes |
|---|---|---|
| 0 | Bouton B | Aussi bouton BOOT : appuyé au démarrage = mode flash |
| 1, 2 | Encodeur A, B | |
| 42 | Encodeur, poussoir | |
| 4 | I2S BCLK | Vers SI4732 DCLK (patte 2) et DAC BCLK |
| 5 | I2S WS | Vers SI4732 DFS (patte 1) et DAC WCLK |
| 17 | I2S entrée | Depuis SI4732 DOUT (patte 16) |
| 6 | I2S sortie | Vers DAC DIN |
| 18 | DAC RESET | |
| 38 | Détection du jack | Contact du jack : coupe le haut-parleur |
| 7 | Tactile INT | |
| 8, 9 | I2C SDA, SCL | |
| 10, 11, 12, 13 | Écran CS, MOSI, SCK, DC | SPI jusqu'à 80 MHz |
| 14 | Écran + tactile RESET | |
| 21 | Rétroéclairage | PWM |
| 15 | SI4732 RST (patte 9) | |
| 16 | SI4732 RCLK (patte 13) | LEDC 32 000 Hz |
| 39, 40, 41 | microSD CLK, CMD, D0 | Mode SDMMC 1 bit ; D1–D3 tirés au 3V3 par 10 kΩ |
| 46 | Maintien de l'alimentation | Tiré à la masse au démarrage : sans risque |
| 47 | Lecture du bouton marche | Par un BSS138, actif bas |
| 48 | USB branché | /PGOOD du BQ24074 (drain ouvert, 10 kΩ vers 3V3). L'état de charge se lit sur le MAX17048 |
| 3 | Ferrite / fouet | Grille du BSS138 de l'entrée AM (voir plus bas), tirée à la masse |
| 43, 44, 45 | Libres | Points de test |

## SI4732 (brochage confirmé par la fiche Skyworks)

| Patte | Nom | Branchement |
|---|---|---|
| 1 | LOUT/DFS | I2S WS (GPIO5) |
| 2 | GPO3/DCLK | I2S BCLK (GPIO4) |
| 3 | GPO2/INTB | Non relié (ou point de test) |
| 4 | GPO1 | Non relié |
| 5 | NC | — |
| 6 | FMI | Antenne FM |
| 7 | RFGND | Masse RF, au plus court |
| 8 | AMI | Réseau OC et ferrite (voir Entrée antenne) |
| 9 | RST | GPIO15 |
| 10 | SENB | Masse (adresse 0x11) |
| 11 | SCLK | I2C SCL |
| 12 | SDIO | I2C SDA |
| 13 | RCLK | GPIO16 |
| 14 | VDD | 3V3, 100 nF + 10 µF au plus près |
| 15 | GND | Masse |
| 16 | ROUT/DOUT | I2S entrée (GPIO17) |

En sortie numérique, LOUT/ROUT deviennent DFS/DOUT : il n'y a plus de sortie analogique.
**C'est le point à valider sur table avant de commander la carte.**

## Verrou marche/arrêt

- EN du TPS63020 = (bouton marche par une diode) OU (GPIO46 par une diode), 100 kΩ vers la masse.
- Appui : la 3V3 monte, l'ESP32 démarre et met GPIO46 à 1. Arrêt : SilkyOS met GPIO46 à 0.
- Le chargeur reste actif appareil éteint.

## Entrée antenne (d'après la note AN383 de Skyworks, figure 29)

Pas d'étage actif : la note de Skyworks raccorde le fouet directement au SI4732 par un
réseau passif. Plus rien qui puisse griller comme le High-Z de l'ATS-Mini ; seules les
diodes ESD prennent les décharges.

```
                 ESD1                      ESD2
u.FL ──●───────────┬──── C1 18 pF ────●──────┬────────► FMI (6)
       │                              │
       │                         L2 180 nH
       │                              │
       │                             GND
       │
       └── L1 4,7 µH ──● B ──────────────── C8 470 nF ─► AMI (8)
                       │  │                    │
                 1 MΩ ─┘  ├── C3 33 pF ──● F   ESD3
                 (GND)    │              │
                          └─ Q1 BSS138 ──┤ (D sur B, S sur F)
                             grille ◄── GPIO3 (1 kΩ série, 100 kΩ à la masse)
                                         │
                                   barreau de ferrite 180–450 µH
                                         │
                                        GND
```

| Pièce | Valeur | Rôle |
|---|---|---|
| ESD1–3 | ≤ 1 pF (type CM1213, ou TPD1E05U06 à vérifier) | Protection : au plus près du u.FL, et sur AMI |
| C1 | 18 pF C0G | Liaison vers FMI |
| L2 | 180 nH 0603 (LQW18ANR18J00D) | Accord FM : résonne vers 100 MHz avec le fouet |
| L1 | 4,7 µH 1008, Q ≥ 20 à 25 MHz | Passe-bas OC, pointe vers 23 MHz avec le varactor interne |
| C3 | 33 pF C0G | Avec le ferrite : piège à PO en mode OC (≈ 1,5 MHz), pour que les émetteurs PO ne saturent pas l'entrée |
| C8 | 470 nF X7R | Liaison vers AMI, au plus près de la patte |
| Q1 | BSS138 | Remplace l'inverseur SW1 de la note : SilkyOS choisit l'entrée selon la bande |
| Ferrite | barreau 60–100 mm, 180–450 µH | Antenne PO/GO intérieure, sur connecteur 2 broches |

**Fonctionnement**
- **OC (Q1 bloqué) :** fouet → L1 → AMI ; le ferrite passe par C3 et sert de piège à PO.
- **PO/GO (Q1 passant) :** C3 est court-circuité, le ferrite est l'antenne. Le fouet reste
  branché par L1 et ajoute son signal, avec ou sans fil long.

**À ajuster sur le prototype**
- Le pigtail ajoute environ 10 pF (10 cm de coax 1,13 mm, ≈ 95 pF/m) et Q1 environ 13 pF
  en parallèle sur C3. L1, L2 et C3 sont à retoucher pour garder les pointes à 23 et
  100 MHz : prévoir des empreintes 0603/1008 faciles à changer, et un pigtail court.
- Le ferrite loin de l'ESP32, de l'écran et du convertisseur 3,3 V : c'est la partie la plus
  sensible au bruit (cf. le peigne de raies mesuré sur l'ATS-Mini).

## Chargeur BQ24074 (fiche TI SLUS810N)

Le BQ24074 régule OUT (= VSYS) à 4,4 V quand l'USB est branché, et bascule sur la batterie
sinon : l'appareil marche pendant la charge, et la batterie n'alimente rien tant que l'USB
suffit.

| Broche | Branchement | Résultat |
|---|---|---|
| IN | VBUS de l'USB-C, 10 µF 25 V | Supporte 26 V sans casse, fonctionne jusqu'à 10,5 V |
| OUT | VSYS, 22 µF | Vers TPS63020 et SPKVDD du DAC |
| BAT | 18650, 4,7 µF | |
| ISET | 910 Ω à la masse | Charge à 0,98 A (KISET = 890 AΩ) : 18650 de 3000 mAh pleine en ≈ 3 h 30 |
| EN2 / EN1 | EN2 : 100 kΩ vers OUT ; EN1 : masse | Mode « limite par résistance », même appareil éteint (sinon 100 mA seulement) |
| ILIM | 1,1 kΩ à la masse | Entrée limitée à ≈ 1,46 A (KILIM = 1610 AΩ) : charge + appareil allumé |
| TS | Thermistance CTN 10 kΩ (103AT) collée au support de pile | Charge coupée hors 0–50 °C. Sans CTN : 10 kΩ fixe à la masse |
| TMR | 68 kΩ à la masse | Minuteries de sécurité : 54 min de pré-charge, 9 h de charge (défaut 5 h, trop juste pour 3000 mAh) |
| ITERM | Non relié | Fin de charge à 10 % du courant (≈ 100 mA) |
| CE | Masse | Charge toujours autorisée |
| /CHG | LED orange + 1 kΩ vers OUT | Voyant de charge, visible appareil éteint |
| /PGOOD | GPIO48, 10 kΩ vers 3V3 | SilkyOS sait si l'USB est branché |
| Pastille thermique | Masse, avec vias | Le BQ24074 dissipe ≈ 1,4 W à 1 A : il réduit seul le courant s'il chauffe |

**USB-C :** CC1 et CC2 à la masse par 5,1 kΩ chacune (appareil « récepteur »). Une source
USB-C sans annonce de courant ne garantit que 500 mA : les chargeurs courants donnent 1,5 A
ou plus, mais un vieux port d'ordinateur peut faire chuter la charge. Le BQ24074 se protège
seul (il baisse le courant si VBUS s'effondre sous 4,5 V).

## À détailler ensuite

1. Brochage exact du câble de l'écran Waveshare.
2. Choix précis des diodes ESD à très faible capacité dans le catalogue JLCPCB.
3. TPS63020 : résistances de réglage de la 3V3 et inductance.

## Table de test (avant la carte)

- Devkit ESP32 classique (ESP32-D0WD-V3, 4 Mo, CH340), déjà disponible.
- Un module SI4732 et une carte TLV320DAC3100 (celle d'Adafruit, ou un clone).
- Ce qu'on valide : sortie numérique du SI4732 avec horloge externe, SSB en numérique, volume
  et détection du casque.

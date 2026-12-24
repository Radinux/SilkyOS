#!/bin/sh
# Régénère les polices de texte de SilkyOS (src/fonts/silky_*.c) : Inter (licence OFL),
# latin avec accents, + les symboles LV_SYMBOL_* de LVGL (FontAwesome 5, licence libre).
# Usage : sh fonte/generer_polices.sh   (depuis la racine du dépôt ; demande npx)
cd "$(dirname "$0")"
TEXTE=0x20-0x7E,0xA0-0xFF,0x152-0x153,0x178,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026,0x20AC
SYMBOLES=61441,61448,61451,61452,61453,61457,61459,61461,61465,61468,61473,61478,61479,61480,61502,61507,61512,61515,61516,61517,61521,61522,61523,61524,61543,61544,61550,61552,61553,61556,61559,61560,61561,61563,61587,61589,61636,61637,61639,61641,61664,61671,61674,61683,61724,61732,61787,61931,62016,62017,62018,62019,62020,62087,62099,62212,62189,62810,63426,63650
gen() {   # taille graisse
  npx -y lv_font_conv --no-compress --bpp 4 --size "$1" \
    --font "Inter-$2.ttf" -r "$TEXTE" \
    --font "FontAwesome5-Solid+Brands+Regular.woff" -r "$SYMBOLES" \
    --format lvgl --lv-include lvgl.h --lv-font-name "silky_$1" --force-fast-kern-format \
    -o "../src/fonts/silky_$1.c"
}
gen 12 Medium
gen 14 Medium
gen 20 SemiBold
gen 28 SemiBold
gen 48 SemiBold

# Grands chiffres fins (heure, chrono, minuteur, météo) : Inter Display Light, chiffres tabulaires
# (fonte/chiffres_tabulaires.py : python chiffres_tabulaires.py InterDisplay-Light.ttf InterDisplay-Light-tnum.ttf)
chiffres() {   # taille caractères
  npx -y lv_font_conv --no-compress --bpp 4 --size "$1" --font InterDisplay-Light-tnum.ttf --symbols "$2" \
    --format lvgl --lv-include lvgl.h --lv-font-name "silky_chiffres_$1" -o "../src/fonts/silky_chiffres_$1.c"
}
chiffres 96 "0123456789:-°"
chiffres 64 " 0123456789:.,-+%°"
chiffres 52 " 0123456789:.,-+%°"
chiffres 40 " 0123456789:.,-+%°"
chiffres 32 " 0123456789:.,-+%°"   # Dans un anneau, en paysage

# Icônes (Material Symbols Rounded, plein, licence Apache 2.0) : une par code de src/Icones.h
ICONES=0xefd6,0xe425,0xea5b,0xea28,0xf172,0xe03e,0xe8b8,0xe81a,0xf15c,0xe818,0xf176,0xe2cd,0xebdb,0xe3ea,0xe798,0xefd8,0xf00b,0xe1a7,0xe155,0xf388,0xeba5,0xea32,0xe7f4,0xe405,0xf685,0xe531,0xe838,0xe896,0xf04e
for t in 20 32; do
  npx -y lv_font_conv --font MSR_plein.ttf -r "$ICONES" --size $t --bpp 4 --format lvgl --lv-include lvgl.h \
    --lv-font-name "silky_icones_$t" --no-compress -o "../src/fonts/silky_icones_$t.c"
done

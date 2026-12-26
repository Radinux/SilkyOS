# Fige une instance statique de Google Sans Flex (police variable, licence OFL) pour lv_font_conv,
# qui ne lit pas les axes. Option tnum : chiffres tabulaires (même largeur), pour les compteurs.
# Usage : python instancier.py GoogleSansFlex-VF.ttf sortie.ttf wght=500 opsz=14 ROND=0 [tnum]
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

entree, sortie, *args = sys.argv[1:]
tnum = 'tnum' in args
axes = {k: float(v) for k, v in (a.split('=') for a in args if '=' in a)}
axes.setdefault('wdth', 100)
axes.setdefault('slnt', 0)

f = instancer.instantiateVariableFont(TTFont(entree), axes)

if tnum:   # Applique la substitution tnum directement dans la table des caractères
    gsub = f['GSUB'].table
    remplace = {}
    for fr in gsub.FeatureList.FeatureRecord:
        if fr.FeatureTag != 'tnum':
            continue
        for i in fr.Feature.LookupListIndex:
            for st in gsub.LookupList.Lookup[i].SubTable:
                st = getattr(st, 'ExtSubTable', st)
                remplace.update(getattr(st, 'mapping', {}) or {})
    for table in f['cmap'].tables:
        for code, glyphe in list(table.cmap.items()):
            if glyphe in remplace:
                table.cmap[code] = remplace[glyphe]

f.save(sortie)

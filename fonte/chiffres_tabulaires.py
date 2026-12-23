# Fige les chiffres tabulaires (même largeur) d'Inter Display : un compteur qui défile
# ne fait plus bouger le texte. Usage : python chiffres_tabulaires.py entree.ttf sortie.ttf
import sys
from fontTools.ttLib import TTFont
f = TTFont(sys.argv[1])
noms = set(f.getGlyphOrder())
remplace = {c: n + '.tf' for c, n in zip('0123456789', ['zero', 'one', 'two', 'three', 'four',
            'five', 'six', 'seven', 'eight', 'nine'])}
remplace.update({':': 'colon.case', '-': 'hyphen.case'})   # ':' et '-' gardent leur largeur : plus compact
for table in f['cmap'].tables:
    for c, g in remplace.items():
        if ord(c) in table.cmap and g in noms:
            table.cmap[ord(c)] = g
f.save(sys.argv[2])

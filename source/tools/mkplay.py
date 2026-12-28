# mkplay.py IN.xml OUT.xml VERSION   the file to play with: only the first entry (the patch itself) of a tested build, clean name and note, no test
#   options.  Checks that every <Line> of that entry is byte for byte the same as in IN.
import re, sys
src, out, ver = sys.argv[1:4]; s = open(src, encoding='utf-8').read()
i = s.index('<Metadata'); j = s.index('</Metadata>', i) + len('</Metadata>'); m = s[i:j]
note = ('Final Fantasy X at 60 fps. A new game asks for Story Mode, 30 or 60 fps and the L3 shortcuts; change them any time in the game menu under '
        'Config. The choices are kept in your save. Shortcuts: L3 + Triangle speed, L3 + Square no random battles, L3 + Circle invincible party. '
        'Options twice skips a video. Leave this entry switched on: it applies by itself when FFX starts.')
def attr(t, k, v):
    r, n = re.subn(r'(\b%s=")[^"]*(")' % k, lambda q: q[1] + v + q[2], t, count=1); assert n == 1, k; return r
h, body = m[:m.index('<PatchList>')], m[m.index('<PatchList>'):]
h = attr(attr(attr(h, 'Name', 'FFX 60 FPS'), 'Note', note), 'PatchVer', ver)
t = s[:i] + h + body + '\n</Patch>\n'
open(out, 'w', encoding='utf-8', newline='\n').write(t)
import xml.etree.ElementTree as E
a, b = (E.parse(f).getroot() for f in (src, out)); L = lambda r: [tuple(sorted(l.attrib.items())) for l in r.find('Metadata').iter('Line')]
assert L(a) == L(b) and len(b.findall('Metadata')) == 1
print('%s: %d patch lines, identical to the first entry of %s; %d entries there, 1 here' % (out, len(L(b)), src, len(a.findall('Metadata'))))

# mkplayx2.py FFX2.xml OUT.xml VERSION   the file to play FFX-2 with: only the main entry of the tested build, without its test options, clean name and note.
#   One file for BOTH games (mkplay2.py) is not possible: PS5Upload takes cheat files up to 256 KiB, both patches together are 355 KiB (tried 2026-12-26).
#   Both together = the update package.
#   Checks: every <Line> byte for byte the same as in the source, FFX2.xml is not a test helper build, size below the limit.
import os, re, sys
import xml.etree.ElementTree as E
b, out, ver = sys.argv[1:4]; B = open(b, encoding='utf-8').read()
assert not re.search(r'test\d+rc', b), 'helper build: never for playing'
note = 'Final Fantasy X-2 at 60 fps. Leave this entry switched on: it applies by itself when FFX-2 starts.' + (' Options are in the Config menu of the game.' if 'Config menu' in B else '')


def attr(t, k, v): r, n = re.subn(r'(\b%s=")[^"]*(")' % k, lambda q: q[1] + v + q[2], t, count=1); assert n == 1, k; return r


i = B.index('<Metadata'); j = B.index('</Metadata>', i) + len('</Metadata>'); x = B[i:j]; k = x.index('<PatchList>')
x = attr(attr(attr(x[:k], 'Name', 'FFX-2 60 FPS'), 'Note', note), 'PatchVer', ver) + x[k:]
os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
open(out, 'w', encoding='utf-8', newline='\n').write(B[:i] + x + '\n</Patch>\n')
L = lambda m: [tuple(sorted(l.attrib.items())) for l in m.iter('Line')]; M = E.parse(out).getroot().findall('Metadata')
assert len(M) == 1 and L(M[0]) == L(E.parse(b).getroot().find('Metadata')) and M[0].get('AppElf') == 'ffx2_phyreApp.elf'
assert os.path.getsize(out) <= 256 * 1024, 'too big for PS5Upload'
print('%s: %s, %d lines, %d bytes' % (out, M[0].get('Name'), len(L(M[0])), os.path.getsize(out)))

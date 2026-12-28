# FFX-2 PS4 analysis helper (offline). Run from the project root: .venv/Scripts/python -I tools/x2/x2.py CMD ...
#   info                      segments, entry, known imports (PLT)
#   listing                   write analysis/x2/listing.txt (linear sweep, rip targets resolved) + starts.txt
#   dis ADDR [N]              N instructions (game x2); names from analysis/x2/names.tsv
#   fdis ADDR [N]             same for FFX-1 (names from src/ffx60.ld)
#   fn ADDR                   whole function (up to the next start)
#   refs ADDR [LEN]           instructions referencing ADDR..ADDR+LEN (listing grep, exact)
#   match FFXADDR ...         find FFX-1 function(s) in the FFX-2 ELF by masked instruction similarity
#   str REGEX                 strings in the FFX-2 file with their vaddr and code references
#   read ADDR N               hex + u32/f32 dump
import sys, os, re, struct
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
sys.path.insert(0, os.path.join(ROOT, 'tools'))
sys.dont_write_bytecode = True
import capstone
from ps4elf import Elf
X2 = 'extracted/v1.01/ffx2_phyreApp.dec.elf'
X1 = 'extracted/v1.01/ffx_phyreApp.dec.elf'
LST = 'analysis/x2/listing.txt'
RIP = re.compile(r'\[rip ([+-]) 0x([0-9a-f]+)\]')

def sweep(e, a=None, n=None):
    ta, tb, o, fs, _ = e.text
    a = ta if a is None else a
    n = ta + fs - a if n is None else n
    cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); cs.skipdata = True
    p = o + a - ta
    for addr, size, mn, ops in cs.disasm_lite(e.d[p:p + n], a):
        t = None
        m = RIP.search(ops)
        if m:
            d = int(m.group(2), 16); t = addr + size + (d if m.group(1) == '+' else -d)
            ops = ops[:m.start()] + '[0x%x]' % t + ops[m.end():]
        yield addr, size, mn, ops, t

def names():
    r = {}
    p = 'analysis/x2/names.tsv'
    if os.path.exists(p):
        for l in open(p):
            f = l.split('#')[0].split()
            if len(f) >= 2: r[int(f[0], 16)] = f[1]
    return r

def names1():
    return {int(m.group(2), 16): m.group(1) for m in
            re.finditer(r'(\w+)\s*=\s*BASE\s*\+\s*0x([0-9a-f]+)', open('src/ffx60.ld').read())}

def fde_starts(e):
    """Function starts and ends from .eh_frame_hdr's search table (exact, unlike a prologue scan)."""
    p = next((p for p in e.ph if p[0] == 0x6474e550), None)
    if p is None: return []
    va = p[3]; h = e.read(va, 12)
    cnt = struct.unpack_from('<I', h, 8)[0]
    tab = e.read(va + 12, cnt * 8); out = []
    for i in range(cnt):
        loc, fde = struct.unpack_from('<ii', tab, i * 8)
        f = va + fde
        sz = struct.unpack('<I', e.read(f + 12, 4))[0]
        out.append((va + loc, sz))
    return out, va + 12 + cnt * 8

def func_of(starts, va):
    import bisect
    i = bisect.bisect_right(starts, (va, 1 << 60)) - 1
    return starts[i] if i >= 0 else None

def show(e, a, n, nm, end=None):
    k = 0
    for addr, size, mn, ops, t in sweep(e, a, min(n * 15, 0x20000)):
        if end and addr >= end: break
        s = '%x  %s %s' % (addr, mn, ops)
        tt = t
        if tt is None and (mn == 'call' or mn.startswith('j')) and ops.startswith('0x'): tt = int(ops, 16)
        if tt is not None:
            q = nm.get(tt) or e.name_of.get(tt)
            if q: s += '   ; ' + q
            elif t is not None and mn in ('movss', 'mulss', 'addss', 'divss', 'subss', 'ucomiss', 'vmovss', 'vmulss', 'vaddss', 'vdivss', 'vsubss', 'vucomiss') and e.read(t, 4):
                s += '   ; =%g' % e.f32(t)
        print(s); k += 1
        if k >= n: break

# ---- function matching: instruction tokens with addresses masked
NUM = re.compile(r'0x[0-9a-f]+')
def toks(e, a, sz):
    out = []
    for addr, size, mn, ops, t in sweep(e, a, sz):
        if mn == 'nop' or mn == 'int3': continue
        if mn == 'call' or mn.startswith('j'): out.append(mn); continue
        if t is not None: ops = re.sub(r'\[0x[0-9a-f]+\]', '[G]', ops)
        ops = NUM.sub(lambda m: 'A' if int(m.group(0), 16) > 0x100000 else m.group(0), ops)
        out.append(mn + ' ' + ops)
    return out

def grams(t, n=3):
    from collections import Counter
    if len(t) < n: return Counter([tuple(t)])
    return Counter(tuple(t[i:i + n]) for i in range(len(t) - n + 1))

def match(addrs, topn=4):
    e1, e2 = Elf(X1), Elf(X2)
    s1, _ = fde_starts(e1); s2, _ = fde_starts(e2)
    s1.sort()
    want = []
    for a in addrs:
        f = func_of(s1, a)
        want.append((a, f, grams(toks(e1, *f)), []))
    lo = min(w[1][1] for w in want) * 0.4; hi = max(w[1][1] for w in want) * 2.5
    for va, sz in s2:
        if not (lo <= sz <= hi): continue
        g = None
        for a, f, gw, best in want:
            if not (f[1] * 0.4 <= sz <= f[1] * 2.5): continue
            if g is None: g = grams(toks(e2, va, sz))
            inter = sum((g & gw).values())
            sc = 2.0 * inter / (sum(g.values()) + sum(gw.values()))
            if sc > 0.1:
                best.append((sc, va, sz)); best.sort(reverse=True); del best[topn:]
    n1 = names1()
    for a, f, gw, best in want:
        print('FFX %x %s (fn %x size %x): ' % (a, n1.get(a, ''), f[0], f[1]) +
              '  '.join('%x size %x %.2f' % (v, z, s) for s, v, z in best))

def main():
    c = sys.argv[1]; arg = sys.argv[2:]
    if c == 'match': return match([int(x, 16) for x in arg])
    e = Elf(X1 if c in ('fdis', 'ffn') else X2)
    nm = names1() if c in ('fdis', 'ffn') else names()
    if c == 'info':
        for p in e.ph: print('type %x flags %x off %x va %x fsz %x msz %x align %x' % (p[0], p[1], p[2], p[3], p[5], p[6], p[7]))
        for va, n in sorted(e.plt.items()):
            if '#' not in n: print('%x %s' % (va, n), end='; ')
        print(); f, end = fde_starts(e); print('fdes', len(f), 'table end %x' % end)
    elif c == 'listing':
        with open(LST, 'w') as f:
            for addr, size, mn, ops, t in sweep(e): f.write('%x %s %s\n' % (addr, mn, ops))
        f, _ = fde_starts(e)
        with open('analysis/x2/starts.txt', 'w') as g:
            for a, z in sorted(f): g.write('%x %x\n' % (a, z))
    elif c in ('dis', 'fdis'): show(e, int(arg[0], 16), int(arg[1]) if len(arg) > 1 else 60, nm)
    elif c in ('fn', 'ffn'):
        s, _ = fde_starts(e); s.sort(); a, z = func_of(s, int(arg[0], 16)); print('fn %x size %x' % (a, z)); show(e, a, 5000, nm, a + z)
    elif c == 'refs':
        lo = int(arg[0], 16); n = int(arg[1], 16) if len(arg) > 1 else 1
        s, _ = fde_starts(e); s.sort()
        rx = re.compile(r'(?:\[|call |j\w+ )0x([0-9a-f]+)')
        for l in open(LST):
            m = rx.search(l)
            if m and lo <= int(m.group(1), 16) < lo + n:
                va = int(l.split(' ', 1)[0], 16); f = func_of(s, va)
                print(l.rstrip(), '  in %x' % f[0], nm.get(f[0], ''))
    elif c == 'read':
        a = int(arg[0], 16); b = e.read(a, int(arg[1], 0))
        for i in range(0, len(b) - 3, 4): print('%x: %s u=%d f=%g' % (a + i, b[i:i+4].hex(), struct.unpack_from('<i', b, i)[0], struct.unpack_from('<f', b, i)[0]))
    elif c == 'str':
        rx = re.compile(arg[0].encode()); found = {}
        for a, b, o, fs, fl in e.segs:
            for m in re.finditer(rb'[\x09\x0a\x20-\x7e]{4,}', e.d[o:o + fs]):
                if rx.search(m.group(0)): found[a + m.start()] = m.group(0).decode('latin1')
        want = {}
        if len(arg) > 1:
            r2 = re.compile(r'\[0x([0-9a-f]+)\]')
            for l in open(LST):
                m = r2.search(l)
                if m and int(m.group(1), 16) in found: want.setdefault(int(m.group(1), 16), []).append(l.split(' ', 1)[0])
        for a, t in sorted(found.items()): print('%x %r %s' % (a, t[:110], ' '.join(want.get(a, [])[:6])))
if __name__ == '__main__': main()

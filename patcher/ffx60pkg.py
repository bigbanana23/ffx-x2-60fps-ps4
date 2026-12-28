# ffx60pkg.py  -  puts the 60 fps patches of FFX and FFX-2 into the player's own 1.01 update package (CUSA01244).
#   ffx60pkg.py check IN.pkg                         recompute every checksum of an untouched package: must equal the file byte for byte
#   ffx60pkg.py data  FFX.xml FFX2.xml OUT.dat VER   collect the patch lines of the two play files (our own bytes only, no game files)
#   ffx60pkg.py build IN.pkg PATCH.dat OUT.pkg       the patched update package (same size, same layout, same version number)
#   ffx60pkg.py exe   IN.elf PATCH.dat OUT.elf       one patched program: ffx_phyreApp.elf or ffx2_phyreApp.elf of the 1.01 update (told apart by itself)
# How: both programs sit uncompressed inside the package, so their bytes are changed in place; then the signatures of the outer file system
# (block -> indirect block -> inode -> header), the image / playgo / entry / body digests and the header signature are recomputed.
# Formats after LibOrbisPkg (LGPL, github.com/maxton/LibOrbisPkg). Needs pycryptodome.
import sys, os, struct, hashlib, hmac, zlib, json, re
from Crypto.Cipher import AES

SHA = lambda b: hashlib.sha256(b).digest()
SIGNKEY = int(  # public key (modulus) the header digest is encrypted with, LibOrbisPkg PkgPublicKeys[3]
    'd212fc335f6ddb831609628b0356273782d477853529392d526b8c4c8cfb06c1845be7d4f7bcd24e6245cd2abbd77776453655273fb3f5f98eda4befaa59aeb3'
    '9bea5498d206326a58312ae0d44f90b50a7decf43a9c52672d99318e0c43e682fe0746e12e50d41f2d2f7ed908ba06b3bf2e203f4e3ffe44ffaa504357916994'
    '49158282e40f4c8d9d2cc95b1d64bf888bd4c594e76547841ee57910fb989347b97d8512a640982cf792bc951932ede890560d65c1aa78c62e54fd5f54a1f67e'
    'e5e05f61c120b4b9b4330870e4df8956ed012946775f8cb8a9f51e2eb3b9bfe009b78d28d4a6c3b81e1f07ebb4120b95b88530fddc3913d07cdc8fedf9c9a3c1', 16)
GAMES = (('ffx_phyreApp.elf', 'FFX'), ('ffx2_phyreApp.elf', 'FFX-2'))
BASE = 0x400000


# ---- crypto helpers
def mt_words(seed):                                   # Mersenne Twister seeded by array (the standard one, as in Python's random)
    import random
    r = random.Random(); r.seed(sum(w << (32 * i) for i, w in enumerate(seed)))
    while True: yield r.getrandbits(32)


def header_sig(h):
    s = SHA(SHA(SIGNKEY.to_bytes(256, 'big') + h)); w = mt_words(struct.unpack('>8I', s)); pad = bytearray()
    while len(pad) < 221: pad += bytes(c for c in SHA(b''.join(struct.pack('>I', next(w)) for _ in range(12))) if c)
    return pow(int.from_bytes(b'\0\2' + bytes(pad[:221]) + b'\0' + h, 'big'), 65537, SIGNKEY).to_bytes(256, 'big')


class Xts:                                            # AES-XTS, 4 KiB sectors
    def __init__(self, tweak, data): self.t, self.d = AES.new(tweak, AES.MODE_ECB), AES.new(data, AES.MODE_ECB)

    def run(self, n, b, enc):
        t = int.from_bytes(self.t.encrypt(struct.pack('<QQ', n, 0)), 'little'); ts = []
        for _ in range(len(b) // 16):
            ts.append(t.to_bytes(16, 'little')); t <<= 1
            if t >> 128: t = (t & ((1 << 128) - 1)) ^ 0x87
        T = int.from_bytes(b''.join(ts), 'big'); x = (int.from_bytes(b, 'big') ^ T).to_bytes(len(b), 'big')
        return (int.from_bytes((self.d.encrypt if enc else self.d.decrypt)(x), 'big') ^ T).to_bytes(len(b), 'big')


# ---- the package, decrypted in memory
class Pkg:
    SEC, BS = 0x1000, 0x10000

    def __init__(self, path):
        self.f = bytearray(open(path, 'rb').read()); f = self.f
        if f[:4] != b'\x7fCNT': raise SystemExit('%s is not a PS4 package' % path)
        be = lambda fmt, o: struct.unpack_from('>' + fmt, f, o)
        self.cid = bytes(f[0x40:0x64]); self.flags, self.po, self.ps = be('QQQ', 0x408); self.body = be('QQ', 0x20); self.main = be('I', 0x1c)[0]
        if len(f) != be('Q', 0x430)[0]: raise SystemExit('package file is incomplete')
        n, = be('I', 0x10); t, = be('I', 0x18); self.nsc, = be('H', 0x14); self.ent = [be('IIIIII', t + i * 32) for i in range(n)]
        self.at = {e[0]: (e[4], e[5]) for e in self.ent}
        ek = SHA(SHA(struct.pack('>I', 1)) + SHA(self.cid.ljust(48, b'\0')) + b'0' * 32)       # fake package: pass code all zeros
        h = f[self.po:self.po + 0x5a0]; self.mode, = struct.unpack_from('<H', h, 0x1c); seed = bytes(h[0x370:0x380])
        if self.mode & 5 != 5 or struct.unpack_from('<I', h, 0x20)[0] != self.BS or self.flags >> 61 & 1: raise SystemExit('unknown package layout')
        gen = lambda i: hmac.new(ek, struct.pack('<I', i) + seed, hashlib.sha256).digest()
        k = gen(1); self.x = Xts(k[:16], k[16:]); self.sk = gen(2)
        self.p = bytearray(f[self.po:self.po + self.ps]); self.enc0 = bytes(self.p)
        self.plain = {}                                                                        # sectors that are not encrypted
        for s in range(self.BS // self.SEC, self.ps // self.SEC): self.p[s * self.SEC:(s + 1) * self.SEC] = self.x.run(s, bytes(self.p[s * self.SEC:(s + 1) * self.SEC]), 0)
        self.dec0 = bytes(self.p); self.nino, = struct.unpack_from('<Q', h, 0x30); self.nib, = struct.unpack_from('<Q', h, 0x40)
        self.inner()

    def blk(self, i): return self.p[i * self.BS:(i + 1) * self.BS]
    def sig(self, b): return hmac.new(self.sk, bytes(b), hashlib.sha256).digest()

    def inode_off(self, i): per = self.BS // 0x2c8; return self.BS * (1 + i // per) + (i % per) * 0x2c8

    def slots(self):                                  # every signature place: (stage, offset of the 36 byte record, block)
        out = []; rec = lambda o: struct.unpack_from('<i', self.p, o + 32)[0]
        for i in range(self.nino):
            o = self.inode_off(i); n, = struct.unpack_from('<I', self.p, o + 0x60)
            for j in range(min(n, 12)): out.append((0, o + 0x64 + j * 36, rec(o + 0x64 + j * 36)))
            if n > 12:
                ib = rec(o + 0x64 + 12 * 36); out.append((1, o + 0x64 + 12 * 36, ib))
                if n - 12 > self.BS // 36: raise SystemExit('unknown package layout (large file)')
                for j in range(n - 12): out.append((0, ib * self.BS + j * 36, rec(ib * self.BS + j * 36)))
        for i in range(self.nib): out.append((2, 0xb8 + i * 36, rec(0xb8 + i * 36)))
        return sorted(out)

    def resign_pfs(self):
        for st, o, b in self.slots(): self.p[o:o + 32] = self.sig(self.blk(b))
        self.p[0x380:0x3a0] = bytes(32); self.p[0x380:0x3a0] = self.sig(self.p[:0x5a0])

    def encrypt(self):                                # only sectors that changed
        out = bytearray(self.enc0); n = 0
        for s in range(self.ps // self.SEC):
            a, z = s * self.SEC, (s + 1) * self.SEC
            if self.p[a:z] != self.dec0[a:z]: out[a:z] = self.p[a:z] if a < self.BS else self.x.run(s, bytes(self.p[a:z]), 1); n += 1
        self.f[self.po:self.po + self.ps] = out; return n

    def redigest(self):
        f = self.f; img = bytes(f[self.po:self.po + self.ps]); f[0x440:0x460] = SHA(img); f[0x460:0x480] = SHA(img[:self.BS])
        o, z = self.at[0x1002]                                                                 # playgo-chunk.sha: 4 bytes per 64 KiB of the image
        for i in range(self.po // self.BS, len(f) // self.BS): f[o + i * 4:o + i * 4 + 4] = SHA(bytes(f[i * self.BS:(i + 1) * self.BS]))[:4]
        gd, _ = self.at[0x80]; put = lambda i, b: f.__setitem__(slice(gd + 0x20 + i * 32, gd + 0x40 + i * 32), b); mj = bytes(f[gd + 0xa0:gd + 0xc0])     # covers param.sfo only, which stays as it is
        head = self.cid + bytes(12) + bytes(f[0x70:0x78])
        put(0, SHA(head + bytes(f[0x440:0x460]) + mj)); put(1, bytes(f[0x440:0x460])); put(2, SHA(bytes(f[:64]) + bytes(f[0x400:0x480])))
        put(6, SHA(b''.join(SHA(bytes(f[o:o + z])) for o, z in (self.at[i] for i in (0x1001, 0x1002, 0x1003, 0x1008) if i in self.at))))
        do, _ = self.at[1]
        for i, e in enumerate(self.ent):
            n = e[5] + 15 & ~15 if e[2] >> 31 else e[5]                                        # encrypted entries: with their padding
            if i: f[do + i * 32:do + i * 32 + 32] = SHA(bytes(f[e[4]:e[4] + n]))
        f[0x160:0x180] = SHA(bytes(f[self.body[0]:sum(self.body)])); e = lambda i, n=None: bytes(f[self.at[i][0]:self.at[i][0] + (n or self.at[i][1])])
        f[0x140:0x160] = SHA(e(1)); f[0x100:0x120] = SHA(e(0x10) + e(0x20) + e(0x80) + e(0x100) + e(1))
        f[0x120:0x140] = SHA(e(0x10) + e(0x20) + e(0x80) + e(0x100, self.nsc * 32))
        f[0xfe0:0x1000] = SHA(bytes(f[:0xfe0])); f[0x1000:0x1100] = header_sig(SHA(bytes(f[:0x1000])))

    # ---- inner file system: where the bytes of a file are in the decrypted image
    def inner(self):
        o = next(self.inode_off(i) for i in range(self.nino) if struct.unpack_from('<I', self.p, self.inode_off(i) + 4)[0] & 1); p = self.p
        n, = struct.unpack_from('<I', p, o + 0x60); d = [struct.unpack_from('<i', p, o + 0x64 + j * 36 + 32)[0] for j in range(min(n, 13))]
        if n > 12: d = d[:12] + [struct.unpack_from('<i', p, d[12] * self.BS + j * 36 + 32)[0] for j in range(n - 12)]
        if [b - d[0] for b in d[:12]] != list(range(len(d[:12]))) or any(b - a != 1 for a, b in zip(d[12:], d[13:])): raise SystemExit('unknown package layout')
        self.outer = d; h = self.rd(0, 0x30); assert h[:4] == b'PFSC', 'no PFSC'; _, _, _, self.cb, cb2, mo, ds, dl = struct.unpack('<iiiiqqQq', h)
        nb = dl // cb2; self.map = struct.unpack('<%dq' % (nb + 1), self.rd(mo, 8 * (nb + 1))); BS = self.BS
        ih = self.ird(0, 0x400); nino, = struct.unpack_from('<q', ih, 0x30); nb2, = struct.unpack_from('<q', ih, 0x40); per = BS // 0xa8; self.ino = []
        for i in range(nino):
            b = self.ird(BS * (1 + i // per) + (i % per) * 0xa8, 0xa8); self.ino.append((struct.unpack_from('<q', b, 8)[0], struct.unpack_from('<I', b, 0x60)[0], struct.unpack_from('<i', b, 0x64)[0]))
        self.files = {}; self.walk(self.dirs(0)['uroot'][1], '')

    def rd(self, off, n):                             # bytes of pfs_image.dat
        return b''.join(bytes(self.p[a:z]) for a, z in self.span(off, n))

    def span(self, off, n):
        while n > 0: b, o = divmod(off, self.BS); k = min(n, self.BS - o); a = self.outer[b] * self.BS + o; yield a, a + k; off += k; n -= k

    def ird(self, off, n):                            # bytes of the unpacked inner image
        out = b''
        while n > 0:
            b, o = divmod(off, self.BS); k = min(n, self.BS - o); a, z = self.map[b], self.map[b + 1]
            d = self.rd(a, self.BS) if z - a == self.BS else bytes(self.BS) if z - a > self.BS else zlib.decompress(self.rd(a + 2, z - a - 2), -15).ljust(self.BS, b'\0')
            out += d[o:o + k]; off += k; n -= k
        return out

    def dirs(self, i):
        out = {}; sz, nb, b0 = self.ino[i]
        for b in range(b0, b0 + nb):
            d = self.ird(b * self.BS, self.BS); q = 0
            while q < self.BS:
                j, t, nl, es = struct.unpack_from('<IiiI', d, q)
                if es == 0: break
                if t in (2, 3): out[d[q + 16:q + 16 + nl].decode()] = (t, j)
                q += es
        return out

    def walk(self, i, pre):
        for k, (t, j) in self.dirs(i).items():
            if t == 3: self.walk(j, pre + k + '/')
            else: self.files[pre + k] = j

    def read(self, name): sz, nb, b0 = self.ino[self.files[name]]; return self.ird(b0 * self.BS, sz)

    def write(self, name, off, b):                    # change bytes of an uncompressed file in place
        sz, nb, b0 = self.ino[self.files[name]]; assert off + len(b) <= sz; off += b0 * self.BS
        while b:
            i, o = divmod(off, self.BS); k = min(len(b), self.BS - o); a, z = self.map[i], self.map[i + 1]
            if z - a != self.BS: raise SystemExit('%s is stored compressed in this package: not supported' % name)
            q = 0
            for x, y in self.span(a + o, k): self.p[x:y] = b[q:q + y - x]; q += y - x
            off += k; b = b[k:]


# ---- the program files
class Self:                                           # unencrypted SELF: file offsets of program addresses
    def __init__(self, d):
        if d[:4] != b'\x4f\x15\x3d\x1d': raise SystemExit('program file is not a SELF')
        self.d = d; n, = struct.unpack_from('<H', d, 0x18); e = [struct.unpack_from('<QQQQ', d, 0x20 + i * 32) for i in range(n)]; h = 0x20 + n * 32
        po, = struct.unpack_from('<Q', d, h + 0x20); pn, = struct.unpack_from('<H', d, h + 0x38)
        self.ph = [struct.unpack_from('<IIQQQQQQ', d, h + po + i * 56) for i in range(pn)]; self.seg = {}
        for pr, o, fz, mz in e:
            if pr & 0xa: raise SystemExit('program file is encrypted or compressed')
            if pr & 0x800: self.seg[pr >> 20] = (o, fz)
            elif any(d[o:o + fz]): raise SystemExit('program file has block digests: not supported')
        self.load = [(p[3], p[5]) + self.seg[i] for i, p in enumerate(self.ph) if p[0] == 1]
        dl = next(i for i, p in enumerate(self.ph) if p[0] == 0x61000000); dy = next(p for p in self.ph if p[0] == 2); dlp = self.ph[dl]
        self.dl = self.seg[dl][0]; at = self.dl + dy[2] - dlp[2]; T = {}
        if dlp[2] <= dy[2] < dlp[2] + dlp[5]:
            for i in range(0, dy[5], 16): k, v = struct.unpack_from('<QQ', d, at + i); T.setdefault(k, v)
        self.rela = (self.dl + T[0x6100002f], T[0x61000031])

    def off(self, va, n):
        for a, fz, o, _ in self.load:
            if a <= va and va + n <= a + fz: return o + va - a
        raise SystemExit('address %x is not stored in the program file' % va)


def edits(d, lines):                                  # patch lines -> [(file offset, bytes)], with the loader's pointer table brought in line
    s = Self(d); out = []; dataseg = s.load[1]; ptr = {}
    for va, b in lines:
        out.append((s.off(va, len(b)), b))
        if va + len(b) > dataseg[0]:
            for i in range(va, va + len(b)): ptr[i] = b[i - va]
    o, z = s.rela; n = 0
    for i in range(o, o + z, 24):
        r, info, add = struct.unpack_from('<QQq', d, i)
        if not any(r + k in ptr for k in range(8)): continue
        if info != 8 or not all(r + k in ptr for k in range(8)): raise SystemExit('pointer at %x cannot be patched' % r)
        v = int.from_bytes(bytes(ptr[r + k] for k in range(8)), 'little'); out.append((i + 16, struct.pack('<q', v - BASE))); n += 1
    return out, n


def xml_lines(p, elf):
    import xml.etree.ElementTree as E
    m = E.parse(p).getroot().findall('Metadata'); assert len(m) == 1 and m[0].get('AppElf') == elf and m[0].get('AppVer') == '01.01', p
    out = [(int(l.get('Address'), 16) - BASE, l.get('Value')) for l in m[0].iter('Line') if l.get('Type') == 'bytes' or sys.exit('line type')]
    return out, m[0].get('PatchVer')


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'check':
        k = Pkg(a[1]); f0, p0 = bytes(k.f), bytes(k.p); k.resign_pfs(); print('file system signatures: %d, all equal: %s' % (len(k.slots()) + 1, bytes(k.p) == p0)); k.redigest()
        bad = [i for i in range(len(f0)) if f0[i] != k.f[i]] if bytes(k.f) != f0 else []
        print('package: %s' % ('recomputed file is identical' if not bad else '%d bytes differ: %s' % (len(bad), ' '.join('%x' % b for b in bad[::32][:40]))))
        s = 0x11; e = k.x.run(s, k.dec0[s * 4096:(s + 1) * 4096], 1); print('encryption round trip:', e == k.enc0[s * 4096:(s + 1) * 4096])
        gd = k.at[0x80][0]; print('general digests', f0[gd:gd + 0x20].hex()); [print('  %2d %s %s' % (i, f0[gd + 0x20 + i * 32:gd + 0x40 + i * 32].hex(), 'recomputed equal' if f0[gd + 0x20 + i * 32:gd + 0x40 + i * 32] == k.f[gd + 0x20 + i * 32:gd + 0x40 + i * 32] else 'DIFFERENT')) for i in range(13)]
        sys.exit(bool(bad))
    elif len(a) == 5 and a[0] == 'data':
        g = {}
        for (elf, nm), x in zip(GAMES, a[1:3]): L, v = xml_lines(x, elf); g[elf] = dict(name=nm, version=v, lines=L)
        open(a[3], 'wb').write(b'FFX60PK1' + zlib.compress(json.dumps(dict(version=a[4], sha256=ORIG, games=g)).encode(), 9))
        print('%s: %d bytes, %s' % (a[3], os.path.getsize(a[3]), ', '.join('%s %s (%d lines)' % (v['name'], v['version'], len(v['lines'])) for v in g.values())))
    elif len(a) == 4 and a[0] == 'build':
        if os.path.abspath(a[1]) == os.path.abspath(a[3]): sys.exit('the new package needs its own file name')
        t = open(a[2], 'rb').read(); assert t[:8] == b'FFX60PK1', 'not a patch data file'; D = json.loads(zlib.decompress(t[8:])); k = Pkg(a[1]); want = {}
        for elf, g in D['games'].items():
            d = k.read(elf)
            if hashlib.sha256(d).hexdigest() != D['sha256'][elf]: sys.exit('%s in this package is not the untouched 1.01 version (CUSA01244): nothing written' % elf)
            E, n = edits(d, [(va, bytes.fromhex(b)) for va, b in g['lines']]); w = bytearray(d)
            for o, b in E: w[o:o + len(b)] = b; k.write(elf, o, b)
            want[elf] = bytes(w); print('%s: patch %s, %d places, %d loader pointers' % (g['name'], g['version'], len(E) - n, n))
        others = {n: k.read(n) for n in k.files if n not in want}
        k.resign_pfs(); print('%d of %d sectors encrypted again' % (k.encrypt(), k.ps // k.SEC)); k.redigest(); open(a[3], 'wb').write(k.f)
        r = Pkg(a[3]); f0 = bytes(r.f); r.resign_pfs(); assert bytes(r.p) == r.dec0, 'signatures of the new file'; r.redigest(); assert bytes(r.f) == f0, 'digests of the new file'
        assert all(r.read(n) == b for n, b in want.items()) and all(r.read(n) == b for n, b in others.items()) and set(r.files) == set(k.files), 'contents of the new file'
        print('%s written and read back: %d bytes, both programs patched, %d other files unchanged\nsha256 %s' % (a[3], len(f0), len(others), hashlib.sha256(f0).hexdigest()))
    elif len(a) == 4 and a[0] == 'exe':
        if os.path.abspath(a[1]) == os.path.abspath(a[3]): sys.exit('the new program needs its own file name')
        t = open(a[2], 'rb').read(); assert t[:8] == b'FFX60PK1', 'not a patch data file'; D = json.loads(zlib.decompress(t[8:])); d = open(a[1], 'rb').read()
        elf = next((e for e in D['games'] if hashlib.sha256(d).hexdigest() == D['sha256'][e]), None)
        if not elf: sys.exit('this is not an untouched ffx_phyreApp.elf / ffx2_phyreApp.elf of version 1.01 (CUSA01244): nothing written')
        g = D['games'][elf]; E, n = edits(d, [(va, bytes.fromhex(b)) for va, b in g['lines']]); w = bytearray(d)
        for o, b in E: w[o:o + len(b)] = b
        open(a[3], 'wb').write(w); assert open(a[3], 'rb').read() == bytes(w) and len(w) == len(d), 'reading the new file back'
        print('%s: patch %s, %d places, %d loader pointers\n%s written, sha256 %s' % (g['name'], g['version'], len(E) - n, n, a[3], hashlib.sha256(w).hexdigest()))
    else: sys.exit(''.join(l[2:] for l in open(__file__, encoding='utf-8') if l.startswith('#'))[:1100])


ORIG = {'ffx_phyreApp.elf': 'd198dad5d361d270edd45ebe06fffbdcb9945a02b85484c1165f195f17f6e4d9',
        'ffx2_phyreApp.elf': 'bfd3e3910ffa1a8066be43de1accb037dc8117c62d16e1559249bf4cc252d052'}
if __name__ == '__main__': main()

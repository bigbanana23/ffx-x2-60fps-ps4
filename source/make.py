# make.py UPDATE.pkg   build the patch of both games from the source, using your own original 1.01 update package (CUSA01244).
#   The package is only read. Results: out/cheats/FFX/CUSA01244.xml, out/cheats/FFX-2/CUSA01244.xml, out/patcher/ffx60_patch.dat
#   At the end the results are compared with the published files next to this folder.
#   extracted/, analysis/ and build/ then hold game code: never share them (.gitignore keeps them out of the repository).
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__)); REPO = os.path.dirname(HERE)
PKGTOOL = os.path.join(REPO, 'patcher', 'ffx60pkg.py')
V_FFX, V_FFX2, V_DATA = '1.4', '1.3', '1.5'
FFX_FLAGS = ('--test14 --ui --synchold --mag030 --mag028 --mag020 --magnodes --magmods --mag018 --mag031 --mag032 --mag027 '
             '--pcrows --meshfix --story --release').split()
NOHOST = '127.0.0.1'                                  # log address of test builds; not used in the release build


def run(*a):
    print('>', ' '.join(os.path.basename(x) if os.path.isabs(x) else x for x in a), flush=True)
    r = subprocess.run([sys.executable, *a], cwd=HERE, capture_output=True, text=True)
    if r.returncode: sys.exit(r.stdout + r.stderr)


def main():
    if len(sys.argv) != 2 or not os.path.isfile(sys.argv[1]): sys.exit('usage: python make.py UPDATE.pkg   (your original 1.01 update of CUSA01244)')
    pkg = os.path.abspath(sys.argv[1]); os.chdir(HERE)
    for d in ('extracted/v1.01', 'analysis/x2', 'build', 'patch/x2', 'out/cheats/FFX', 'out/cheats/FFX-2', 'out/patcher'): os.makedirs(d, exist_ok=True)
    sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(PKGTOOL)); import ffx60pkg, hashlib
    p = ffx60pkg.Pkg(pkg)
    for elf, want in ffx60pkg.ORIG.items():
        d = p.read(elf)
        if hashlib.sha256(d).hexdigest() != want: sys.exit('%s in this package is not the untouched 1.01 version (CUSA01244)' % elf)
        f = 'extracted/v1.01/' + elf; open(f, 'wb').write(d); run('tools/unself.py', f, f[:-4] + '.dec.elf')
    run('tools/mkasktext.py')
    run('tools/build.py', NOHOST, *FFX_FLAGS)
    run('tools/x2/build_x2.py', '--test17rel', NOHOST)
    a = [f for f in os.listdir('patch') if f.startswith('next_test14_') and f.endswith('.xml')]
    if len(a) != 1: sys.exit('patch/ holds more than one FFX build: empty it and start again')
    x1, x2, dat = 'out/cheats/FFX/CUSA01244.xml', 'out/cheats/FFX-2/CUSA01244.xml', 'out/patcher/ffx60_patch.dat'
    run('tools/mkplay.py', 'patch/' + a[0], x1, V_FFX)
    run('tools/x2/mkplayx2.py', 'patch/x2/ffx2_test17rel.xml', x2, V_FFX2)
    run(PKGTOOL, 'data', x1, x2, dat, V_DATA)
    same = True
    for f in (x1, x2, dat):
        q = os.path.join(REPO, *f.split('/')[1:]); s = os.path.isfile(q) and open(f, 'rb').read() == open(q, 'rb').read(); same &= s
        print('%-32s %s' % (f, 'same as the published file' if s else 'DIFFERENT from the published file'))
    print('done: ' + ('identical to the release' if same else 'built, not identical to the release (normal after a change or with other tool versions)'))


if __name__ == '__main__': main()

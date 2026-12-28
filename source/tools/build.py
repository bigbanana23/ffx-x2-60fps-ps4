# Builds the runtime (src/ffx60.c) and the XML patch.
#   .venv/Scripts/python -I tools/build.py [PC-IP-for-the-TCP-log]
# Outputs: patch/CUSA01244.xml, build/ffx60.elf, analysis/ffx_patched.elf (game ELF with the patch applied, for checks).
import os, sys, struct, subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import ps4elf

BASE = 0x400000
# Prepared features, each off unless named (combinable): written to patch/next_<features>.xml and
# analysis/ffx_patched_<features>.elf so the current test patch stays untouched.
#   --extras   milestone 7 (src/extras.c: battle speed / encounters off by pad combos + on-screen text)
#   --texanim  5b TEXANIM-001 (src/texanim.c: texture animation only on logic passes)
#   --particles 5b MAG-006 + MAG-029 (src/particles.c: particle programs paused on draw-only passes)
#   --magclock 5b MAG-009 (src/magclock.c: magic modules get a tick-rate frame counter via their service table)
#   --battlesel (needs --extras) L3+Circle battle select menu: pick a battle id, Cross starts it (src/extras.c)
#   --dbgmenu  (needs --extras) LS+RS+L1+R1 opens the leftover Virtuos debug menu; a separate cheat option turns it on
#   --fieldfx  5b FX-010 (src/fieldfx.c: field particle programs paused on draw-only passes + draw-op fixes)
#   --test10   battlesel dbgmenu extras magclock particles texanim, as the numbered test patch (old test 10)
#   --test11   test 10 + fieldfx, written as the numbered test patch patch/CUSA01244.xml (test 11)
#   --mag025   5b MAG-025 (src/mag025.c: battle effect-unit scripts held on draw-only passes + follow guard)
#   --test12   test 11 + LOOPDEFER + pad latch (UI-017)
#   --test13   test 12 + mag025
#   --mapclock 5b CLK-002 (src/mapclock.c: map/BG keyframe animation clock at wall-clock speed)
#   --test14   test 13 + mapclock
#   --ui       5c UI rows (src/ui.c: fades, title water, minimap arrow, underwater wave, Fury poll, Sphere Grid)
#   --cheats   (needs --extras) test cheats: L3+R2 all abilities, L3+L2 max stats, L3+R1 whole party (option)
#   --synchold 5c CLK-013 (src/synchold.c: SyncData cutscenes at stock 30 Hz pacing)
#   --mag030   5c MAG-030 (src/mag030.c: OPP effect handlers' state held on draw-only passes)
#   --pcrows   W2S-001, MAG-026, FX-010 FREEDEFER / KEYADD (src/pcrows.c)
#   --mag020   MAG-020 (src/mag020.c: family-X effect node walk draws only on draw-only passes; Bad Breath)
#   --mag028   5c MAG-028 (src/mag028.c, needs particles: pause flag left at 1 by magic modules reset)
#   --magnodes magic module node rules on draw-only passes (src/magnodes.c: MAG-017 Meteor Strike, MAG-022 Hellfire)
#   --mag018   MAG-018 (src/mag018.c, needs --magmods: family-E modules' stale exec-pause cache; Ixion + MAG-008)
#   --mag031   MAG-031 (src/mag031.c, needs --mag018: Penance Obliteration counter held on draw-only passes; untested)
#   --mag032   MAG-032 (src/mag032.c, needs mag025: family-B updates (Nova/Oblivion camera) replayed held with MAG-008)
#   --mag027   MAG-027 (src/mag027.c + mag027_tab.h from tools/an_evt.py, needs --mag018: magic event starts on ticks only)
#   --magmods  magic module locator (src/magmods.c: logs each magic PRX's start address)
#   --remote   PC remote control over the TCP log (src/remote.c; needs a --test14 base); drive it with tools/ffxctl.py
#   A numbered test plus features (--test14 --ui ...) writes patch/next_test14_<features>.xml, never CUSA01244.xml.
#   --release  the build for players: with the same flags as the tested build it leaves out remote control, save swap, log (file, network, thread),
#              test cheats, battle select and debug menu; the XML has only the main entry.  EXTRA_F="--story --release" (tools/mk.sh)
#   --chunk=N  bytes of runtime code per XML line (default 1024; tests 1-11 used 64)
CHUNK = next((int(a[8:]) for a in sys.argv[1:] if a.startswith('--chunk=')), 1024)
FEATURES = sorted(a[2:] for a in sys.argv[1:] if a.startswith('--') and not a.startswith('--chunk='))
TESTNO = next((n for n in (14, 13, 12, 11, 10) if 'test%d' % n in FEATURES), 0)
TEST10 = TESTNO != 0
ADDON = []      # prepared features on top of a numbered test (--test14 --ui): written as next_test14_<addons>.xml
if TEST10:
    ADDON = [f for f in FEATURES if not f.startswith('test')]
    FEATURES = sorted(set(['battlesel', 'dbgmenu', 'extras', 'magclock', 'particles', 'texanim'] + \
    (['fieldfx'] if TESTNO >= 11 else []) + (['mag025'] if TESTNO >= 13 else []) + \
    (['mapclock'] if TESTNO >= 14 else []) + ADDON))
RELEASE = 'release' in FEATURES
if RELEASE: FEATURES = [f for f in FEATURES if f not in ('remote', 'saveswap', 'cheats', 'battlesel', 'dbgmenu', 'camdbg')]
for f in FEATURES:
    if f not in ('release', 'extras', 'texanim', 'particles', 'magclock', 'battlesel', 'dbgmenu', 'fieldfx', 'mag025', 'mapclock',
                 'ui', 'cheats', 'synchold', 'mag030', 'mag028', 'mag020', 'magnodes', 'magmods', 'mag018', 'mag031', 'mag032', 'mag027', 'remote', 'meshfix', 'saveswap', 'pcrows', 'camdbg', 'story'):
        sys.exit('unknown feature --' + f)
for f in ('battlesel', 'dbgmenu', 'cheats'):
    if f in FEATURES and 'extras' not in FEATURES: sys.exit('--%s needs --extras' % f)
if 'remote' in FEATURES and 'battlesel' not in FEATURES: sys.exit('--remote needs --extras --dbgmenu --battlesel (or a --test14 base)')
if 'mag018' in FEATURES and 'magmods' not in FEATURES: sys.exit('--mag018 needs --magmods')
if 'mag031' in FEATURES and 'mag018' not in FEATURES: sys.exit('--mag031 needs --mag018 --magmods')
if 'mag027' in FEATURES and 'mag018' not in FEATURES: sys.exit('--mag027 needs --mag018 --magmods')
if 'mag032' in FEATURES and 'mag025' not in FEATURES: sys.exit('--mag032 needs --mag025 (or a --test13+ base)')
if 'mag028' in FEATURES and 'particles' not in FEATURES: sys.exit('--mag028 needs --particles (or a --test14 base)')
if 'battlesel' in FEATURES and 'dbgmenu' not in FEATURES: sys.exit('--battlesel needs --dbgmenu (it is the menu page 7)')
ARGS = [a for a in sys.argv[1:] if not a.startswith('--')]
EXTRAS = 'extras' in FEATURES
TEXANIM = 'texanim' in FEATURES
PARTICLES = 'particles' in FEATURES
MAGCLOCK = 'magclock' in FEATURES
FIELDFX = 'fieldfx' in FEATURES
DBGMENU = 'dbgmenu' in FEATURES
TAG = ('test%d_' % TESTNO + '_'.join(ADDON) if ADDON else '') if TEST10 else '_'.join(FEATURES)
HOST = ARGS[0] if ARGS else '192.168.1.100'
if len(HOST) > 15 or HOST.count('.') != 3: sys.exit('log host must be an IPv4 address like 192.168.1.20')
GAME = os.path.join(ROOT, 'extracted', 'v1.01', 'ffx_phyreApp.dec.elf')
B = os.path.join(ROOT, 'build')
IMPORTS = ['malloc', 'memcpy', 'memcmp', 'memset','vsnprintf', 'sceKernelGetProcessTime', 'sceKernelUsleep', 'sceKernelOpen', 'sceKernelWrite',
           'scePthreadCreate', 'sceNetInit', 'sceNetSocket', 'sceNetConnect', 'sceNetSend', 'sceNetSocketClose',
           'sceNetInetPton', 'sceNetHtons', 'sceNetSetsockopt', 'sceVideoOutSetFlipRate', 'sceNetRecv',
           'sinf', 'cosf', 'acosf', 'asinf', 'atan2f']

if RELEASE: IMPORTS = [n for n in IMPORTS if not n.startswith('sceNet') and n not in
                       ('vsnprintf', 'sceKernelUsleep', 'sceKernelOpen', 'sceKernelWrite', 'scePthreadCreate')]   # the link fails if one is still used

# Game sites redirected to the runtime: (vaddr, original bytes, opcode, runtime symbol, why)
SG_MAINLOOP, SCE_SETFLIPRATE, CAM_FINALIZE, CH_DRAWMAIN = 0x344100, 0x7c7b90, 0x2bb7c0, 0x32fe00
def rel(site, to): return struct.pack('<i', to - (site + 5))
SITES = [
    (0x345f21, b'\xe8' + rel(0x345f21, SG_MAINLOOP), b'\xe8', 'pace_entry', 'runner: call pace_entry instead of Sg_MainLoop'),
    (0xfb812, b'\xe9' + rel(0xfb812, SCE_SETFLIPRATE), b'\xe9', 'flip_entry', 'SetFlipInterval: always flip at 60 Hz'),
] + [(va, b'\xe8' + rel(va, CAM_FINALIZE), b'\xe8', 'cam_finalize_hook', 'Sg_MainLoop: viewport finalize -> camera smoothing')
     for va in (0x345544, 0x3457ac, 0x3457cd)] + \
    [(va, b'\xe8' + rel(va, CH_DRAWMAIN), b'\xe8', 'act_draw_hook', 'Sg_MainLoop: Ch_DrawMain -> character smoothing')
     for va in (0x3456b2, 0x345785)] + \
    [(0x3453fe, b'\xe8' + rel(0x3453fe, 0x27a990), b'\xe8', 'mag_dispatch_hook',
      'Sg_MainLoop exec==0 fallback: overlay dispatch -> summon speed fix (option)')] + \
    [(0x32b8f2, b'\xe8' + rel(0x32b8f2, 0x3264a0), b'\xe8', 'lim_step_hook', 'Ch_UpdateAllActors: Ch_StepMotion -> limb half steps'),
     (0x326579, b'\xe8' + rel(0x326579, 0x339290), b'\xe8', 'lim_seq_hook', 'Ch_StepMotion: Ch_SeqFrame -> gate on extra steps'),
     (0x345440, b'\xe8' + rel(0x345440, 0x32cc60), b'\xe8', 'lim_noskel_hook', 'Sg_MainLoop: Ch_NoSkelPass -> render-only limb walk')] + \
    [(va, b'\xe8' + rel(va, 0x32aa00), b'\xe8', 'lim_motev_hook', 'Ch_NoSkelPass: Ch_MotevDispatch -> gate for walked actors')
     for va in (0x32cddd, 0x32ce7d)] + \
    [(0x32fdc9, b'\xe8' + rel(0x32fdc9, 0x328c80), b'\xe8', 'cloth_attach_hook', 'cloth job: attach -> skip for walked actors'),
     (0x32fdd1, b'\xe8' + rel(0x32fdd1, 0x335140), b'\xe8', 'cloth_sim_hook', 'cloth job: Verlet step -> skip for walked actors'),
     (0x32fde0, b'\xe8' + rel(0x32fde0, 0x32f560), b'\xe8', 'cloth_deform_hook', 'cloth job: deform -> skip for walked actors')]
if TESTNO >= 12:   # UI-017 (from test 12c); the hook code is always compiled, the sites only from test 12
    SITES += [(va, b'\xe8' + rel(va, 0x39e110), b'\xe8', 'pad_latch_hook', 'Sg_MainLoop: pad latch -> logic passes only')
              for va in (0x344991, 0x34419f)]
if EXTRAS:
    IMPORTS.append('scePadReadState')
    SITES += [
        (0xfaf48, b'\xe8' + rel(0xfaf48, 0x7c7c20), b'\xe8', 'pad_hook', 'pad update: scePadReadState -> key combos'),
        (0x37cd34, b'\xe8' + rel(0x37cd34, 0x265e00), b'\xe8', 'enc_hook', 'field: random encounter roll -> encounters off'),
        (0x13ef5b, b'\xe8' + rel(0x13ef5b, 0x17beb0), b'\xe8', 'osd_draw',
         'frame draw: memory overlay draw -> also the top-right text'),
    ]
if 'cheats' in FEATURES:
    SITES += [(0x2a6460, bytes.fromhex('bf11000000'), b'\xe9', 'ai_rand',
               'battle AI script rand (function 15, Btl_Rand stream 17) -> forced value when set (Zanmato tests)')]
if 'battlesel' in FEATURES:
    SITES += [(0x1cbbce, b'\xe8' + rel(0x1cbbce, 0x2c25b0), b'\xe8', 'bs_start',
               'debug battle page start -> battle request (like the encounter roll)')]
if TEXANIM:
    SITES += [(0x32cbe7, b'\xe8' + rel(0x32cbe7, 0x253f30), b'\xe8', 'texanim_hook',
               'skeleton job: texture animation step -> logic passes only')]
if PARTICLES:   # entry hook: 5-byte jmp over push rbp; mov rbp,rsp; 1st byte of push r15 (ppp_tramp replays them)
    SITES += [(0x1fa630, bytes.fromhex('554889e541'), b'\xe9', 'ppp_hook',
               'Ppp_ProgramStep entry -> particle pause on draw-only passes (PRX + effect-unit callers)')]
if FIELDFX:     # FX-010; jne sites keep their 0f 85 opcode, only the target moves (see src/fieldfx.c)
    SITES += [(0x1eb37d, b'\xe8' + rel(0x1eb37d, 0x1fa7a0), b'\xe8', 'fx_hook',
               'field particle loop: step 0x1fa7a0 -> paused on draw-only passes (FX-010)'),
              (0x1fa810, bytes.fromhex('418b471885'), b'\xe9', 'fx_spawn', 'field particle step: spawn loop -> logic passes only'),
              (0x1fad19, bytes.fromhex('4c8975d08b'), b'\xe9', 'fx_rs', 'field particle step: loop restart -> deferred to the next logic step'),
              (0x214c91, bytes.fromhex('0f85090d0000'), b'\x0f\x85', 'fx_g1', 'shape draw op 1: pause gate -> still draws'),
              (0x215818, bytes.fromhex('4c89b588fd'), b'\xe9', 'fx_i1', 'shape draw op 1: integrate -> skipped while paused'),
              (0x215e91, bytes.fromhex('0f85590d0000'), b'\x0f\x85', 'fx_g2', 'shape draw op 2: pause gate -> still draws'),
              (0x216a69, bytes.fromhex('4c89b580fd'), b'\xe9', 'fx_i2', 'shape draw op 2: integrate -> skipped while paused')]
MAG025 = 'mag025' in FEATURES
MAPCLOCK = 'mapclock' in FEATURES
if MAPCLOCK:    # CLK-002: the 4 map animation functions' clock getter calls
    SITES += [(va, b'\xe8' + rel(va, to), b'\xe8', sym, 'map animation: %s -> wall-clock map clock (CLK-002)' % what)
              for va, to, sym, what in ((0x43eb57, 0x43e6c0, 'mk_fc', 'frame counter x2'), (0x43ec61, 0x43e6c0, 'mk_fc', 'frame counter x2'),
                                        (0x43f0d0, 0x43e6c0, 'mk_fc', 'frame counter x2'), (0x43f249, 0x43e6c0, 'mk_fc', 'frame counter x2'),
                                        (0x43eb62, 0x43e6b0, 'mk_vb', 'pass counter'), (0x43ec58, 0x43e6b0, 'mk_vb', 'pass counter'),
                                        (0x43f0c7, 0x43e6b0, 'mk_vb', 'pass counter'), (0x43f240, 0x43e6b0, 'mk_vb', 'pass counter'))]
if MAG025:      # MAG-025; inner sites are 5-byte jmps to stubs that replay the overwritten instructions (src/mag025.c)
    SITES += [(0x2f425d, b'\xe8' + rel(0x2f425d, 0x305fb0), b'\xe8', 'm25_exe',
               'effect frame: OPU walk pass 1 -> held on draw-only passes (MAG-025)'),
              (0x3062ee, bytes.fromhex('480fbfd148'), b'\xe9', 'm25_s', 'OPU walker: stream entry -> WAIT-0 streams held'),
              (0x30639f, bytes.fromhex('488d543210'), b'\xe9', 'm25_d', 'OPU walker: WAIT countdown -> kept while held'),
              (0x306346, bytes.fromhex('488d0563be'), b'\xe9', 'm25_h1', 'OPU walker: EXE handler -> deny list while held'),
              (0x306370, bytes.fromhex('498b978000'), b'\xe9', 'm25_h2', 'OPU walker: PRX handler -> deny list while held'),
              (0x306440, bytes.fromhex('410fb78516'), b'\xe9', 'm25_n', 'OPU walker: next stream -> repeat detection'),
              (0x3064db, bytes.fromhex('410fbf8d12'), b'\xe9', 'm25_g', 'OPU walker: position integration -> paused while held'),
              (0x306708, bytes.fromhex('4c89ef4889'), b'\xe9', 'm25_f', 'OPU walker: follow call -> NULL target guard')]
UI = 'ui' in FEATURES
if UI:          # 5c UI rows (src/ui.c); UI-SPH-002 lives in particles.c (needs --particles)
    SITES += [(0x1862e3, b'\xe8' + rel(0x1862e3, 0x159a90), b'\xe8', 'blur_copy',
               'zoom blur draw: picture -> stored picture, logic passes only (UI-BLUR)'),
              (0x140537, b'\xe8' + rel(0x140537, 0x19b450), b'\xe8', 'blur_alpha',
               'motion blur strength (fade code) -> square root on paced passes (UI-BLUR)'),
              (0x11734f, b'\xe9' + rel(0x11734f, 0x19b450), b'\xe9', 'blur_alpha',
               'motion blur strength (setter 0x341390) -> square root on paced passes (UI-BLUR)'),
              (0x13b588, b'\xe8' + rel(0x13b588, 0x19b450), b'\xe8', 'blur_alpha',
               'camera blur of rooms 152 / 601 (frame draw 0x13b2b0) -> square root on paced passes (UI-BLUR2)'),
(0x345ada, b'\xe8' + rel(0x345ada, 0x341730), b'\xe8', 'ui_fade',
               'Sg_MainLoop: screen fade update -> state held on draw-only passes (UI-001)'),
              (0x43c48a, b'\xe8' + rel(0x43c48a, 0x445810), b'\xe8', 'ui_grid',
               'distortion grid draw -> wave phase step at tick rate (UI-013)'),
              (0x4553c5, b'\xe9' + rel(0x4553c5, 0x4553d0), b'\xe9', 'ui_minimap',
               'minimap draw (mode 1) -> arrow pulse held on draw-only passes (UI-014)'),
              (0x45cd5c, b'\xe9' + rel(0x45cd5c, 0x4553d0), b'\xe9', 'ui_minimap',
               'minimap draw -> arrow pulse held on draw-only passes (UI-014)'),
              (0x1181ca, b'\xe9' + rel(0x1181ca, 0x14e650), b'\xe9', 'ui_water',
               'title screen water flipbook -> frame held on draw-only passes (UI-021)'),
              (0x345f02, b'\xe8' + rel(0x345f02, 0x161cb0), b'\xe8', 'ui_fury',
               'runner: Fury stick poll -> once per tick (UI-022)'),
              (0x3a92fe, bytes.fromhex('410fb74ffc'), b'\xe9', 'ui_names',
               'battle party window: status name countdown -> held on draw-only passes (UI-NAMES)'),
              (0x41231b, bytes.fromhex('488d05beaf'), b'\xe9', 'ui_scroll',
               'battle lists: scrolling of too wide text -> held on draw-only passes (UI-SCROLL)'),
              (0x1403ae, b'\xe8' + rel(0x1403ae, 0x1853b0), b'\xe8', 'ui_sheet',
               'sheet effect draw: kept picture -> renewed on logic passes only (UI-BLUR3)'),
              (0x3a88e5, b'\xe8' + rel(0x3a88e5, 0x3aa630), b'\xe8', 'ui_msg',
               'battle windows: sliding message line -> offset held on draw-only passes (UI-MSG)'),
              (0x265c9b, b'\xe9' + rel(0x265c9b, 0x28a420), b'\xe9', 'ui_count',
               'battle windows: countdown numbers -> pulse held on draw-only passes (UI-COUNT)'),
              (0x40b560, b'\xe9' + rel(0x40b560, 0x5f7600), b'\xe9', 'ui_sph_update',
               'Sphere Grid task: update -> logic passes only (UI-SPH-001)')]
# 8-byte absolute pointers written over relocation-filled data (zero in the file): (vaddr, runtime symbol, why)
DATA = []
if MAG025:
    DATA += [(0xa5e868, 'm25_prx', 'magic service table +0x1660: OPU walker -> held on draw-only passes (MAG-025)'),
             (0xa5e928, 'm25_trail', 'magic service table +0x1720: trail op -> no point appended on draw-only passes (MAG-025)')]
if 'mag028' in FEATURES:   # entry of the pause-flag setter 0x1ec5f0: lea rax,[flag] (7 bytes) -> jmp m28_set
    SITES += [(0x1ec5f0, bytes.fromhex('488d05d1db'), b'\xe9', 'm28_set',
               'particle pause flag setter -> remembers the wanted value (MAG-028)')]
if 'mag032' in FEATURES:   # src/mag025.c m32_walk: no unit delete inside a replayed walk
    SITES += [(0x306b00, bytes.fromhex('554889e541'), b'\xe9', 'm32_del', 'effect unit delete: refused during a camera replay (MAG-032)')]
if 'pcrows' in FEATURES:   # src/pcrows.c: W2S-001, MAG-026, FX-010 FREEDEFER / KEYADD
    if not (FIELDFX and PARTICLES and 'mag020' in FEATURES): sys.exit('--pcrows needs --fieldfx --particles --mag020')
    SITES += [(va, b'\xe8' + rel(va, 0x6270a0), b'\xe8', 'w2s_hook', '2D HUD animation set: keyframes at tick rate (W2S-001)')
              for va in (0x627487, 0x62750e)] + [
        (0x1fada7, bytes.fromhex('4c89f7e871'), b'\xe9', 'pcr_fd', 'field particle step: free at end of life -> next logic step'),
        (0x22c4f9, bytes.fromhex('418b073b43'), b'\xe9', 'pcr_key', 'field particle op: keyed add skipped while paused')]
if 'mag020' in FEATURES:   # 0x45fde0 (service table +0xda8): node walk call
    SITES += [(0x45fe63, b'\xe8' + rel(0x45fe63, 0x4628e0), b'\xe8', 'm20_walk',
               'family-X effect node walk -> draw callbacks only on draw-only passes (MAG-020, Bad Breath)')]
if 'magnodes' in FEATURES: # overlay dispatch pass 1: call [r12+0x20] -> mn_thunk (r12 = module object)
    SITES += [(0x27aa3d, bytes.fromhex('41ff542420'), b'\xe8', 'mn_thunk',
               'overlay dispatch pass 1 -> magic module node rules on draw-only passes (MAG-017 Meteor Strike, MAG-022 Hellfire)')]
if 'magmods' in FEATURES:  # MagicFile_Start: module start call -> also note the module's start address
    SITES += [(0x5a4811, b'\xe8' + rel(0x5a4811, 0x7c8860), b'\xe8', 'mm_start',
               'MagicFile_Start: module start -> log its address (magic module locator)')]
if 'mag018' in FEATURES:   # MagicFile Unload 0x5a4460: its 3 callers -> m18_unload (drops tracked modules first)
    SITES += [(va, op + rel(va, 0x5a4460), op, 'm18_unload',
               'MagicFile Unload -> forget family-E modules before the module is unloaded (MAG-018)')
              for va, op in ((0x345fbe, b'\xe9'), (0x5a4250, b'\xe8'), (0x5a4b6e, b'\xe8'))]
if 'meshfix' in FEATURES:  # particle mesh builders 0x24b970 / 0x24bc..: create call -> skipped with 0 textures
    SITES += [(va, b'\xe8' + rel(va, 0x24bf60), b'\xe8', 'mesh_hook',
               'particle mesh builder: create -> skipped while the texture count is 0 (Thunder crash)')
              for va in (0x24bbdb, 0x24bca9)]
if 'remote' in FEATURES:  # probe commands mods/find/call (src/remote.c)
    IMPORTS += ['sceKernelGetModuleInfo', '__error']
    SITES += [(0x28d4d1, b'\xe8' + rel(0x28d4d1, 0x3ab550), b'\xe8', 'lab_menu', 'battle turn: command window -> combat lab (test)')]
if 'saveswap' in FEATURES:  # save reads -> /data/ffx_swap.bin when present (src/saveswap.c)
    IMPORTS += ['sceKernelRead', 'sceKernelClose']
    SITES += [(0x1784ef, b'\xe8' + rel(0x1784ef, 0x176740), b'\xe8', 'ss_rd1', 'save read (stat/open/read) -> save swap file')] + \
             [(va, b'\xe8' + rel(va, 0x176860), b'\xe8', 'ss_rd2', 'save read into buffer -> save swap file')
              for va in (0x177fcc, 0x17824c, 0x1788ea)]
if 'mag030' in FEATURES:   # OPP handler table 0xa42110 (relocation-filled): ops 1, 9, 10, 17
    DATA += [(0xa42110 + 8 * op, 'm30_op%d' % op, 'OPP handler table op %d -> state held on draw-only passes (MAG-030)' % op)
             for op in (1, 9, 10, 17)]
if MAGCLOCK:
    DATA += [(0xa5d208 + 0x7a8, 'mc_getter', 'magic service table +0x7a8: frame-counter getter -> tick-rate getter'),
             (0xa5d208 + 0x17e0, 'mc_counter', 'magic service table +0x17e0: frame-counter pointer -> tick-rate counter')]
if 'camdbg' in FEATURES:   # debug: log the view a magic module copies (service +0x16a0, stock 0x2b7790)
    DATA += [(0xa5d208 + 0x16a0, 'mv_view', 'magic service table +0x16a0: copy game view -> logged copy (debug)')]
if 'mag027' in FEATURES: DATA += [(0xa5d208 + 0x7e8, 'm27_exec', 'magic service table +0x7e8: exec count -> effects that skip their whole draw at 0 (MAG-027)')]
CAVE2 = (0x62ffa0, 0x63c760)   # dead Gnm code (no xrefs/relocs/exports): overwritten, so its bytes are not zero
CAVE3 = (0x38cfa0, 0x38f690)   # 11 dead game functions, same check
CAVE4 = (0xe6720, 0xe8bf0)     # one dead 9.4 KB game function, same check
RAW = [(0xf86d4, b'\x8b\x31', b'\x31\xf6', 'boot: first flip rate 60 Hz')]
if UI: RAW += [(0x84e580, struct.pack('<f', 0.098), struct.pack('<f', 0.049), 'full-screen sheet effect 0x184fd0: timer step per pass halved')]
# UI-BLUR2: camera blur (only rooms 152 ptkl1400 and 601, 2bb635): +0x630 of the renderer 1 -> 0.45 -> 1 per drawn frame, twice as fast at 60
if UI: RAW += [(0x848a2c, struct.pack('<f', -0.05), struct.pack('<f', -0.025), 'camera blur 0x13b2b0: step down per pass halved'),
               (0x848a34, struct.pack('<f', 0.01), struct.pack('<f', 0.005), 'camera blur 0x13b2b0: step up per pass halved')]
def rip(va, op, to): return op + struct.pack('<i', to - (va + len(op) + 4))
if 'story' in FEATURES:   # src/story.c: three more rows in the game's Config menu; Story Mode
    if not UI or not EXTRAS or 'synchold' not in FEATURES: sys.exit('--story needs --ui --extras --synchold')
    RAW = [r for r in RAW if r[0] not in (0x84e580, 0x848a2c, 0x848a34)]   # instead: these three read a value that follows the mode
    ADDSS = b'\xc5\xfa\x58\x05'
    SITES += [(va, rip(va, ADDSS, at), ADDSS, sym, 'per-pass fade: step for the current frame rate')
              for va, at, sym in ((0x184ffc, 0x84e580, 'g_k_sheet'), (0x13b2fe, 0x848a2c, 'g_k_blurdn'), (0x13b33c, 0x848a34, 'g_k_blurup'))]
    SITES += [(0x3c76e0, rip(0x3c76e0, b'\xc5\xfa\x10\x05', 0x867970), b'\xc5\xfa\x10\x05', 'cm_rowsf', 'Config menu: row step for 11 rows'),
              (0x3c7d49, rip(0x3c7d49, b'\x48\x89\x05', 0x13668e8)[:5], b'\xe8', 'cm_list', 'Config menu: list of rows + 60 FPS, Story Mode, Shortcuts')] + \
             [(va, b'\xe8' + rel(va, 0x3cf510), b'\xe8', 'cm_text', 'Config menu: row text') for va in (0x3c7795, 0x3c7b2d)] + \
             [(0x3c7c80, b'\xe8' + rel(0x3c7c80, 0x3cf720), b'\xe8', 'cm_help', 'Config menu: help line'),
              (0x2706f8, b'\xe8' + rel(0x2706f8, 0x281a50), b'\xe8', 'sm_loot', 'rewards of a defeated monster -> Story Mode'),
              (0x36fb58, b'\xe8' + rel(0x36fb58, 0x5fcb70), b'\xe8', 'sm_newgame', 'New Game: sphere grid chosen -> more questions after the soundtrack'),
              (0x365b73, b'\xe8' + rel(0x365b73, 0x373340), b'\xe8', 'sm_msg', 'message window text -> New Game questions'),
              (0x370174, b'\xe8' + rel(0x370174, 0x373340), b'\xe8', 'sm_msg', 'choice window text -> New Game questions'),
              (0x37023f, b'\xe8' + rel(0x37023f, 0x373210), b'\xe8', 'sm_cursor', 'choice window: first answer -> New Game questions'),
              (0x36ff20, b'\xe8' + rel(0x36ff20, 0x3731b0), b'\xe8', 'sm_choice', 'soundtrack window answered -> New Game questions'),
              (0x369f60, b'\xe8' + rel(0x369f60, 0x3731b0), b'\xe8', 'sm_confirm', 'choice window answered -> New Game questions'),
              (0x3c6e8a, b'\xe8' + rel(0x3c6e8a, 0x296350), b'\xe8', 'sm_sound', 'soundtrack setter -> keeps the pick during our questions')]
    SITES += [(0x19d852, b'\xe8' + rel(0x19d852, 0x5b16e0), b'\xe8', 'mv_hook', 'video update: still running? -> Options twice skips the video'),
              (0x26fb71, b'\xe8' + rel(0x26fb71, 0x282f00), b'\xe8', 'hit_stub', 'hit applied to a character -> invincible party')] + \
             [(va, b'\xe8' + rel(va, 0x271a80), b'\xe8', 'pois_hook', 'poison damage -> invincible party') for va in (0x29b306, 0x29acd8)]
    PG = lambda va: rip(va, b'\x0f\xb6\x05', 0x13668e5)      # movzx eax, byte [pages]
    RAW += [(0x3c7d4e, rip(0x3c7d49, b'\x48\x89\x05', 0x13668e8)[5:], b'\x66\x90', 'Config menu: rest of the replaced store'),
            (0x3c742f, b'\xb0\x07', b'\xb0\x0a', 'Config menu: last row 7 -> 10'),
            (0x3c7576, PG(0x3c7576) + b'\xc1\xe0\x03', b'\xb8\x0b\0\0\0\x0f\x1f\x44\0\0', 'Config menu: 11 rows (cursor)'),
            (0x3c7cad, rip(0x3c7cad, b'\x8a\x05', 0x13668e5) + bytes.fromhex('0fb6c883e101c1e103'),
             b'\xb0\x01\xb9\x0b\0\0\0' + bytes.fromhex('0f1f840000000000'), 'Config menu: 11 rows (draw)'),
            (0x3c7eb1, PG(0x3c7eb1) + b'\xc1\xe0\x03', b'\xb8\x0b\0\0\0\x0f\x1f\x44\0\0', 'Config menu: 11 rows (open)')]
if FIELDFX:
    RAW += [(0x234b9f, bytes.fromhex('0f85c30f0000'), bytes.fromhex('660f1f440000'),
             'pyrefly draw op: pause gate -> nop (draws while paused)')]

def zig(*args):
    r = subprocess.run([sys.executable, '-m', 'ziglang', *args], capture_output=True, text=True)
    if r.returncode: sys.exit(' '.join(args[:2]) + ' failed:\n' + r.stdout + r.stderr)

def read_elf(path):
    d = open(path, 'rb').read()
    shoff, = struct.unpack_from('<Q', d, 0x28); shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x3a)
    sh = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * shentsize) for i in range(shnum)]
    # allocated PROGBITS sections only (.text, .rodata, .cfg): the load segments also carry the ELF header page
    blobs = [(s[3], d[s[4]:s[4] + s[5]]) for s in sh if s[1] == 1 and s[2] & 2 and s[5]]
    syms = {}
    for s in sh:
        if s[1] == 2:  # SHT_SYMTAB
            strtab = sh[s[6]]
            for i in range(0, s[5], 24):
                nm, info, other, shn, val, size = struct.unpack_from('<IBBHQQ', d, s[4] + i)
                o = strtab[4] + nm; name = d[o:d.index(b'\0', o)].decode()
                if name: syms[name] = val
    relocs = [s for s in sh if s[1] in (4, 9)]
    return blobs, syms, relocs

def main():
    os.makedirs(B, exist_ok=True)
    game = ps4elf.Elf(GAME)
    with open(os.path.join(B, 'imports.ld'), 'w') as f:
        for n in IMPORTS:
            at = game.plt_of(n)
            if len(at) != 1: sys.exit('import %s: %d stubs' % (n, len(at)))
            f.write('%s = BASE + 0x%x;\n' % (n, at[0]))
    obj, elf = os.path.join(B, 'ffx60.o'), os.path.join(B, 'ffx60.elf')
    zig('cc', '-target', 'x86_64-freestanding-none', '-mcpu=btver2', '-O2', '-ffreestanding', '-fno-builtin',
        '-fno-stack-protector', '-fno-sanitize=all', '-fno-pic', '-fno-pie', '-mcmodel=small', '-fno-unwind-tables',
        '-fno-asynchronous-unwind-tables', '-Wall', '-Werror', *['-DFFX60_' + f.upper() for f in FEATURES], '-c', os.path.join(ROOT, 'src', 'ffx60.c'), '-o', obj)
    ld = os.path.join(ROOT, 'src', 'ffx60.ld')
    if 'remote' in FEATURES or RELEASE:    # main cave is full: string literals go to cave 2 (other builds keep their layout)
        t = open(ld).read().replace('*(.cave2) *(.cave2.ro) }', '*(.cave2) *(.cave2.ro) *(.rodata.str*) }')
        ld = os.path.join(B, 'ffx60_remote.ld')
        open(ld, 'w').write(t)
    zig('ld.lld', '-T', ld, '-L', B, '--no-pie', '-static', '-nostdlib',
        '-o', elf, obj)
    blobs, syms, relocs = read_elf(elf)
    if relocs: sys.exit('linked runtime still has relocation sections')

    data = bytearray(game.d)
    def put(va, b, orig=None):
        cur = game.read(va, len(b))
        want = orig if orig is not None else b'\0' * len(b)
        if cur != want: sys.exit('%x (+%d bytes): expected %s.., found %s.. (wrong game version or overlap?)'
                                 % (va, len(b), want[:16].hex(), cur[:16].hex()))
        o = game.off(va); data[o:o + len(b)] = b

    if 'story' in FEATURES:       # fields of the state block g that game code reads
        import re
        out_ = subprocess.run([sys.executable, '-m', 'ziglang', 'cc', '-target', 'x86_64-freestanding-none', '-mcpu=btver2', '-ffreestanding',
            '-DFFX60_OFFS', '-S', '-o', os.path.join(B, 'offs.s'), '-w', *['-DFFX60_' + f.upper() for f in FEATURES], os.path.join(ROOT, 'src', 'ffx60.c')], capture_output=True, text=True)
        offs = dict(re.findall(r'OFFS (\w+) \$?(\d+)', open(os.path.join(B, 'offs.s')).read()))
        if len(offs) != 3: sys.exit('no field offsets: ' + out_.stderr[:500])
        for k, v in offs.items(): syms['g_' + k] = syms['g'] + int(v)
    lines, size = [], 0
    for va_rt, b in blobs:
        va = va_rt - BASE
        dead = any(lo <= va and va + len(b) <= hi for lo, hi in (CAVE2, CAVE3, CAVE4))
        put(va, b, game.read(va, len(b)) if dead else None); size += len(b)
        for i in range(0, len(b), CHUNK):
            chunk = b[i:i + CHUNK]
            if dead or any(chunk): lines.append((BASE + va + i, chunk.hex(), None))
    lines.insert(0, (None, None, 'runtime %s bytes' % size))
    for va, orig, op, sym, why in SITES:
        new = op + struct.pack('<i', syms[sym] - BASE - (va + len(op) + 4))
        put(va, new, orig); lines.append((BASE + va, new.hex(), why))
    for va, sym, why in DATA:
        new = struct.pack('<Q', syms[sym])
        put(va, new, bytes(8)); lines.append((BASE + va, new.hex(), why))
    for va, orig, new, why in RAW:
        put(va, new, orig); lines.append((BASE + va, new.hex(), why))
    PATCHED = os.path.join(ROOT, 'analysis', 'ffx_patched_%s.elf' % TAG if TAG else 'ffx_patched.elf')
    XMLOUT = 'next_%s.xml' % TAG if TAG else 'CUSA01244.xml'
    open(PATCHED, 'wb').write(data)
    meta = '''              AppVer="01.01"
              AppElf="ffx_phyreApp.elf"'''
    def opt(name, note, sym):
        return f'''
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS: {name}"
              Note="Needs the main patch. {note}"
              Author="ffx-60fps PS4 port"
              PatchVer="0.10"
{meta}>
        <PatchList>
            <Line Type="bytes" Address="0x{syms[sym]:08x}" Value="01"/>
        </PatchList>
    </Metadata>'''
    if RELEASE: opt = lambda *a: ''; syms.update(cfg_host=0)
    extras_meta = ''
    extras_meta += opt('camera smoothing off', 'For A/B checks: the camera is drawn at its tick position on in-between '
                       'frames (no camera interpolation, SMOOTH-001).', 'cfg_nosmooth')
    extras_meta += opt('character smoothing off', 'For A/B checks: character positions are not interpolated on '
                       'in-between frames (SMOOTH-002).', 'cfg_noactors')
    extras_meta += opt('limb smoothing off', 'For A/B checks: limbs animate at 30 Hz again (no half-step motion; also '
                       'turns off cloth hold).', 'cfg_nolimbs')
    extras_meta += opt('limb pose fixes off', 'For A/B checks: no pose fixes against twisted bones on in-between frames.',
                       'cfg_nonets')
    extras_meta += opt('cloth hold off', 'For A/B checks: cloth and hair are not held at their tick shape on in-between '
                       'frames.', 'cfg_nocloth')
    if DBGMENU:
        extras_meta += opt('debug menu cheat (LS+RS+L1+R1)',
                           'Press L3+R3+L1+R1 together to open / close the leftover developer debug menu. L1/R1 change page, '
                           'Up/Down move the cursor, Left/Right change a value, Cross confirms. The game ignores the pad '
                           'while it is open. Experimental: save first.', 'cfg_dbgmenu')
    if 'cheats' in FEATURES:
        extras_meta += opt('test cheats (L3+R2 spells, L3+L2 stats, L3+R1 party)',
                           'On the field (not in battle): L3+R2 every character learns every ability (all spells); '
                           'L3+L2 Tidus..Rikku get HP 99999 / MP 9999 and all base stats 255; L3+R1 Tidus..Rikku all '
                           'join the party so you can switch early. Changes your save data once saved: use a spare '
                           'save slot.', 'cfg_cheats')
        extras_meta += opt('no haste (test)', 'In battle, party members lose Haste every frame, also Auto-Haste from '
                           'equipment (for animation-speed checks).', 'cfg_nohaste')
    if 'cheats' in FEATURES:   # raw-line option: game code replaced while it is on (works without the main patch)
        G = 0x18a08f80 + 0x3d48
        def ripmov(at):        # mov eax,999999999; mov [rip+d],eax (11 bytes; d from the end of the store)
            return bytes.fromhex('b8ffc99a3b8905') + struct.pack('<i', G - (at + 11))
        ig = [(0x2971b0, '488d05c91d77188b80483d0000c3', ripmov(0x2971b0) + b'\xc3',
               'gil getter: sets and returns 999,999,999'),
              (0x2971f0, '488d0d891d77188b91483d0000b8ffffffff', ripmov(0x2971f0) + bytes.fromhex('31c0c3'),
               'gil spend: never deducts (gil kept at max)')]
        body = ''
        for va, orig, nb, why in ig:
            if game.read(va, len(nb)) != bytes.fromhex(orig)[:len(nb)]: sys.exit('gil option site %x changed' % va)
            body += '            <!-- %s -->\n            <Line Type="bytes" Address="0x%08x" Value="%s"/>\n' % (why, BASE + va, nb.hex())
        extras_meta += f'''
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS: infinite gil (test)"
              Note="Gil stays at 999,999,999: reading gil sets it to max and spending never deducts (shops, Yojimbo). Saving keeps the max gil: use a spare slot."
              Author="ffx-60fps PS4 port"
              PatchVer="0.1"
{meta}>
        <PatchList>
{body}        </PatchList>
    </Metadata>'''
    if EXTRAS:
        extras_meta += opt('key combos off', 'Turns off L3+Triangle (battle speed 2x/4x/8x), L3+Square (random encounters '
                           'off), L3+Circle (invincible) and the debug menu combo.', 'cfg_noextras')
    if PARTICLES:
        extras_meta += opt('particle fix off', 'For A/B checks: particle programs step on every frame again (MAG-006/029).',
                           'cfg_noppp')
    if MAGCLOCK:
        extras_meta += opt('magic clock fix off', 'For A/B checks: magic effects read the every-frame counter again (MAG-009).',
                           'cfg_nomagclk')
    if TEXANIM:
        extras_meta += opt('texture animation fix off', 'For A/B checks: character texture animation steps on every '
                           'frame again (TEXANIM-001).', 'cfg_notexanim')
    if FIELDFX:
        extras_meta += opt('field particle fix off', 'For A/B checks: field particles (rain, lightning, field lights, '
                           'pyreflies) step on every frame again (FX-010).', 'cfg_nofx')
    if MAG025:
        extras_meta += opt('effect script fix off', 'For A/B checks: battle effect scripts (magic, skills, enemy moves) '
                           'step on every frame again (MAG-025).', 'cfg_nom25')
    if MAPCLOCK:
        extras_meta += opt('map animation fix off', 'For A/B checks: map animations (e.g. water light on rocks) run '
                           'on the every-frame clock again (CLK-002).', 'cfg_nomapclk')
    if 'mag028' in FEATURES:
        extras_meta += opt('pause flag fix off', 'For A/B checks: a particle pause flag left at 1 by a magic effect is no '
                           'longer reset (MAG-028).', 'cfg_nom28')
    if 'mag030' in FEATURES:
        extras_meta += opt('OPP effect fix off', 'For A/B checks: battle OPP effect units (keyframes, sub-particles, '
                           'texture scroll, trails, e.g. Wakka\'s ball) step on every frame again (MAG-030).', 'cfg_nom30')
    if 'mag020' in FEATURES:
        extras_meta += opt('family-X node fix off', 'For A/B checks: family-X magic effects (e.g. Bad Breath) step their '
                           'effect nodes on every frame again (MAG-020; Bad Breath then soft-locks).', 'cfg_nom20')
    if 'magnodes' in FEATURES:
        extras_meta += opt('magic node fixes off', 'For A/B checks: Meteor Strike and Hellfire step their effect nodes on '
                           'every frame again (MAG-017 / MAG-022; e.g. the fireball flies before the throw ends).', 'cfg_nomn')
        extras_meta += opt('Hellfire rock skip off', 'For A/B checks: Hellfire\'s rock node runs on every frame again '
                           '(experimental part of MAG-022; turn on if the rock flickers).', 'cfg_nomnrock')
        extras_meta += opt('magic record clock hold off', 'For A/B checks: Meteor Strike / Hellfire particle record clocks '
                           '(start delay, age, callbacks) run on every frame again (MAG-016).', 'cfg_nomn016')
    if 'mag018' in FEATURES:
        extras_meta += opt('family-E pause fix off', 'For A/B checks: family-E magic effects keep a stale paused state '
                           'from frames without a game tick (MAG-018; with the summon speed fix Ixion soft-locks).', 'cfg_nom18')
        extras_meta += opt('family-E phase fix off', 'For A/B checks: family-E magic effects advance on the frames '
                           'between game ticks again, half a frame out of step (Ixion\'s sphere jumps every frame).',
                           'cfg_m18phoff')
    if 'mag031' in FEATURES:
        extras_meta += opt('Penance counter fix off', 'For A/B checks: Penance\'s Obliteration counter steps on every '
                           'frame again (MAG-031; body lights skipped, fade 2x).', 'cfg_nom31')
    if 'mag032' in FEATURES:
        extras_meta += opt('family-B camera fix off', 'For A/B checks: with the summon speed fix, Nova / Oblivion and '
                           'other family-B effects draw the battle camera on frames without a game tick again '
                           '(MAG-032; camera flickers).', 'cfg_nom32')
    if 'mag027' in FEATURES:
        extras_meta += opt('event timeline fix off', 'For A/B checks: magic effect events (Doom and 47 more modules) '
                           'can start twice again, on a frame without a game tick and on the next tick (MAG-027).',
                           'cfg_nom27')
    if 'synchold' in FEATURES:
        extras_meta += opt('cutscene sync hold off', 'For A/B checks: wall-clock synced (SyncData) cutscenes run with 60 fps '
                           'pacing again instead of stock 30 fps (CLK-013; voices may drift out of sync).', 'cfg_nosync')
        extras_meta += opt('60 fps off (stock 30 Hz)', 'For A/B checks: flips at 30 Hz and runs every pass as a logic '
                           'pass whenever the game asks 30 Hz (stock pacing); hooks, log, remote and cheats stay on.',
                           'cfg_stock30')
    if 'meshfix' in FEATURES:
        extras_meta += opt('mesh fix off', 'For A/B checks: particle meshes are created even with zero textures again '
                           '(Thunder crashes at 60 fps).', 'cfg_nomesh')
    if UI:
        extras_meta += opt('UI fixes off', 'For A/B checks: screen fades, title water, minimap arrow, underwater wave, '
                           'Fury stick polling and Sphere Grid fixes off (UI-001/013/014/021/022/SPH).', 'cfg_noui')
    if 'pcrows' in FEATURES:   # last, so the other option indexes stay
        extras_meta += opt('late PC fixes off', 'For A/B checks: 2D HUD animations (overdrive prompts), Vorban\'s Mortar '
                           'records, field particle frees and keyed light shafts step on every frame again (W2S-001, '
                           'MAG-026, FX-010 FREEDEFER / KEYADD).', 'cfg_nopcr')

    out = []
    for addr, val, why in lines:
        if why: out.append('            <!-- %s -->' % why)
        if addr is not None: out.append('            <Line Type="bytes" Address="0x%08x" Value="%s"/>' % (addr, val))
    adds = (['battle speed 2x/4x/8x (L3+Triangle) + random encounters off (L3+Square)'] if EXTRAS else []) + \
           (['battle select (L3+Circle)'] if 'battlesel' in FEATURES else []) + \
           (['debug menu cheat option'] if DBGMENU else []) + \
           (['texture animation at tick rate'] if TEXANIM else []) + \
           (['particle programs at tick rate'] if PARTICLES else []) + \
           (['magic frame counter at tick rate'] if MAGCLOCK else []) + \
           (['field particles at tick rate'] if FIELDFX else []) + \
           (['battle effect scripts at tick rate'] if MAG025 else []) + \
           (['map animations at tick rate'] if MAPCLOCK else []) + \
           (['UI fixes (fades, title water, minimap, underwater wave, Fury, Sphere Grid)'] if UI else [])
    title = ('test 14: test 13 + map animations at tick rate (CLK-002)') if TESTNO == 14 else \
        ('test 13: test 12 + battle effect scripts at tick rate (MAG-025)') if TESTNO == 13 else \
        ('test 12: test 11 + field particle loop restart fix + draw-op log') if TESTNO == 12 else \
        ('test 11: test 10 + field particles at tick rate (FX-010)') if TESTNO == 11 else \
        ('test 10: test 9 + ' + ' + '.join(adds)) if TEST10 else \
        ('prepared, untested: test 9 + ' + ' + '.join(adds)) if adds else \
        'test 9: pacing + camera + characters + limbs + pose fixes + first speed fixes + log; pose fixes run from a 2nd code cave'
    if ADDON: title = 'prepared, untested: test %d + %s' % (TESTNO, ' + '.join(ADDON))
    if 'mag018' in FEATURES and 'mag032' in FEATURES:     # summon fix default on (src/ffx60.c cfg_mag008)
        m8name, m8val = 'summon speed fix off', '00'
        m8note = ('Needs the main patch. For A/B checks: summons and overlay effects get their extra update on '
                  'frames without a game tick again (MAG-008 off; summons run 2x fast).')
    else:
        m8name, m8val = 'summon speed fix (experimental)', '01'
        m8note = ('Needs the main patch. Summon and overlay choreography at normal speed (skips their extra update '
                  'on draw-only frames). On PC this soft-locks some summons (e.g. Ixion) without more fixes: save first.')
    xml = f'''<?xml version="1.0" encoding="utf-8"?>
<Patch>
    <TitleID>
        <ID>CUSA01244</ID>
    </TitleID>
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS ({title})"
              Note="Flips at 60 Hz, logic at 30 Hz, camera and character positions drawn at 60 fps (interpolated), limbs animated at 60 fps (engine half-step motion, with pose fixes against twisted bones; cloth and hair keep their tick shape on in-between frames), writes a diagnostics log. Speed fixes: camera tweens/shakes, battle RNG stream, effect wave clocks and the fallback camera ease step once per tick.{' Particles, magic effects, texture animation and field particles at tick rate. Extras: L3+Triangle battle speed, L3+Square encounters off, L3+Circle battle select.' if TESTNO >= 11 else ' Particles and magic effects may still run 2x fast.'}"
              Author="ffx-60fps PS4 port"
              PatchVer="{'0.%d' % TESTNO if TESTNO else '0.10' if TAG else '0.9'}"
{meta}>
        <PatchList>
{chr(10).join(out)}
        </PatchList>
    </Metadata>
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS: send log to PC"
              Note="Needs the main patch. Set Value to your PC's IP address and run tools/loglisten.py on the PC (TCP port 50060)."
              Author="ffx-60fps PS4 port"
              PatchVer="0.2"
{meta}>
        <PatchList>
            <Line Type="utf8" Address="0x{syms['cfg_host']:08x}" Value="{HOST}"/>
        </PatchList>
    </Metadata>
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS: speed fixes off"
              Note="Needs the main patch. For A/B checks: turns off the speed fixes (and the summon fix option)."
              Author="ffx-60fps PS4 port"
              PatchVer="0.6"
{meta}>
        <PatchList>
            <Line Type="bytes" Address="0x{syms['cfg_nofix']:08x}" Value="01"/>
        </PatchList>
    </Metadata>
    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX 60 FPS: {m8name}"
              Note="{m8note}"
              Author="ffx-60fps PS4 port"
              PatchVer="0.6"
{meta}>
        <PatchList>
            <Line Type="bytes" Address="0x{syms['cfg_mag008']:08x}" Value="{m8val}"/>
        </PatchList>
    </Metadata>{extras_meta}
</Patch>
'''
    if RELEASE: xml = xml[:xml.index('</Metadata>')] + '</Metadata>\n</Patch>\n'
    open(os.path.join(ROOT, 'patch', XMLOUT), 'w', newline='\n').write(xml)

    p = ps4elf.Elf(PATCHED)
    print('runtime: %d bytes at %#x; pace_entry %#x flip_entry %#x pace_pre %#x cfg_host %#x' %
          (size, blobs[0][0], syms['pace_entry'], syms['flip_entry'], syms['pace_pre'], syms['cfg_host']))
    for va in (syms['pace_entry'] - BASE, syms['flip_entry'] - BASE, 0x345f1c, 0xfb80e, 0xf86d4):
        for ins in p.dis(va, 7 if va == syms['pace_entry'] - BASE else 2): print('   ', p.fmt(ins))
        print()
    print('wrote patch/%s (%d lines)' % (XMLOUT, sum(1 for l in lines if l[0])))

if __name__ == '__main__':
    main()

# Builds the FFX-2 runtime (src/x2/x2fps.c) and its XML patch, then audits the result. Offline only.
#   .venv/Scripts/python -I tools/x2/build_x2.py --test1|--test2|... PC-IP
#   test1 = pacing + holds + log; test2 = + camera + characters; test3 = + first speed fixes;
#   test4 = + limbs, cloth, character textures, model re-listing; test5 = + map animation clocks, minimap, Garment Grid;
#   test6 = + effect blink lists, script draws, glow pass order; test7 = + particles; test8 = + effect scripts; test9 = + effect nodes;
#   test10 = + zero-part mesh crash fix (X2-CRASH1); test11 = + effect stamp fix (Holy crash of FFX); test12 = + fades / camera shake of 94 effects (X2-SHAKE)
#   test13 = + effect-node engine of 79 effects (X2-NODES)
#   test14 = + newborn particles, random state of the effects (X2-RNG)
# Outputs: patch/x2/ffx2_<test>.xml, build/x2/<test>/, analysis/x2/ffx2_<test>.elf (patched game code for checks; private).
import os, sys, struct, subprocess, re, bisect, hashlib
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
os.chdir(ROOT)
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(ROOT, 'tools')); sys.path.insert(0, os.path.join(ROOT, 'tools', 'x2'))
import ps4elf, x2

BASE = 0x400000
TESTS = {'test1': (), 'test2': ('CAM', 'ACT'), 'test3': ('CAM', 'ACT', 'FIX'), 'test4': ('CAM', 'ACT', 'FIX', 'LIMB'),
         'test5': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI'),
         'test6': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK'),
         'test7': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP'),
         'test8': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU'),
         'test9': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU', 'FAMX'),
         'test10': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU', 'FAMX', 'MESH'),
         'test11': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU', 'FAMX', 'MESH', 'STAMP'),
         'test12': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU', 'FAMX', 'MESH', 'STAMP', 'KEEP'),
         'test13': ('CAM', 'ACT', 'FIX', 'LIMB', 'UI', 'BLINK', 'PPP', 'OPU', 'FAMX', 'MESH', 'STAMP', 'KEEP', 'NODES')}
TESTS['test14'] = TESTS['test13'] + ('NEWB',)            # + newborn particles and the effects' random state (X2-RNG)
TESTS['test15'] = TESTS['test14'] + ('HOLD',)            # + 16 single spots that step in drawing code
TESTS['test16'] = TESTS['test15'] + ('LATE',)            # + particle restarts wait for programs that are off the screen (FX-LATE of FFX)
TESTS['test17'] = TESTS['test16'] + ('OPT',)             # + Config menu rows: Frame Rate, Story Mode, Cheat Shortcuts (battle speed, no random battles, invincible); Options twice = skip a video
# testNrc = testN + test helper: remote control and loading a save from a file (src/x2/x2rc.c); never for playing
TESTS.update({t + 'rc': f + ('RC',) for t, f in list(TESTS.items())})
TESTS['test17rel'] = TESTS['test17'] + ('RELEASE',)       # for players: no log (file, network, thread); the XML has only the main entry
TESTS['test15rcc'] = TESTS['test15rc'] + ('TRACECAM',)    # debug: order of the camera writes in room 59
TESTS['test15rct'] =TESTS['test15rc'] + ('TRACE759',)    # debug: party mask and loading steps of effect 759 in the log
flags = [a[2:] for a in sys.argv[1:] if a.startswith('--')]; args = [a for a in sys.argv[1:] if not a.startswith('--')]
if len(flags) != 1 or flags[0] not in TESTS or len(args) != 1: sys.exit(open(__file__).read().split('\nimport')[0])
TEST, HOST = flags[0], args[0]
if len(HOST) > 15 or HOST.count('.') != 3: sys.exit('log host must be an IPv4 address')
FEAT = TESTS[TEST]
VER = '0.' + TEST[4:]
B = 'build/x2/' + TEST
IMPORTS = ['malloc', 'memcpy', 'memcmp', 'memset', 'vsnprintf', 'sceKernelGetProcessTime', 'sceKernelUsleep', 'sceKernelOpen',
           'sceKernelWrite', 'scePthreadCreate', 'sceNetInit', 'sceNetSocket', 'sceNetConnect', 'sceNetSend', 'sceNetSocketClose',
           'sceNetInetPton', 'sceNetHtons', 'sceNetSetsockopt', 'sceVideoOutSetFlipRate']
if 'RELEASE' in FEAT: IMPORTS = [n for n in IMPORTS if not n.startswith('sceNet') and n not in
                                 ('vsnprintf', 'sceKernelUsleep', 'sceKernelOpen', 'sceKernelWrite', 'scePthreadCreate')]   # the link fails if one is still used
if 'LIMB' in FEAT: IMPORTS += ['sinf', 'cosf', 'acosf', 'asinf', 'atan2f']
if 'RC' in FEAT: IMPORTS += ['sceNetRecv', 'sceKernelRead', 'sceKernelClose', 'sceKernelGetModuleInfo', '__error']
if 'OPT' in FEAT: IMPORTS += ['scePadReadState']
game = ps4elf.Elf(x2.X2)
FLIP = game.plt_of('sceVideoOutSetFlipRate')[0]
CAVE = (0xb2c2c0, 0xb3319c); CAVE2 = (0x75c4f0, 0x768cb0)

# Branch sites redirected to the runtime: (vaddr, opcode, stock target, runtime symbol, why). The original bytes are
# computed from the stock target and compared with the game file.
SITES = [(0x33adec, 0xe8, 0x338f10, 'pace_entry', 'backlog runner: Sg_MainLoop -> pace_entry'),
         (0xfb602, 0xe9, FLIP, 'flip_hook', 'SetFlipInterval: always flip at 60 Hz (stock rate while a hold is on)')]
RAW = [(0xf84c4, '8b31', '31f6', 'boot: first flip rate 60 Hz')]
STUBS = []    # (vaddr, original bytes, opcode, runtime symbol, why): a branch to an asm stub, padded with nops to the original length
if 'CAM' in FEAT:
    SITES += [(va, 0xe8, 0x351d30, 'cam_finalize_hook', 'Sg_MainLoop: Cam_ViewportFinalize -> camera smoothing')
              for va in (0x339f52, 0x33a1f5, 0x33a488, 0x33a4b1)]
    SITES += [(0x3529f6, 0xe8, 0x10baf0, 'cam_fov_hook', 'Cam_ViewportFinalize: Gfx_SetCameraFov -> recorded'),
              (0x3529ff, 0xe8, 0x10bb30, 'cam_aspect_hook', 'Cam_ViewportFinalize: Gfx_SetCameraAspect -> recorded')]
if 'ACT' in FEAT:
    SITES += [(va, 0xe8, 0x3f1350, 'act_draw_hook', 'Sg_MainLoop: Ch_DrawMain -> character smoothing')
              for va in (0x33a114, 0x33a1c1, 0x33a3b3, 0x33a460)]
if 'FIX' in FEAT:
    SITES += [(0x339e09, 0xe8, 0x307910, 'mag_dispatch_hook', 'Sg_MainLoop exec==0 fallback: effect dispatch -> skipped on draw-only passes'),
              (0x33a9e7, 0xe8, 0x405df0, 'fade_hook', 'Sg_MainLoop tail: screen fade update -> steps on ticks only'),
              (0x338ff1, 0xe8, 0x465e40, 'pad_latch_hook', 'Sg_MainLoop: pad latch -> logic passes only'),
              (0x33abcb, 0xe8, 0x465e40, 'pad_latch_hook', 'Sg_MainLoop frame sync: pad latch -> logic passes only')]

if 'LIMB' in FEAT:
    SITES += [(0x3ec1d7, 0xe8, 0x3e69a0, 'lim_step_hook', 'Ch_UpdateAllActors: Ch_StepMotion -> limb half steps'),
              (0x3e6a78, 0xe8, 0x3fbfa0, 'lim_seq_hook', 'Ch_StepMotion: Ch_SeqFrame -> not on extra steps'),
              (0x339e4b, 0xe8, 0x3ed880, 'lim_noskel_hook', 'Sg_MainLoop: Ch_NoSkelPass -> in-between limb walk'),
              (0x3eda5d, 0xe8, 0x3eab60, 'lim_motev_hook', 'Ch_NoSkelPass: Ch_MotevDispatch -> logic passes only'),
              (0x3edafd, 0xe8, 0x3eab60, 'lim_motev_hook', 'Ch_NoSkelPass: Ch_MotevDispatch -> logic passes only'),
              (0x3f1259, 0xe8, 0x3e8f60, 'cloth_attach_hook', 'cloth job: attach -> logic passes only'),
              (0x3f1261, 0xe8, 0x3f7c80, 'cloth_sim_hook', 'cloth job: time step -> logic passes only'),
              (0x3f1270, 0xe8, 0x3f09e0, 'cloth_deform_hook', 'cloth job: deform -> logic passes only'),
              (0x3f2ac8, 0xe8, 0x3e8f60, 'cloth_attach_hook', 'Ch_DrawMain cloth loop: attach -> logic passes only'),
              (0x3f2ad0, 0xe8, 0x3f7c80, 'cloth_sim_hook', 'Ch_DrawMain cloth loop: time step -> logic passes only'),
              (0x3f2ae4, 0xe8, 0x3f09e0, 'cloth_deform_hook', 'Ch_DrawMain cloth loop: deform -> logic passes only'),
              (0x3f273e, 0xe8, 0x108630, 'chr_add_hook', 'Ch_DrawMain loop 3: model listed -> recorded for draw-only passes'),
              (0x3ec491, 0xe8, 0x207760, 'texanim_hook', 'skeleton job: character texture step -> logic passes only')]
if 'UI' in FEAT:
    SITES += [(va, 0xe8, 0x4ebfd0, 'mk_fc', 'map animation: frame clock -> half rate') for va in (0x4ec3c8, 0x4ec500, 0x4ec9c0, 0x4ecb4e)]
    SITES += [(va, 0xe8, 0x4ebfc0, 'mk_vb', 'map animation: vblank clock -> half rate') for va in (0x4ec3d2, 0x4ec4f7, 0x4ec9a7, 0x4ecb45)]
    SITES += [(va, 0xe9, 0x5047b0, 'minimap_hook', 'minimap draw -> its steps on logic passes only') for va in (0x5047a5, 0x50bedc)]
    SITES += [(va, 0xe8, 0x2d3060, 'ky_walk_hook', 'Garment Grid window walk -> steps on logic passes only') for va in (0x21a371, 0x2c4a9c, 0x2c4b11, 0x2d9dba)]
    SITES += [(0x471bf5, 0xe8, 0x2d9ba0, 'ky_draw_hook', 'Garment Grid layer draw -> steps on logic passes only')]
if 'BLINK' in FEAT:
    SITES += [(0x3b249f, 0xe8, 0x382490, 'task_hook', 'battle script op 0x12: one-pass draw task -> queued again on draw-only passes'),
              (0x3b2523, 0xe8, 0x382490, 'task_hook', 'battle script ops 0xa / 0xb: the same'),
              (0x5a82f9, 0xe8, 0x1163d0, 'hd_order_hook', 'effect script: pass order request -> kept on draw-only passes'),
              (0x5b442f, 0xe8, 0x1163d0, 'hd_order_hook', 'effect script: the same')]
if 'PPP' in FEAT:
    SITES += [(0x2cb517, 0xe8, 0x5445a0, 'ppp_unit_hook', 'menu particles: program step -> held on draw-only passes'),
              (0x3bd925, 0xe8, 0x5445a0, 'ppp_unit_hook', 'effect objects: program step -> held on draw-only passes'),
              (0x5134b2, 0xe8, 0x5445a0, 'ppp_stock_hook', 'effect records: program step -> restarts at the stock moment'),
              (0x5445b7, 0xe8, 0x3c9360, 'ppp_override_hook', 'Ppp_ProgramStep: pause override -> not inside held steps'),
              (0x532593, 0xe8, 0x5456c0, 'ppp_field_hook', 'map particles: program step -> held on draw-only passes')]
    STUBS += [(0x544fd6, '418b471841894618', 0xe8, 'ppp_restart1', 'Ppp_ProgramStep: particle restart -> at the next real step'),
              (0x545d40, '418b471841894618', 0xe8, 'ppp_restart2', 'map particle step: particle restart -> at the next real step'),
              (0x550c71, '418b063b4318', 0xe8, 'ppp_keyadd', 'pppKeLnsLp: keyed add -> not while paused'),
              (0x5881d0, '0f8e3a010000', 0xe9, 'ppp_sub1', 'pppDrawShapeCamera: sub-particles step only when not paused'),
              (0x5891ab, '0f8e3f010000', 0xe9, 'ppp_sub2', 'pppDrawShapeCameraDisPos: the same'),
              (0x5887b8, '0f85320b0000', 0x0f85, 'ppp_gate2', 'pppDrawShapeCameraDisPos: draws while paused, no spawn'),
              (0x55a437, '8b4308488b8d80feffff4101840cb0020000', 0xe9, 'ppp_tail3', 'pppKeShpTail3: skipped-render step only when not paused')]
    RAW += [(0x587792, '0f85780b0000', '0f8525030000', 'pppDrawShapeCamera: draws while paused (jumps past the spawn to 0x587abd)'),
            (0x55a414, '7533', '9090', 'pppKeShpTail3: draws while paused'),
            (0x564b03, '0f85cb000000', '909090909090', 'pppop_flash: tint also while paused')]
if 'OPU' in FEAT:
    SITES += [(0x3bd548, 0xe8, 0x3be810, 'opu_game0', 'effect scripts, update walk -> held on draw-only passes'),
              (0x3bd601, 0xe8, 0x3be810, 'opu_game1', 'effect scripts, draw walk -> held on draw-only passes')]
    STUBS += [(0x3bec6d, '4d89ee418b3c84', 0xe9, 'opu_h', 'script walker: stream loop'),
              (0x3becc8, '480fbf8b16020000', 0xe9, 'opu_s', 'script walker: stream entry'),
              (0x3bed59, '4a8d4c2110', 0xe9, 'opu_d', 'script walker: WAIT countdown'),
              (0x3becfc, '4c89bb30020000', 0xe9, 'opu_h1', 'script walker: handler of the game'),
              (0x3bed20, '498b9680000000', 0xe9, 'opu_h2', 'script walker: handler of the module'),
              (0x3bedf0, '0fb78316020000', 0xe9, 'opu_n', 'script walker: next stream'),
              (0x3bee37, '6683bb1202000000', 0xe9, 'opu_g', 'script walker: movement'),
              (0x3bef9e, '488d050b238100', 0xe9, 'opu_f', 'script walker: follow call')]
if 'FAMX' in FEAT:
    SITES += [(0x511446, 0xe8, 0x513e10, 'famx_walk_hook', 'effect nodes: walk -> draws only on draw-only passes'),
              (0x44dc3e, 0xe8, 0x533c00, 'ppp_stop_hook', 'script sets the particle pause: noted'),
              (0x516fb3, 0xe8, 0x533c00, 'ppp_stop_hook', 'script sets the particle pause: noted'),
              (0x51710e, 0xe8, 0x533c00, 'ppp_stop_hook', 'script sets the particle pause: noted')]
if 'KEEP' in FEAT:
    SITES += [(0x33a8dd, 0xe8, 0x307910, 'mag_draw_hook', 'Sg_MainLoop: effect dispatch that draws -> fade / shake state put back after draw-only passes')]
if 'NODES' in FEAT:
    SITES += [(0x33a92d, 0xe8, 0x381e70, 'tasks_hook', 'Sg_MainLoop: draw tasks -> the same holds as the effect dispatch')]
if 'MESH' in FEAT:
    SITES += [(va, 0xe8, 0x5a55b0, 'mesh_hook', 'particle mesh builder: create -> skipped while the part count is 0 (crash)')
              for va in (0x5a530b, 0x5a53d9)]
if 'HOLD' in FEAT:
    SITES += [(va, 0xe8, t, h, 'one-pass draw task -> queued again on draw-only passes') for va, t, h in (
              (0x3a5cb8, 0x382350, 'xtask0'), (0x3a5d65, 0x3823b0, 'xtask1'), (0x3a5d75, 0x382420, 'xtask2'), (0x3a5d85, 0x382490, 'xtask3'),
              (0x3aa6fc, 0x382490, 'xtask3'), (0x3ab36f, 0x382490, 'xtask3'), (0x3c5f59, 0x382490, 'xtask3'), (0x5c0e91, 0x382490, 'xtask3'),
              (0x3b25b0, 0x3823b0, 'xtask1'), (0x51cd86, 0x382350, 'xtask0'), (0x51d023, 0x382350, 'xtask0'))]
    SITES = [(va, op, t, {'cam_fov_hook': 'fin_fov_hook', 'cam_aspect_hook': 'fin_aspect_hook'}.get(h, h), w) for va, op, t, h, w in SITES]
    SITES += [(0x5092c0, 0xe8, 0x10baf0, 'map_fov_hook', 'map camera: field of view kept for the draw-only pass'),
              (0x5092cc, 0xe8, 0x10bb30, 'map_aspect_hook', 'map camera: aspect kept for the draw-only pass')]
    SITES += [(0x56e973, 0xe8, 0x1884f0, 'hb_vadd', 'rain drops: step on ticks only'),
              (0x3d282a, 0xe8, 0x1884f0, 'hb_vadd', 'battle-start shatter: angles on ticks only'),
              (0x3d2925, 0xe8, 0x1884f0, 'hb_vadd', 'battle-start shatter: the same'),
              (0x14486f, 0xe8, 0x1b7ea0, 'blur_hook', 'motion blur: weight for 60 pictures per second'),
              (0x114dff, 0xe9, 0x1b7ea0, 'blur_hook', 'motion blur setter: the same'),
              (0x144760, 0xe8, 0x19b830, 'sheet_hook', 'sheet effect: pictures exchanged back after draw-only passes'),
              (0x144777, 0xe8, 0x19c770, 'blur2_hook', 'picture blur: request of a tick kept for the draw-only pass'),
              (0x137c3c, 0xe8, 0x19c770, 'blur2_hook', 'picture blur: the same'),
              (0x19c895, 0xe8, 0x1638d0, 'hb_zoom', 'zoom blur: picture stored on ticks only')]
    STUBS += [(0x31cd35, 'c4c17a118520180000', 0xe8, 'hb_count', 'countdown number: colour pulse on ticks only'),
              (0x36ce8e, 'c4817a11442714', 0xe8, 'hb_spin', 'battle sprites: turn on ticks only'),
              (0x4f37fc, 'c5f857c0c4c17a5a8c24c8ac0600', 0xe9, 'hb_sheet', 'map distortion sheet: clocks on ticks only'),
              (0x3edb51, 'c5fa59057fa25a00', 0xe8, 'hb_camh', 'camera height offset: fades on ticks only'),
              (0x532077, '8d48ff41890f85c0', 0xe8, 'hb_delay', 'map particles: start delay counts ticks'),
              (0x56dbbc, '8d5001668916', 0xe8, 'hb_dot0', 'effect dots: age on ticks only'),
              (0x56dbc2, 'c5fa105ef4', 0xe8, 'hb_dot1', 'effect dots: x'),
              (0x56dbd8, 'c5fa1066f8', 0xe8, 'hb_dot2', 'effect dots: y'),
              (0x56dbf2, 'c5fa1066fc', 0xe8, 'hb_dot3', 'effect dots: z'),
              (0x472f47, 'ffc20fb7f2', 0xe8, 'hb_scroll', 'battle window: sliding text counts ticks'),
              (0x57f597, '418b5e1c8d0c1e', 0xe8, 'hb_filt0', 'pppDrawFilter: scroll x on ticks only'),
              (0x57f5ae, '41034e2041898c04c8000000', 0xe8, 'hb_filt1', 'pppDrawFilter: scroll y on ticks only'),
              (0x57cc7c, 'c4c17a118794000000', 0xe8, 'hb_mb0', 'MegaBirth particles at the cut-off plane: dimmed on ticks only'),
              (0x575cc7, 'c4c17a114754', 0xe8, 'hb_mb1', 'MegaBirth particles, second kind: the same'),
              (0x58df7b, 'c4c17a10442410', 0xe8, 'hb_wind', 'pppEiWfacc: wind pushes on ticks only')]
    STUBS += [(va, '0500020000', 0xe8, 'hb_flare', 'lens flare picture: next frame on ticks only') for va in (0x5a0767, 0x5a02df, 0x5a0ba5, 0x5a1047)]
if 'OPT' in FEAT:
    SITES += [(0x48c94b, 0xe9, 0x314830, 'cm_text', 'Config menu: text of a row or value'),
              (0x48c95b, 0xe9, 0x3148d0, 'cm_help', 'Config menu: help line'),
              (0x440624, 0xe8, 0x2edd40, 'enc_hook', 'field: random battle roll -> Story Mode, random battles off'),
              (0x2f914a, 0xe8, 0x310df0, 'reward_hook', 'rewards of a defeated monster -> Story Mode'),
              (0xfad38, 0xe8, game.plt_of('scePadReadState')[0], 'pad_hook', 'pad read -> L3 shortcuts'),
              (0x10174b, 0xe8, 0x6f01a0, 'mv_hook', 'video still running? -> Options twice ends it'),
              (0x2f9d00, 0xe8, 0x2fd5d0, 'hit_stub', 'a hit is applied -> party invincible'),
              (0x3d22d2, 0xe8, 0x308330, 'shat_end_hook', 'end of the battle-start shatter -> its pieces are no longer drawn'),
              (0x141055, 0xe8, 0x18cd70, 'osd_draw', 'memory overlay draw -> text at the top right')]
    STUBS += [(0x494009, '48890570f8df00', 0xe8, 'cm_list', 'Config menu: list of rows + ours')]
    RAW += [(0x4942b9, 'e82236fdff', '0f1f440000', 'Config menu: scrolling up plays the cursor sound once'),
            (0x49431f, 'e8bc35fdff', '0f1f440000', 'Config menu: scrolling down plays the cursor sound once')]
if 'RC' in FEAT:
    SITES += [(0x17eedd, 0xe9, 0x1874b0, 'sv_load_hook', 'TEST: load request -> from /data/ffx2_swap.bin when it exists'),
              (0x30b0c2, 0xe8, 0x5a6140, 'fx_set_hook', 'TEST: spell file number -> from the fx list'),
              (0x312133, 0xe8, 0x5a6140, 'fx_set_hook', 'TEST: spell file number -> from the fx list')]

def zig(*a):
    r = subprocess.run([sys.executable, '-m', 'ziglang', *a], capture_output=True, text=True)
    if r.returncode: sys.exit(' '.join(a[:2]) + ' failed:\n' + r.stdout + r.stderr)

def read_elf(path):
    d = open(path, 'rb').read()
    shoff, = struct.unpack_from('<Q', d, 0x28); es, n, _ = struct.unpack_from('<HHH', d, 0x3a)
    sh = [struct.unpack_from('<IIQQQQIIQQ', d, shoff + i * es) for i in range(n)]
    blobs = [(s[3], d[s[4]:s[4] + s[5]], bool(s[2] & 4)) for s in sh if s[1] == 1 and s[2] & 2 and s[5]]
    syms = {}
    for s in sh:
        if s[1] != 2: continue
        st = sh[s[6]][4]
        for i in range(0, s[5], 24):
            nm, info, other, shn, val, size = struct.unpack_from('<IBBHQQ', d, s[4] + i)
            name = d[st + nm:d.index(b'\0', st + nm)].decode()
            if name: syms[name] = (val, size)
    if any(s[1] in (4, 9) for s in sh): sys.exit('linked runtime still has relocation sections')
    return blobs, syms

def main():
    os.makedirs(B, exist_ok=True); os.makedirs('patch/x2', exist_ok=True)
    with open(B + '/imports.ld', 'w') as f:
        for n in IMPORTS:
            at = game.plt_of(n)
            if len(at) != 1: sys.exit('import %s: %d stubs' % (n, len(at)))
            f.write('%s = BASE + 0x%x;\n' % (n, at[0]))
    obj, elf = B + '/x2fps.o', B + '/x2fps.elf'
    zig('cc', '-target', 'x86_64-freestanding-none', '-mcpu=btver2', '-O2', '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
        '-fno-sanitize=all', '-fno-pic', '-fno-pie', '-mcmodel=small', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
        '-Wall', '-Werror', '-DVERSION="%s"' % VER, *['-DX2_' + f for f in FEAT], '-c', 'src/x2/x2fps.c', '-o', obj)
    ld = 'src/x2/x2fps.ld'
    if 'RC' in FEAT or 'OPT' in FEAT:                                 # all texts go to cave 2
        s = open(ld).read(); assert s.count('*(.cave2.ro)') == 1
        ld = B + '/x2fps_rc.ld'; open(ld, 'w').write(s.replace('*(.cave2.ro)', '*(.cave2.ro) *(.rodata.str*) *(.rodata.cst*)'))
    zig('ld.lld', '-T', ld, '-L', B, '--no-pie', '-static', '-nostdlib', '-o', elf, obj)
    blobs, syms = read_elf(elf)
    data = bytearray(game.d); used = []
    def put(va, b, orig):
        if game.read(va, len(b)) != orig:
            sys.exit('%x: expected %s, found %s' % (va, orig[:16].hex(), game.read(va, min(len(b), 16)).hex()))
        for a, z in used:
            if va < z and a < va + len(b): sys.exit('%x overlaps another patch line' % va)
        used.append((va, va + len(b)))
        o = game.off(va); data[o:o + len(b)] = b
    lines, size, code = [], 0, []
    for rt, b, x in blobs:
        va = rt - BASE; dead = CAVE2[0] <= va and va + len(b) <= CAVE2[1]
        if not dead and not (CAVE[0] <= va and va + len(b) <= CAVE[1]): sys.exit('blob %x outside the caves' % va)
        put(va, b, game.read(va, len(b)) if dead else bytes(len(b))); size += len(b)
        if x: code.append((va, va + len(b)))
        for i in range(0, len(b), 1024):
            c = b[i:i + 1024]
            if dead or any(c): lines.append((va + i, c, None))
    lines.insert(0, (None, None, 'runtime %d bytes' % size))
    def rel(op, site, to):
        o = bytes([op]) if op < 256 else struct.pack('>H', op)
        return o + struct.pack('<i', to - (site + len(o) + 4))
    for va, op, stock, sym, why in SITES:
        if sym not in syms: sys.exit('missing symbol ' + sym)
        new = rel(op, va, syms[sym][0] - BASE); put(va, new, rel(op, va, stock)); lines.append((va, new, why))
    for va, orig, op, sym, why in STUBS:
        orig = bytes.fromhex(orig); new = rel(op, va, syms[sym][0] - BASE); new += b'\x90' * (len(orig) - len(new))
        put(va, new, orig); lines.append((va, new, why))
    for va, orig, new, why in RAW:
        put(va, bytes.fromhex(new), bytes.fromhex(orig)); lines.append((va, bytes.fromhex(new), why))
    # every direct reference to a hooked function must be a hooked site or be listed here (known, left alone on purpose)
    known = {0x338f10: {0x33acb8}, 0x351d30: {0x352a46}, 0x307910: {0x339d67, 0x33a8dd}}
    for t in sorted({s[2] for s in SITES if s[2] != FLIP}):
        left = set(game.calls_to(t)) - {s[0] for s in SITES} - known.get(t, set())
        if left: print('NOTE: other callers of %x: %s' % (t, ' '.join('%x' % v for v in sorted(left))))
    pe = 'analysis/x2/ffx2_%s.elf' % TEST
    open(pe, 'wb').write(data)
    write_xml(lines, syms)
    print('%s: runtime %d bytes (main cave free %d, cave 2 free %d), %d sites, %d raw' % (TEST, size,
          syms['CFG_START'][0] - syms['code_end'][0], syms['CAVE2_END'][0] - syms['cave2_end'][0], len(SITES) + len(STUBS), len(RAW)))
    audit(pe, code, syms)

def write_xml(lines, syms):
    meta = 'AppVer="01.01"\n              AppElf="ffx2_phyreApp.elf"'
    def entry(name, note, body):
        return f'''    <Metadata Title="FINAL FANTASY X/X-2 HD Remaster"
              Name="FFX-2 60 FPS: {name}"
              Note="{note}"
              Author="ffx-60fps PS4 port"
              PatchVer="{VER}"
              {meta}>
        <PatchList>
{body}
        </PatchList>
    </Metadata>'''
    def ln(va, b): return '            <Line Type="bytes" Address="0x%08x" Value="%s"/>' % (BASE + va, b.hex())
    out = []
    for va, b, why in lines:
        if why: out.append('            <!-- %s -->' % why)
        if va is not None: out.append(ln(va, b))
    what = {'test1': 'pacing + log', 'test2': 'pacing + camera + characters + log', 'test3': 'pacing + camera + characters + speed fixes + log', 'test4': 'test3 + limbs, cloth, character textures',
            'test5': 'test4 + map animations, minimap, Garment Grid',
            'test6': 'test5 + effect blink fixes',
            'test7': 'test6 + particles',
            'test8': 'test7 + effect scripts',
            'test9': 'test8 + effect nodes', 'test10': 'test9 + mesh crash fix', 'test11': 'test10 + effect stamp fix', 'test12': 'test11 + effect fades and shake',
            'test13': 'test12 + effect engine of 79 effects', 'test14': 'test13 + new particles and random numbers', 'test15': 'test14 + small speed fixes',
            'test16': 'test15 + late particle restarts', 'test17': 'test16 + options in the Config menu'}[TEST.split('r')[0]] + (' + TEST HELPER' if 'RC' in FEAT else '')
    ents = [entry('UNTESTED %s, %s' % (TEST, what), 'NEVER RUN ON A CONSOLE YET. For FFX-2 only: turn it on after FFX-2 has started, never in '
                  'FFX or the launcher. Flips at 60 Hz, logic at 30 Hz; menus and the title stay at 30 Hz. Save first.', '\n'.join(out))]
    if 'RELEASE' in FEAT: syms['cfg_host'] = (BASE, 0)
    host = HOST.encode().ljust(16, b'\0')
    ents.append(entry('send log to PC', 'Needs the main patch. Sends the diagnostics log to the PC (tools/loglisten.py, port 50060).',
                      ln(syms['cfg_host'][0] - BASE, host)))
    opts = [('60 fps off (stock pacing)', 'For A/B checks: stock 30 Hz pacing, hooks and log stay on.', 'cfg_stock'),
            ('menu holds off', 'For A/B checks: menus, title and voice-synced scenes run at 60 Hz too (menus then run 2x fast).', 'cfg_nohold'),
            ('camera smoothing off', 'For A/B checks: no camera interpolation.', 'cfg_nocam'),
            ('character smoothing off', 'For A/B checks: no character position interpolation.', 'cfg_noact'),
            ('speed fixes off', 'For A/B checks: fades, effects, pad latch and camera easing run on every frame again.', 'cfg_nofix'),
            ('limb smoothing off', 'For A/B checks: limbs move at 30 Hz again.', 'cfg_nolimbs'),
            ('limb pose fixes off', 'For A/B checks: in-between poses without the twisted-bone checks.', 'cfg_nonets'),
            ('cloth hold off', 'For A/B checks: cloth and hair are simulated on every frame (2x fast).', 'cfg_nocloth'),
            ('character texture fix off', 'For A/B checks: animated character textures step on every frame (2x fast).', 'cfg_notexanim'),
            ('model re-listing off', 'For A/B checks: models of characters without a half step are not listed again on in-between frames.', 'cfg_nochr'),
            ('dressphere change hold off', 'For A/B checks: limbs stay at 60 fps during a dressphere change.', 'cfg_nopeel'),
            ('map animation fix off', 'For A/B checks: map animations (water light and the like) run 2x fast again.', 'cfg_nomapclk'),
            ('minimap and Garment Grid fix off', 'For A/B checks: the minimap arrow and the Garment Grid screens animate 2x fast again.', 'cfg_nouifix'),
            ('effect blink lists off', 'For A/B checks: some battle effects blink again.', 'cfg_nopass'),
            ('script draw blink fix off', 'For A/B checks: draws and glows that battle scripts ask for blink again.', 'cfg_nodrawfix'),
            ('particle fix off', 'For A/B checks: particles advance on every frame again (2x fast).', 'cfg_noppp'),
            ('particle restart hold off', 'For A/B checks: looping particles restart at once (may blink).', 'cfg_norestart'),
            ('effect script fix off', 'For A/B checks: battle effect scripts run on every frame again (2x fast).', 'cfg_noopu'),
            ('effect node fix off', 'For A/B checks: effect nodes step on every frame again (2x fast, can get a battle stuck).', 'cfg_nofamx'),
            ('mesh fix off', 'For A/B checks: particle meshes are created with zero parts again (Thunder and others crash).', 'cfg_nomesh'),
            ('effect stamp fix off', 'For A/B checks: new parts of some spells can miss their first step again.', 'cfg_nostamp'),
            ('effect fade / shake fix off', 'For A/B checks: fades and camera shake of many attacks run 2x fast again.', 'cfg_nokeep'),
            ('effect engine fix off', 'For A/B checks: 79 effects with the FFX effect engine run up to 2x fast again.', 'cfg_nonodes'),
            ('new particle fix off', 'For A/B checks: particle effects can get too thick or too thin again.', 'cfg_nonewb'),
            ('late particle restart fix off', 'For A/B checks: effects that come back onto the screen can flash in a wrong colour again.', 'cfg_nolate'),
            ('options off', 'For A/B checks: no extra rows in the Config menu, Story Mode and the L3 shortcuts do nothing.', 'cfg_noopt'),
            ('small speed fixes off', 'For A/B checks: rain, countdown numbers, sliding text, lens flares, blurs and others step on every frame again.', 'cfg_nohold2')]
    ents += [entry(n, 'Needs the main patch. ' + t, ln(syms[s][0] - BASE, b'\1')) for n, t, s in opts if s in syms]
    if 'RELEASE' in FEAT: ents = ents[:1]
    xml = '<?xml version="1.0" encoding="utf-8"?>\n<Patch>\n    <TitleID>\n        <ID>CUSA01244</ID>\n    </TitleID>\n' + '\n'.join(ents) + '\n</Patch>\n'
    p = 'patch/x2/ffx2_%s.xml' % TEST
    open(p, 'w', encoding='utf-8', newline='\n').write(xml)
    from xml.dom import minidom
    n = len(minidom.parse(p).getElementsByTagName('Line')); print('%s: %d bytes, %d lines, parses' % (p, os.path.getsize(p), n))

def audit(path, code, syms):
    """1. every branch / rip or absolute reference of the runtime goes to itself, a named game address or an import;
       2. the patched image differs from the stock file only at the intended lines (guaranteed by put, re-checked here);
       3. each patched site disassembles to one branch into the runtime."""
    e = ps4elf.Elf(path); bad = nbr = nref = 0
    named = {}
    for f in ('src/x2/x2fps.ld', B + '/imports.ld'):
        for m in re.finditer(r'(\w+)\s*=\s*BASE\s*\+\s*0x([0-9a-f]+)', open(f).read()): named[int(m.group(2), 16)] = m.group(1)
    na = sorted(named)
    rts = [(syms['CAVE_START'][0] - BASE, syms['CAVE_END'][0] - BASE), (syms['CAVE2_START'][0] - BASE, syms['cave2_end'][0] - BASE)]
    def inrt(t): return any(a <= t < b for a, b in rts)
    imp, far = set(), {}
    for lo, hi in code:
        ends = {v - BASE: s for v, s in syms.values() if s and lo <= v - BASE < hi}
        for i in e.dis(lo, 100000):
            if i.address >= hi: break
            t = None
            if (i.mnemonic == 'call' or i.mnemonic[0] == 'j') and i.op_str.startswith('0x'):
                t = int(i.op_str, 16); nbr += 1
                if inrt(t): continue
                if t in named: imp.add(named[t]); continue
                bad += 1; print('AUDIT: %x %s %s: unknown branch target' % (i.address, i.mnemonic, i.op_str)); continue
            for op in i.operands:
                v = None
                if op.type == 3:                                      # memory operand: rip-relative or absolute displacement
                    v = i.address + i.size + op.mem.disp if op.mem.base == 41 else op.mem.disp - BASE
                elif op.type == 2: v = op.imm - BASE
                if v is None or not (0x1000 <= v < 0x1887c000) or inrt(v): continue
                if op.type == 2 and i.mnemonic not in ('mov', 'movabs', 'lea', 'push', 'cmp', 'add'): continue
                nref += 1
                k = na[bisect.bisect_right(na, v) - 1] if v >= na[0] else None
                if k is None or v - k > (0x1d7c if named[k] == 'game_svc' else 0x600):
                    if op.type == 2: continue                          # plain constant
                    bad += 1; print('AUDIT: %x %s %s: unknown reference %x' % (i.address, i.mnemonic, i.op_str, v))
                else: far.setdefault(named[k], set()).add(v - k)
    for va, sym in [(s[0], s[3]) for s in SITES + STUBS]:
        i = e.dis(va, 1)[0]; t = int(i.op_str, 16)
        if t != syms[sym][0] - BASE or not inrt(t): bad += 1; print('AUDIT: site %x goes to %s' % (va, t))
    s, _ = x2.fde_starts(game); s.sort()
    for va, *_r in SITES + STUBS + RAW:                                             # the site is an instruction boundary of its function
        f = x2.func_of(s, va)
        if va not in {a for a, *_q in x2.sweep(game, f[0], f[1])}: bad += 1; print('AUDIT: site %x is not an instruction start' % va)
    diff = [k for k in range(0, len(game.d), 4096) if game.d[k:k + 4096] != e.d[k:k + 4096]]
    print('audit: %d branches, %d game data references, %d problems; imports/game functions called: %s' % (nbr, nref, bad, ' '.join(sorted(imp))))
    print('audit: game data used: ' + ' '.join('%s+%s' % (k, '/'.join('%x' % q for q in sorted(v))) if v != {0} else k for k, v in sorted(far.items())))
    print('audit: %d of %d file pages changed' % (len(diff), len(game.d) // 4096))
    if bad: sys.exit('AUDIT FAILED')

main()

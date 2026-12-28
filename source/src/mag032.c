// MAG-032 (2026-12-20): family-B magic modules (130 PS4 PRX, e.g. Nova magic_0422, Oblivion magic_0154) have an
// update ([obj+0x18], pass 0) that only walks their effect-unit scripts: the module's flag stub sets the "inside
// overlay call" flag and calls service slot +0x1660 (OPU walker, PC +0xB30) with (1, 0). Other walks on such a pass
// (e.g. magic_0582's pass-2 callback) are held and put back the same way (m32_drawwalk in src/mag025.c, 2026-12-20). Camera and screen-warp
// units are set up there. With the summon fix (MAG-008) the whole overlay dispatch is skipped on draw-only passes,
// so those frames drew the battle camera between Nova's (A/B 2026-12-20: Nova with option 3 = 14 s of A-B-A camera
// flicker, ~57 frames/s; stock 0). In place of the skipped dispatch this replays only family-B updates, with the
// MAG-025 walk held (WAIT counts kept, per-frame loops run, spawns/signals deferred) for that pass-0 walk.
// Family-B update shape (magic_0422 +0x480; 130 modules at +0x440..+0x4a0, tools: scratchpad famB.py):
//   push rbp; mov rbp,rsp; push rbx; push rax; lea rax,[rip+cur]; mov rbx,[rax+8]; mov rax,[rbx+0x90]; test; jne;
//   lea rax,[rip+x]; mov rax,[rax]; mov [rbx+0x88],rax; mov edi,1; xor esi,esi; xor al,al; call stub
// Dispatch internals as in 0x27a990: count 0x272440, battle chr 0x272550(i) (31 slots, state byte +0xe07 in 4..5,
// object +0xfb0), current MagicFile object 0x5a4ba0(0) (low 32 bits compared) -> flag [0x12ca100] = 1 during the
// call; global overlay state byte 0x12ca10c / object 0x12ca110. The table at 0xa42010 is not a module: not replayed.
// Needs MAG-025 (test13+ base). Off with "speed fixes off", "effect script fix off" or "family-B camera fix off".
// Log `mag032: first family-B update replayed (update at 0x..)`, `1s mag032: replays N`.
#pragma clang section text=".cave2" rodata=".cave2.ro"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom32 = 0;    // "family-B camera fix off" option

u64 game_btl_count(void);                             // 0x272440
u8* game_btl_chr(int i);                              // 0x272550
u32 game_magic_cur(int z);                            // 0x5a4ba0
extern volatile s32 game_ov_flag;                     // 0x12ca100
extern volatile u8 game_ov_state;                     // 0x12ca10c
extern u8* volatile game_ov_obj;                      // 0x12ca110

// pattern: 0x100 = any byte
static const u16 m32_pat[] = {
    0x55, 0x48, 0x89, 0xe5, 0x53, 0x50, 0x48, 0x8d, 0x05, 0x100, 0x100, 0x100, 0x100, 0x48, 0x8b, 0x58, 0x08,
    0x48, 0x8b, 0x83, 0x90, 0x00, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x75, 0x0a, 0x48, 0x8d, 0x05, 0x100, 0x100, 0x100,
    0x100, 0x48, 0x8b, 0x00, 0x48, 0x89, 0x83, 0x88, 0x00, 0x00, 0x00, 0xbf, 0x01, 0x00, 0x00, 0x00, 0x31, 0xf6,
    0x30, 0xc0, 0xe8 };

static int m32_famb(const u8* fn) {
    if ((u64)fn < 0x10000) return 0;
    for (u32 i = 0; i < sizeof m32_pat / sizeof m32_pat[0]; i++)
        if (m32_pat[i] < 0x100 && fn[i] != m32_pat[i]) return 0;
    return 1;
}

static void m32_run(u8* ov) {
    if (!ov) return;
    u8* fn = *(u8**)(ov + 0x18);
    if (!m32_famb(fn)) return;
    if (game_magic_cur(0) == (u32)(u64)ov) game_ov_flag = 1;
    g.m32_hold = 1;
    ((void (*)(int))fn)(0);
    g.m32_hold = 0;
    game_ov_flag = 0;
    g.n_m32++;
    if (!g.m32_logged) { g.m32_logged = 1; logf("mag032: first family-B update replayed (update at %p)", fn); }
}

// called from mag_dispatch_hook in place of the skipped dispatch (draw-only pass, summon fix on)
static void m32_replay(void) {
    if (cfg_nofix || cfg_nom32 || cfg_nom25) return;
    if (game_btl_count())
        for (int i = 0; i < 0x1f; i++) {
            u8* c = game_btl_chr(i);
            u8 st = c[0xe07];
            if (st == 4 || st == 5) m32_run(*(u8**)(c + 0xfb0));
        }
    u8 st = game_ov_state;
    if (st == 4 || st == 5) m32_run(game_ov_obj);
}

static void m32_report(void) {
    if (g.n_m32) logf("1s mag032: replays %u", g.n_m32);
    g.n_m32 = 0;
}
#pragma clang section text="" rodata=""

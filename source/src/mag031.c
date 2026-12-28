// MAG-031 (2026-12-20, prepared, untested: needs the Penance fight): Obliteration (magic_0705) times itself with a
// counter its draw increments (PS4: base+0x95a84, `inc dword [rip]` at +0x11de unless the pause flag is set), while its
// update lights one of 12 body light nodes only when the counter is exactly 15 + 7k (< 103). At 60 fps the counter
// steps twice per tick, most exact values are never seen (PC: only two lights lit) and the fade runs 2x. The counter is
// saved at the start of each draw-only pass and put back at its end (the draw is reached through a function pointer,
// so the whole pass is held, not one call). Needs --mag018 (module registry hooks) and --magmods.
// Off with "speed fixes off" or "Penance counter fix off". Log `mag031: module 705 at 0x..`, `1s mag031: held N`.
#pragma clang section text=".cave2" rodata=".cave2.ro"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom31 = 0;    // "Penance counter fix off" option

#define M31_ID 705
#define M31_START 0x1400
#define M31_CNT 0x95a84
#define M31_INC 0x11de                                // ff 05 rel32 -> counter

static void m31_add(s32 id, u8* fn) {
    if (id != M31_ID || !fn) return;
    u8* b = fn - M31_START;
    if ((u64)b & 0x3fff) return;
    u8* p = b + M31_INC;
    if (p[0] != 0xff || p[1] != 0x05 || p + 6 + *(s32*)(p + 2) != b + M31_CNT) return;
    g.m31_base = b; g.m31_log = 1;
}

static void m31_pre(int kind) {
    if (g.m31_log) { g.m31_log = 0; logf("mag031: module %d at %p, counter held on draw-only passes", M31_ID, g.m31_base); }
    g.m31_held = 0;
    if (!g.m31_base || cfg_nofix || cfg_nom31 || kind != K_DRAW) return;
    g.m31_saved = *(s32*)(g.m31_base + M31_CNT);
    g.m31_held = 1;
}

static void m31_post(void) {
    if (!g.m31_held) return;
    g.m31_held = 0;
    if (!g.m31_base) return;                          // unloaded during the pass (m18_unload)
    *(s32*)(g.m31_base + M31_CNT) = g.m31_saved;
    g.n_m31++;
}

static void m31_report(void) {
    if (g.n_m31) logf("1s mag031: Penance counter held %u", g.n_m31);
    g.n_m31 = 0;
}

#pragma clang section text="" rodata=""

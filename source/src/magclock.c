// 5b, MAG-009 (prepared 2026-12-17, not yet tested on hardware): magic modules read a tick-rate frame counter.
//
// Included at the end of ffx60.c only when built with `tools/build.py --magclock` (defines FFX60_MAGCLOCK).
// MagicFile_Start (0x5a47d0) hands each magic PRX the service table at 0xa5d208 (8-byte entries, filled by load-time
// relocations; PC offsets x2). Two slots expose the global frame counter 0x18c2d170, which counts every pass and so
// runs 2x at 60 fps:
//   +0x7a8  getter 0x342950: `if (out) *out = counter; return 0x1327410`   (PC +0x3D4)
//   +0x17e0 pointer to the counter                                         (PC +0xBF0)
// build.py writes our getter / our counter (mc_counter, g + 0x3fc) into those slots (lines over the zero file
// bytes). The counter advances by the game counter's delta on every pass except draw-only passes. Off with "speed
// fixes off" (the getter then returns the game counter; our counter then follows every pass).
#pragma clang section text=".cave2"

extern char game_fc_ret[];                           // 0x1327410: what the stock getter returns

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomagclk = 0;  // "magic clock fix off" option
#define MC_OFF (cfg_nofix || cfg_nomagclk)

void* mc_getter(s32* out) {
    if (out) *out = MC_OFF ? (s32)game_frame_ctr : mc_counter;
    return game_fc_ret;
}

static void mc_pre(void) {
    if (!g.mc_init) { g.mc_init = 1; mc_counter = (s32)game_frame_ctr; }
    g.mc_before = game_frame_ctr;
}

static void mc_post(void) {
    u32 d = game_frame_ctr - g.mc_before;
    if (d >= 16) return;                             // counter reset / jump: keep ours
    if (MC_OFF || g.kind != K_DRAW) mc_counter += (s32)d;
    else g.n_mcheld += d;
}

#pragma clang section text=""

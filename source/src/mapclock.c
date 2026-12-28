// 5b, CLK-002 (2026-12-17): map/BG object keyframe animations (e.g. the water light on the Besaid rocks) read a
// clock in 1/60 s units that moves +2 per pass, so they ran 2x at 60 fps.
//
// Included at the end of ffx60.c only when built with `tools/build.py --mapclock` (defines FFX60_MAPCLOCK).
// The four map animation functions 0x43ea50 / 0x43ec30 / 0x43f070 / 0x43f200 (PC FUN_00914a10 family) pick one of
// two getters by the flag [0x139e244]: 0x43e6c0 = frame counter 0x18c2d170 * 2 (PC FUN_00908970), 0x43e6b0 =
// counter 0x132730c (+2 per pass in Sg_MainLoop, PC FUN_00908f70). build.py points their 8 calls at mk_fc / mk_vb.
// Our clocks add half the source's delta on paced passes (logic / draw-only: one unit per pass, 2 per 1/30 s, and
// the consumer's lerp gives smooth motion at 60 fps) and the whole delta on stock / catch-up passes (each is a full
// tick). Committed at the end of every pass (pace_post). Off with "speed fixes off" or "map animation fix off".
#pragma clang section text=".cave2"

extern volatile u32 game_vb2;                        // 0x132730c
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomapclk = 0;   // "map animation fix off" option
#define MK_OFF (cfg_nofix || cfg_nomapclk)

static u32 mk_live(int i) { return i ? game_vb2 : game_frame_ctr * 2; }
static int mk_paced(void) { return g.kind == K_LOGIC || g.kind == K_DRAW; }

static u32 mk_value(int i) {
    u32 live = mk_live(i);
    if (MK_OFF) return live;
    if (!g.mk_init) { g.mk_init = 1; for (int j = 0; j < 2; j++) { g.mk_last[j] = mk_live(j); g.mk_base[j] = g.mk_last[j]; g.mk_acc[j] = 0; } }
    u32 d = live - g.mk_last[i];
    u32 h = g.mk_acc[i] + (mk_paced() ? d : 2 * d);  // acc counts half units
    return g.mk_base[i] + h / 2;
}

u32 mk_fc(void) { g.n_mkfc++; return mk_value(0); }
u32 mk_vb(void) { g.n_mkvb++; return mk_value(1); }

static void mk_post(void) {
    if (!g.mk_init) return;
    for (int i = 0; i < 2; i++) {
        u32 now = mk_live(i), d = now - g.mk_last[i];
        g.mk_last[i] = now;
        if (d >= 64) { g.mk_base[i] += g.mk_acc[i] / 2 + d; g.mk_acc[i] = 0; continue; }   // reset / jump: follow it
        g.mk_acc[i] += mk_paced() && !MK_OFF ? d : 2 * d;
        if (g.mk_acc[i] >= 0x40000000u) { g.mk_base[i] += g.mk_acc[i] / 2; g.mk_acc[i] = 0; }
    }
}

#pragma clang section text=""

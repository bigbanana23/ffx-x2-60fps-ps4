// 5c, CLK-013 (prepared 2026-12-18, not yet tested on hardware): SyncData cutscenes keep their voice sync.
//
// Included in ffx60.c only when built with `tools/build.py --synchold` (defines FFX60_SYNCHOLD).
// Some cutscenes run on a wall-clock timeline (SyncData): Sg_MainLoop fetches one timeline entry per pass
// (0x165040(&target 0x13273c4, &elapsed 0x13273c8, ..) at 0x34427d / 0x344621, inlined PC Sg_FetchSyncEntry
// 0x821D60), waits until its time and adds backlog to catch up. Draw-only passes consume entries too, so the scene's
// logic falls behind the voice for good (PC: cutscene before Yunalesca, lips out of sync).
// Fix as on PC: while the mode flag 0x13273b8 (PC DAT_012fb8a0) is 1, pace as stock: flip rate back to 30 Hz and every
// pass a logic pass; 60 Hz again when it drops. Off with "cutscene sync hold off".
#pragma clang section text=".cave2"

extern volatile s32 game_sync_mode;                  // 0x13273b8: 1 = SyncData timeline active
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nosync = 0;   // "cutscene sync hold off" option
// "60 fps off (stock 30 Hz)" option: hold stock pacing whenever the game asks 30 Hz (hooks, log, remote stay on).
__attribute__((section(".cfg"), used)) const volatile u8 cfg_stock30 = 0;

static void sh_flip(int rate) {
    u8* v = game_video;
    s32 h = v ? *(volatile s32*)(v + 0x754) : -1;
    if (h >= 0) sceVideoOutSetFlipRate(h, rate);
}

// Called from pace_pre with the pass kind it chose; returns the kind to use.
static int sh_pre(int kind) {
    int on = cfg_stock30 || cm_no60() ? game_flip_rate != 0 : !cfg_nosync && game_sync_mode == 1;
    if (on != g.sh_on) {
        g.sh_on = (u8)on;
        sh_flip(on ? 1 : 0);
        logf("cutscene sync hold: %s (map %u)", on ? "on, stock 30 Hz pacing" : "off, 60 Hz", map_id());
    } else if (on && (g.passes & 31) == 0) {
        sh_flip(1);                                  // SetFlipInterval calls are forced to 60 Hz (flip_entry): re-assert
    }
    if (!on || kind == K_CATCHUP) return kind;
    game_exec = 1;
    return K_STOCK;
}

#pragma clang section text=""

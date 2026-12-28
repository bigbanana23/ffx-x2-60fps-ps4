// First speed fixes: things a draw-only pass must not advance. Ports of PC LOOP-004, LOOP-005, CLK-003, UI-001, UI-017,
// MAG-008 (without its PASS lists), MAG-009 and MAG-032. Not here yet: MAG-006 / MAG-025 / FX-010 (particles, effect
// scripts), so battle effects still run partly at double speed.
extern u8 game_cam_blocks[];             // 3 x 0x1c0: tweens and shake are stepped by the viewport finalize
extern u8 game_seed9[];                  // Btl_Rand (0x33b040) seed of stream 9, used by the shake
extern volatile u8 game_cam_ease;        // != 0: the exec==0 fallback eases the camera again (PC 0x00DF67E8)
extern volatile s32 game_draw_ctr_a, game_draw_ctr_b;    // draw frame counters, ++ by 0x3978b0 (PC 0x01B417B4 / B0)
extern volatile s32 game_frame_ctr;      // global frame counter, ++ every pass
extern u8 game_fade[];                   // 0x1247b70: outputs, mask (+0x14), 5 slots (+0x20..+0x70)
extern volatile s32 game_fade_type;      // 0xb98244, -1 = none
extern u64 game_svc[];                   // service table handed to every magic module (0xbece68; slot = PC offset x2)
extern u8 game_fc_getter[], game_tex0[]; // stock targets of the patched slots
extern u8 game_fc_ret[];                 // the stock getter's return value (0xef8150)
void mag_dispatch(int pass);             // 0x307910 (PC 0x616660)
void fade_update(void);                  // Sg_ScreenFadeUpdate 0x405df0 (PC 0x6D3AA0)
void pad_latch(void);                    // 0x465e40 (PC 0x7464D0)
CFG u8 cfg_nofix = 0;
#define FADE_LEN 0x70
#define RB_BYTES (3 * 0x1c0 + 4)
#define DRAW_FIX (gp_magic == MAGIC && g.kind == K_DRAW && !cfg_nofix)

// Sg_MainLoop's exec == 0 fallback runs the effect dispatch once more: every queued effect then updates twice per tick.
void mag_dispatch_hook(int pass) {
#ifdef X2_BLINK
    if (DRAW_FIX && blk_pass()) { mag_dispatch(pass); return; }
#endif
    if (DRAW_FIX) { g.n_m8skip++; return; }
    if (gp_magic == MAGIC) g.n_m8run++;
    mag_dispatch(pass);
}
// The fade is stepped by its own draw: draw it on every pass, keep the step for ticks.
void fade_hook(void) {
    if (!DRAW_FIX) { fade_update(); return; }
    u8 s[FADE_LEN]; s32 t = game_fade_type;
    memcpy(s, game_fade, FADE_LEN);
    fade_update();
    memcpy(game_fade, s, FADE_LEN);
    game_fade_type = t;
    g.n_fade++;
}
// Press edges are taken against the previous sample: latched on a draw-only pass they are gone before the next tick.
void pad_latch_hook(void) {
    if (DRAW_FIX) { g.n_padskip++; return; }
    if (gp_magic == MAGIC) g.n_padrun++;
    pad_latch();
}
// Service table slots (written by fix_init): magic modules read a frame counter that advances once per tick ...
void* fc_getter(s32* out) {
    if (out) *out = cfg_nofix ? game_frame_ctr : g.fc_logic;
    return game_fc_ret;
}
// ... but the draw buffer flips with the raw counter, so a request for buffer 0 / 1 gets the raw parity (MAG-032).
u64 tex0_hook(s32 buf) {
    if ((buf == 0 || buf == 1) && !cfg_nofix) buf = game_frame_ctr & 1;
    return ((u64 (*)(s32))game_tex0)(buf);
}

#ifdef X2_NEWB
void newb_pre(int kind); void newb_post(void);          // x2ppp.c
#endif
#ifdef X2_HOLD
void hold_pre(int kind);                             // x2hold.c
#endif
static void fix_pre(int kind) {
#ifdef X2_HOLD
    hold_pre(kind);
#endif
#ifdef X2_NEWB
    newb_pre(kind);
#endif
    g.rb_taken = g.l5_cleared = g.clk3_taken = 0;
    g.fc_before = (u32)game_frame_ctr;
    if (cfg_nofix || kind != K_DRAW) return;
    if (g.rb) { memcpy(g.rb, game_cam_blocks, 3 * 0x1c0); memcpy(g.rb + 3 * 0x1c0, game_seed9, 4); g.rb_taken = 1; }
    g.l5_saved = game_cam_ease;
    if (g.l5_saved) { game_cam_ease = 0; g.l5_cleared = 1; g.n_l5++; }
    g.clk3[0] = game_draw_ctr_a; g.clk3[1] = game_draw_ctr_b; g.clk3_taken = 1;
}
static void fix_post(void) {
#ifdef X2_NEWB
    newb_post();
#endif
    if (g.rb_taken) { memcpy(game_cam_blocks, g.rb, 3 * 0x1c0); memcpy(game_seed9, g.rb + 3 * 0x1c0, 4); g.n_rb++; }
    if (g.l5_cleared && game_cam_ease == 0) game_cam_ease = g.l5_saved;
    if (g.clk3_taken && (game_draw_ctr_a != g.clk3[0] || game_draw_ctr_b != g.clk3[1])) {
        game_draw_ctr_a = g.clk3[0]; game_draw_ctr_b = g.clk3[1]; g.n_clk3++;
    }
    g.rb_taken = g.l5_cleared = g.clk3_taken = 0;
    u32 d = (u32)game_frame_ctr - g.fc_before;
    if (d < 16 && (g.kind != K_DRAW || cfg_nofix)) g.fc_logic += (s32)d;
}

COLD_BEGIN
static int svc_patch(u32 pc_off, const void* stock, const void* ours) {   // only over the exact stock pointer
    volatile u64* slot = (volatile u64*)((u8*)game_svc + pc_off * 2);
    if (*slot != (u64)stock) { logf("service table +%#x: %#llx, expected %p: left alone", pc_off * 2, *slot, stock); return 0; }
    *slot = (u64)ours;
    return 1;
}
static void fix_init(void) {
    g.rb = (u8*)malloc(RB_BYTES);
    g.fc_logic = game_frame_ctr;
    int a = svc_patch(0x3e0, game_fc_getter, (const void*)fc_getter);
    int b = svc_patch(0xc08, (const void*)&game_frame_ctr, (const void*)&g.fc_logic);
    int c = svc_patch(0xcb4, game_tex0, (const void*)tex0_hook);
    logf("speed fixes: %s (rollback %s; magic clock getter %d pointer %d, frame-buffer parity %d)",
         cfg_nofix ? "off (patch option; the magic clock pointer stays)" : "on", g.rb ? "on" : "NO MEMORY", a, b, c);
}
static void fix_report(void) {
    if (g.n_rb || g.n_m8run || g.n_padskip)
        logf("1s fix: rollback %u ease-skip %u drawctr-held %u fade-held %u | dispatch skip %u run %u | pad latch skip %u run %u | "
             "magic clock %d game %d", g.n_rb, g.n_l5, g.n_clk3, g.n_fade, g.n_m8skip, g.n_m8run, g.n_padskip, g.n_padrun,
             g.fc_logic, game_frame_ctr);
    g.n_rb = g.n_l5 = g.n_clk3 = g.n_fade = g.n_m8skip = g.n_m8run = g.n_padskip = g.n_padrun = 0;
}
COLD_END

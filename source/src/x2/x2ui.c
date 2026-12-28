// test5, group X2_UI: clocks and UI state that the game advances once per pass or per draw call, so 2x at 60 fps.
// Ports of PC CLK-002 (map keyframe animations; same logic as src/mapclock.c), UI-014 (minimap) and UI-018 (Garment
// Grid screens). Evidence for every address: analysis/x2/PLAN_X2.md.
#pragma clang section text=".cave2"

extern volatile u32 game_vb2;            // 0xef8044, += 2 per pass at 0x33abbe
extern volatile s32 game_minimap[];      // 0x12d39a0: open / close state, two step counters, size
extern u8 ky_block[];                    // 0xef4044: fades and counters of the Garment Grid layer
extern volatile s32 ky_clock[];          // 0xef32c0: two animation clocks
extern u8* volatile ky_windows[];        // 0xef32c8: 32 window pointers, never written back
extern u8 ky_pulse[];                    // 0xb4d940: panel offsets, pulse value and direction
extern volatile s32 ky_phase;            // 0xef3278: model phase 1..256
void minimap_draw(u8* obj, int mode);    // 0x5047b0
void ky_walk(void);                      // 0x2d3060
void ky_draw(void);                      // 0x2d9ba0
CFG u8 cfg_nomapclk = 0;                 // "map animation fix off"
CFG u8 cfg_nouifix = 0;                  // "minimap and Garment Grid fix off"
enum { KY_BLOCK = 0xbc, KY_PULSE = 0x10, KY_WIN = 32, MM_PULSE = 0x88, MM_STATE = 4 };

struct ui {
    u32 mk_last[2], mk_base[2], mk_acc[2];           // map clocks: 0 = frame counter x2, 1 = vblank counter
    u32 n_mk[2], n_mm, n_ky, n_kywin;                // per second
    s32 depth;                                       // nesting of the two Garment Grid functions
    u8 block[KY_BLOCK], pulse[KY_PULSE];
    s32 clock[2], phase, count[KY_WIN]; u8* win[KY_WIN];
};
#define U (*g.ui)
#define UI_FIX (DRAW_FIX && !cfg_nouifix && g.ui)

// ---- map animation clocks: half the source's step on paced passes, all of it on stock and catch-up passes
static u32 mk_live(int i) { return i ? game_vb2 : (u32)game_frame_ctr * 2; }
static u32 mk_units(u32 d) { return (g.kind == K_LOGIC || g.kind == K_DRAW) && !cfg_nofix && !cfg_nomapclk ? d : 2 * d; }
static u32 mk_value(int i) {
    u32 live = mk_live(i);
    if (gp_magic != MAGIC || !g.ui || cfg_nofix || cfg_nomapclk) return live;
    U.n_mk[i]++;
    u32 d = live - U.mk_last[i];
    if (d >= 64) return U.mk_base[i] + U.mk_acc[i] / 2 + d;
    return U.mk_base[i] + (U.mk_acc[i] + mk_units(d)) / 2;
}
u32 mk_fc(void) { return mk_value(0); }
u32 mk_vb(void) { return mk_value(1); }

static void ui_post(void) {
    if (!g.ui) return;
    for (int i = 0; i < 2; i++) {
        u32 now = mk_live(i), d = now - U.mk_last[i];
        U.mk_last[i] = now;
        if (d >= 64) { U.mk_base[i] += U.mk_acc[i] / 2 + d; U.mk_acc[i] = 0; continue; }     // reset or jump: follow it
        U.mk_acc[i] += mk_units(d);
        if (U.mk_acc[i] >= 0x40000000u) { U.mk_base[i] += U.mk_acc[i] / 2; U.mk_acc[i] &= 1; }
    }
    U.depth = 0;
}

// ---- minimap: the arrow's pulse and the open / close animation are stepped by the draw
void minimap_hook(u8* obj, int mode) {
    if (!UI_FIX || !obj) { minimap_draw(obj, mode); return; }
    s32 p = *(volatile s32*)(obj + MM_PULSE), s[MM_STATE];
    for (int i = 0; i < MM_STATE; i++) s[i] = game_minimap[i];
    minimap_draw(obj, mode);
    *(volatile s32*)(obj + MM_PULSE) = p;
    for (int i = 0; i < MM_STATE; i++) game_minimap[i] = s[i];
    U.n_mm++;
}

// ---- Garment Grid: only the outermost of the two functions is bracketed
static void ky_run(void (*fn)(void)) {
    if (!UI_FIX || U.depth) { fn(); return; }
    U.depth = 1;
    memcpy(U.block, ky_block, KY_BLOCK); memcpy(U.pulse, ky_pulse, KY_PULSE);
    U.clock[0] = ky_clock[0]; U.clock[1] = ky_clock[1]; U.phase = ky_phase;
    for (int i = 0; i < KY_WIN; i++) { u8* w = ky_windows[i]; U.win[i] = w; if (w) U.count[i] = *(volatile s32*)w; }
    fn();
    memcpy(ky_block, U.block, KY_BLOCK); memcpy(ky_pulse, U.pulse, KY_PULSE);
    ky_clock[0] = U.clock[0]; ky_clock[1] = U.clock[1]; ky_phase = U.phase;
    // a window the draw closed stays closed: its counter is written back only if it is still in its slot
    for (int i = 0; i < KY_WIN; i++) if (U.win[i] && ky_windows[i] == U.win[i]) { *(volatile s32*)U.win[i] = U.count[i]; U.n_kywin++; }
    U.depth = 0;
    U.n_ky++;
}
void ky_walk_hook(void) { ky_run(ky_walk); }
void ky_draw_hook(void) { ky_run(ky_draw); }

COLD_BEGIN
static void ui_init(void) {
    struct ui* u = (struct ui*)malloc(sizeof *u);
    if (!u) { logf("ui clocks: NO MEMORY, off"); return; }
    memset(u, 0, sizeof *u);
    for (int i = 0; i < 2; i++) u->mk_last[i] = u->mk_base[i] = mk_live(i);
    g.ui = u;
    logf("ui clocks: map animations %s, minimap and Garment Grid %s", cfg_nofix || cfg_nomapclk ? "off" : "on",
         cfg_nofix || cfg_nouifix ? "off" : "on");
}
static void ui_report(void) {
    if (!g.ui) return;
    if (U.n_mk[0] || U.n_mk[1] || U.n_mm || U.n_ky)
        logf("1s ui: map clock reads fc %u vb %u (ours %u / %u, game %u / %u) | minimap held %u | garment grid held %u, windows %u",
             U.n_mk[0], U.n_mk[1], U.mk_base[0] + U.mk_acc[0] / 2, U.mk_base[1] + U.mk_acc[1] / 2, mk_live(0), mk_live(1),
             U.n_mm, U.n_ky, U.n_kywin);
    U.n_mk[0] = U.n_mk[1] = U.n_mm = U.n_ky = U.n_kywin = 0;
}
COLD_END
#undef U
#pragma clang section text=""

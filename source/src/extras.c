// Milestone 7 extras (test 10): battle speed, random encounters off, battle select and the debug menu cheat, by
// pad combos, with a note in the top right corner.
//
// Included at the end of ffx60.c only when built with `tools/build.py --extras` (defines FFX60_EXTRAS). Addresses:
// analysis/ffx_ps4_map.md, sections "Extras (milestone 7)" and "Debug leftovers".
//
//   L3 + Triangle     : battle speed 1x -> 2x -> 4x -> 8x -> 1x (applies only while a battle is running)
//   L3 + Square       : random encounters off / on
//   L3 + Circle       : party invincible on / off (--story, src/god.c)
//   Options, Options  : skip the video that is playing (--story, src/god.c)
//   L3 + R3 + Circle  : battle select = the debug menu's battle page (--battlesel, needs the "debug menu cheat" option), open / close
//   L3 + R3 + L1 + R1 : debug menu, all pages (--dbgmenu, needs the "debug menu cheat" option)
// Combo buttons are hidden from the game until released; while a menu is open the game sees no buttons/sticks.
//
// Speed: 2x = every 60 Hz pass is a logic pass (no draw-only passes, stock motion); 4x / 8x = also 1 / 3 extra
// skip-render logic passes before each normal pass, through the game's own catch-up path (backlog = 2 on entry:
// no frame sync, skip-render flags set, backlog decremented; reset to 0 afterwards so the normal pass syncs).
// Encounters: the field's only call of the random encounter roll (0x37cd34 -> 0x265e00) is skipped; its result
// is unused there, so skipping it also stops the danger counter from filling.
// Text: test 10 used the PS2 debug print, whose 2D packet frame never runs in retail (gated by [0x1363214]).
// Now a Phyre debug text object like the game's live memory overlay (0x17b870: new(0xe0), ctor 0x15ffd0, load
// 0x1604c0, set 0x160d80 ('\n' = new line), position 0x160680(x, y), visible 0x160660), laid out by 0x160f60(t,
// 1280, 720) and drawn by 0x160e00(t, renderer) from the frame draw 0x13c170, next to that overlay's draw (call
// 0x13ef5b -> 0x17beb0). Position units are not known yet: cfg_osd_x / cfg_osd_y, and the "text position
// calibration" option shows labelled markers to pick them.
#pragma clang section text=".cave2"

// ---- game functions / data (src/ffx60.ld)
int  scePadReadState(int handle, void* data);
int  enc_roll(int area, int zone, float dist);       // 0x265e00 random encounter roll (result unused by its caller)
extern volatile u8 game_btl_state;                   // 0x18a10690: battle state (1..0x21 written by 0x28b780), 0 = none
void* game_new(u64 n);                               // 0x7c74e0 operator new (what 0x17b870 uses)
void  txt_ctor(void* t);                             // 0x15ffd0
int   txt_load(void* t);                             // 0x1604c0: font/mesh, 0 = ok
void  txt_set(void* t, const char* s);               // 0x160d80
void  txt_pos(void* t, float x, float y);            // 0x160680
void  txt_layout(void* t, int w, int h);             // 0x160f60
void  txt_vis(void* t, int on);                      // 0x160660
void  txt_draw(void* t, void* rend);                 // 0x160e00
void  md_draw(void* o, void* rend);                  // 0x17beb0: memory overlay draw (the call we take over)

__attribute__((section(".cfg"), used)) const volatile u8 cfg_noextras = 0;   // "key combos off" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_osdcal = 0;     // "text position calibration"
// Layout 0x160f60: screen X = -0.32 * (aspect + x) (screen about -1.78..1.78 at 16:9), Y = 0.1 * y - 0.8 (-1 bottom,
// +1 top). Our block: right edge at screen X cfg_osd_r, top line at y cfg_osd_y; x from the line width with an
// estimated glyph advance cfg_osd_cw (screen units per character; 1 / (12 * aspect) from the glyph scale term).
// Right edge 1.67 and advance 0.0195 tuned on hardware (test 10e). With "text position calibration" on:
// L3+Up/Down advance +-0.001, L3+Left/Right right edge +-0.01, R3+Up/Down line spacing +-0.05 y, live, logged.
// Test 10f (one object per line, font height 88, spacing 0.79 y): "Battle Speed 2x" ended 2 glyphs short of the
// 26-glyph line, so the advance is 0.0195 * 13/11 = 0.023; right edge + 26 * 0.0035 keeps the long line in place.
// Final values tuned by hand on hardware (test 10g, log ffx60_20261217_211111): right edge 1.78, advance 0.024.
__attribute__((section(".cfg"), used, aligned(4))) const volatile float cfg_osd_r = 1.78f;
__attribute__((section(".cfg"), used, aligned(4))) const volatile float cfg_osd_y = 17.0f;
__attribute__((section(".cfg"), used, aligned(4))) const volatile float cfg_osd_cw = 0.024f;

#define PAD_L3  0x0002u
#define PAD_R3  0x0004u
#define PAD_L1  0x0400u
#define PAD_R1  0x0800u
#define PAD_TRI 0x1000u
#define PAD_CIR 0x2000u
#define PAD_SQR 0x8000u
#define PAD_OPT 0x0008u
#ifdef FFX60_STORY
#define PAD_COMBO (PAD_TRI | PAD_SQR | PAD_CIR)
#else
#define PAD_COMBO (PAD_TRI | PAD_SQR)
#endif
#define PAD_DMCOMBO (PAD_L3 | PAD_R3 | PAD_L1 | PAD_R1)
#define PAD_L2  0x0100u
#define PAD_R2  0x0200u

#ifdef FFX60_CHEATS
// Test cheats (build.py --extras --cheats, option "test cheats", off by default), field only (not in battle):
//   L3 + R2 : every character learns every ability (all spells): the debug "full" helper 0x294ca0 (ORs each of the
//             18 save records' ability bits with the learn-all masks from ply_data, and command flags +0x3d6c)
//   L3 + L2 : max stats for Tidus..Rikku (save records 0..6): HP 99999 / MP 9999 (as debug helper 0x294bb0, without
//             its +0x55d8 write), the 8 base stats (+0x2b..+0x32: str def mag mdef agi luck eva acc) 255
//   L3 + R1 : Tidus..Rikku all available in the party (switchable early): debug helper 0x294a50(id, 1) each
// Save block 0x18a08f80, records +0x55d0 stride 0x94 (map "Cheats").
__attribute__((section(".cfg"), used)) const volatile u8 cfg_cheats = 0;     // "test cheats" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nohaste = 0;    // "no haste (test)" option
#endif

static const u8 k_extra[4] = { 0, 0, 1, 3 };         // extra passes per normal pass for 1x / 2x / 4x / 8x

#ifdef FFX60_DBGMENU
__attribute__((section(".cfg"), used)) const volatile u8 cfg_dbgmenu = 0;    // "debug menu cheat" option
#endif

// May run on the input thread: only writes x_* / dm_* fields, never logs.
int pad_hook(int handle, u32* data) {
    int r = scePadReadState(handle, data);
#ifdef FFX60_REMOTE
    if (r == 0) rc_pad(data);                        // PC remote control: injected buttons / sticks
#endif
    if (r != 0 || cfg_noextras) return r;
    u32 v = data[0];
    u32 edge = v & ~g.x_prev;
#ifdef FFX60_STORY
    if (edge & PAD_OPT) {                            // twice within 0.6 s: skip the video (also with the shortcuts off)
        u64 t = sceKernelGetProcessTime();
        if (t - g2.t_opt < 600000) { g2.t_skip = t; t = 0; }
        g2.t_opt = t;
    }
#endif
    if (cm_nokeys()) { g.x_prev = v; return r; }
#ifdef FFX60_DBGMENU
    if (cfg_dbgmenu && (v & PAD_DMCOMBO) == PAD_DMCOMBO && (edge & PAD_DMCOMBO)) {
        if (g.dm_open) g.dm_open = 0; else { g.dm_bs = 0; g.dm_open = 1; }
        g.x_mask |= v; edge = 0;
    }
#ifdef FFX60_BATTLESEL
    else if (cfg_dbgmenu && (v & PAD_L3) && (v & PAD_R3) && (edge & PAD_CIR)) {
        if (g.dm_open) g.dm_open = 0; else { g.dm_bs = 1; g.dm_open = 1; }
        g.x_mask |= v; edge = 0;
    }
#endif
    else if (g.dm_open) __atomic_or_fetch(&g.dm_cmd, edge, __ATOMIC_RELAXED);
    g.dm_btn = v;
    if (g.dm_open) {                                 // menu open: the game sees no buttons and centred sticks
        g.x_mask |= v;
        ((u8*)data)[4] = ((u8*)data)[5] = ((u8*)data)[6] = ((u8*)data)[7] = 0x80;
    }
#endif
    if ((v & PAD_L3) && !(v & PAD_R3)) {
#ifdef FFX60_CHEATS
        if (cfg_cheats) {                            // test cheats: run on the game thread (ch_tick)
            u32 c = (edge & PAD_R2 ? 1u : 0) | (edge & PAD_L2 ? 2u : 0) | (edge & PAD_R1 ? 4u : 0);
            if (c) __atomic_or_fetch(&g.x_cheat, c, __ATOMIC_RELAXED);
            g.x_mask |= v & (PAD_R2 | PAD_L2 | PAD_R1);
        }
#endif
        if (edge & PAD_TRI) g.x_speed = (u8)((g.x_speed + 1) & 3);
        if (edge & PAD_SQR) g.x_noenc ^= 1;
#ifdef FFX60_STORY
        if (edge & PAD_CIR) g2.x_god ^= 1;
#endif
        g.x_mask |= v & PAD_COMBO;
        if (cfg_osdcal) {                            // live text placement: L3 + d-pad
            __atomic_or_fetch(&g.osd_adj, edge & 0xf0u, __ATOMIC_RELAXED);
            g.x_mask |= v & 0xf0u;
        }
    } else if (cfg_osdcal && (v & PAD_R3) && !(v & PAD_L3)) {   // R3 + Up/Down: line spacing
        __atomic_or_fetch(&g.osd_adj, (edge & 0x50u) << 8, __ATOMIC_RELAXED);
        g.x_mask |= v & 0x50u;
    }
    g.x_mask &= v;                                   // swallowed until released, even if L3 goes first
    g.x_prev = v;
    data[0] = v & ~g.x_mask;
    return r;
}

static int in_battle(void) { return game_btl_state != 0; }

// Speed active for this pass: set, not switched off, battle running.
static int spd_active(void) { return !cfg_noextras && g.x_speed && in_battle(); }
static int spd_extra(void) { return spd_active() ? k_extra[g.x_speed & 3] : 0; }

void enc_hook(int area, int zone, float dist) {
    if (!cfg_noextras && g.x_noenc) { g.n_encskip++; return; }
#ifdef FFX60_STORY
    sm_roll(area, zone, dist);
#else
    enc_roll(area, zone, dist);
#endif
}

// ---- top-right text
#ifdef FFX60_STORY
static int osd_god(void) { return g2.x_god; }
static void** osd_line(int i) { return i < 2 ? &g.osd_t[i] : &g2.osd_t3; }
#else
static int osd_god(void) { return 0; }
static void** osd_line(int i) { return &g.osd_t[i & 1]; }
#endif
static void* osd_new(void) {
    void* t = game_new(0xe0);
    if (!t) return 0;
    txt_ctor(t);
    if (txt_load(t) != 0) { g.osd_err = 1; return 0; }
    txt_vis(t, 1);
    return t;
}

static void osd_show(void* t, void* rend) {
    txt_layout(t, 1280, 720);                        // no-op until font and mesh are loaded
    txt_draw(t, rend);
}

static const char* const k_cal[11] = { "x-7", "x-6", "x-5", "x-4", "x-3", "x-2", "x-1", "x0", "x1", "x2", "x3" };
static const char* const k_caly[10] = { "y1", "y3", "y5", "y7", "y9", "y11", "y13", "y15", "y17", "y19" };

void osd_draw(void* o, void* rend) {
    md_draw(o, rend);
    g.n_osd++;
    if (g.osd_err) return;
    u8 st = 0;
    if (!cfg_noextras) st = (u8)(g.x_speed | (g.x_noenc << 2) | (in_battle() << 3) | (osd_god() << 4));
    if (g.osd_cw == 0.0f) { g.osd_cw = cfg_osd_cw; g.osd_r = cfg_osd_r; }
    u32 adj = __atomic_exchange_n(&g.osd_adj, 0, __ATOMIC_RELAXED);
    if (adj & 0x10) g.osd_cw += 0.001f;              // L3+Up
    if (adj & 0x40 && g.osd_cw > 0.002f) g.osd_cw -= 0.001f;   // L3+Down
    if (adj & 0x20) g.osd_r += 0.01f;                // L3+Right
    if (adj & 0x80) g.osd_r -= 0.01f;                // L3+Left
    if (adj & 0x1000) g.osd_dy += 0.05f;             // R3+Up: line spacing
    if (adj & 0x4000 && g.osd_dy > 0.1f) g.osd_dy -= 0.05f;    // R3+Down
    if (adj) g.osd_st = 0xff;                        // re-lay out
    if (st & 0x17) {
        // One text object per line: the game's text object centres each line within its block (test 10e), so a
        // padded multi-line block cannot be right-aligned. Each line: right edge at osd_r, x from its own width.
        if (!g.osd_t[0] && !(g.osd_t[0] = osd_new())) return;
        if (!g.osd_t[1] && !(g.osd_t[1] = osd_new())) return;
#ifdef FFX60_STORY
        if (!g2.osd_t3 && !(g2.osd_t3 = osd_new())) return;
#endif
        if (g.osd_dy == 0.0f) {                      // line step of 0x160f60: 1.3 * F / 720 * scale(0.5) screen
            void* font = *(void**)((u8*)g.osd_t[0] + 0x18);   // units, F = glyph height [[font+0x50]+4]; 0.1 per y
            void* fi = font ? *(void**)((u8*)font + 0x50) : 0;
            u32 F = fi ? *(u32*)((u8*)fi + 4) : 0;
            if (F) { g.osd_dy = 1.3f * (float)F / 720.0f * 0.5f / 0.1f; g.osd_F = F; }
        }
        // The load (0x1604c0 -> 0x160250) builds the mesh (+0x20) with its default "Debug Info:" text, after our
        // first set (test 10e showed "Debug Info"): re-apply the text until both meshes exist, then once more.
        u8 rdy = (u8)((*(void**)((u8*)g.osd_t[0] + 0x20) ? 1 : 0) | (*(void**)((u8*)g.osd_t[1] + 0x20) ? 2 : 0));
#ifdef FFX60_STORY
        if (!*(void**)((u8*)g2.osd_t3 + 0x20)) rdy = 0;
#endif
        if (rdy != 3 || rdy != g.osd_rdy) g.osd_st = 0xff;
        g.osd_rdy = rdy;
        if (st != g.osd_st || g.osd_px != g.osd_r || g.osd_py != g.osd_dy) {
            static const char* const sp[4] = { "", "Battle Speed 2x", "Battle Speed 4x", "Battle Speed 8x" };
            const char* l[3] = { sp[st & 3], (st & 4) ? "Random Encounters Disabled" : "", (st & 0x10) ? "Invincible" : "" };
            float y = cfg_osd_y;
            g.osd_n = 0;
            for (int i = 0; i < 3; i++) {
                int w = 0;
                while (l[i][w]) w++;
                if (!w) continue;
                void* t = *osd_line(g.osd_n++);
                txt_set(t, l[i]);
                float left = g.osd_r - ((float)w - (i == 2 ? 0.7f : 0.0f)) * g.osd_cw;   // screen X of the line's left edge ("Invincible" has narrow letters)
                txt_pos(t, -left / 0.32f - 1.7778f, y);
                y -= g.osd_dy > 0.0f ? g.osd_dy : 0.6f;
            }
            g.osd_st = st; g.osd_px = g.osd_r; g.osd_py = g.osd_dy;
        }
        for (int i = 0; i < g.osd_n; i++) osd_show(*osd_line(i), rend);
        g.n_osdtxt++;
    }
    if (cfg_osdcal) {                                // markers: x -7..3 along y = 17 and y = 9, y 1..19 at x = -2
        enum { NX = 11, NY = 10, N = 2 * NX + NY };
        if (!g.osd_cal) {
            void** c = (void**)game_new(N * sizeof(void*));
            if (!c) return;
            for (int i = 0; i < N; i++) c[i] = 0;
            g.osd_cal = c;
        }
        void** c = g.osd_cal;
        for (int i = 0; i < N; i++) {
            if (!c[i] && !(c[i] = osd_new())) return;
            u32 bit = 1u << i, ok = *(void**)((u8*)c[i] + 0x20) ? bit : 0;
            if (!ok || !(g.osd_calrdy & bit)) {      // set until the mesh exists, then once more (see above)
                g.osd_calrdy = (g.osd_calrdy & ~bit) | ok;
                if (i < 2 * NX) {
                    int x = i % NX - 7;
                    txt_set(c[i], k_cal[x + 7]); txt_pos(c[i], (float)x, i < NX ? 17.0f : 9.0f);
                } else {
                    int y = (i - 2 * NX) * 2 + 1;
                    txt_set(c[i], k_caly[i - 2 * NX]); txt_pos(c[i], -2.0f, (float)y);
                }
            }
            osd_show(c[i], rend);
        }
    }
}

#ifdef FFX60_BATTLESEL
// Battle select = the debug menu's battle page (page 7) opened by L3+Circle, without the cheat option. Its
// "start" (cursor line 4, Cross) called 0x2c25b0 -> battle start 0x264f30(0, area, group, formation) directly;
// that call (0x1cbbce) now comes here and requests the battle like the encounter roll's debug-force path
// (0x265e3a): battle struct +0x12 = 1, +0x1a2a area index, +0x1a2c group, +0x1a2d formation, danger
// accumulators reset; the field code takes the request (0x266190) and the battle state machine starts it.
extern u8 game_btl[0x1a30];                          // 0x18a10680 battle struct
extern volatile s32 game_dbs_area, game_dbs_group, game_dbs_form;   // 0x9ed1a4, 0x12cb4a0, 0x12cb4a4

void bs_start(void) {                                // runs inside the page handler, from dm_tick (game thread)
    if (in_battle()) { logf("battle select: already in battle (state %d)", game_btl_state); return; }
    u8* b = game_btl;
    *(volatile s16*)(b + 0x1a2a) = (s16)game_dbs_area;
    b[0x1a2c] = (u8)game_dbs_group;
    b[0x1a2d] = (u8)game_dbs_form;
    b[0x194] = 0; b[0x195] = 0;
    *(volatile u32*)(b + 0x198) = 0; *(volatile u32*)(b + 0x19c) = 0;
    *(volatile u32*)(b + 0x1a0) = 0x3f800000; *(volatile u32*)(b + 0x1a4) = 0x3f800000;
    b[0x12] = 1;
    logf("battle select: requested area %d group %d formation %d", game_dbs_area, game_dbs_group, game_dbs_form);
    g.dm_open = 0;                                   // close the menu so the field runs and takes the request
}
#endif

#ifdef FFX60_DBGMENU
// Debug menu. The Virtuos debug menu is still in the game: 10 pages (getters below) are drawn every frame when
// visible (0x13c170) and their text is rebuilt by the app update (0x129d50), but the code that read the pad for
// them was cut: the page handlers (page, input) are never called, and they read a Phyre input object nothing
// live fills. Here L1/R1 change page via the manager's show-page 0x192820(mgr, page), and the shown page's
// handler runs with a fake input object built from the real pad:
//   input+0x3b0 -> devs; devs+0x70 / +0x78 -> pad (devices 0 and 1: pages 6-9 read buttons from device 1,
//   sticks from device 0; test 10b filled only device 0, so only pages 0/1 reacted): button bytes
//   pad+0x30+(id-0xb) for ids 0xb..0x1a (0xf64a0 held, 0xf6520 held-and-clear), axis pointers pad+0x50..+0x68
//   (floats +0x24/+0x28, 0xf6380, zero = centred); devs+0xa8 keyboard left null (0xf6280 / 0xf61e0 return 0).
// Button ids (from the handlers: Up/Down cursor 0x17/0x19, Left/Right value 0x1a/0x18, confirm 0xd; the rest is a
// guess in PlayStation order): 0xb Triangle, 0xc Circle, 0xd Cross, 0xe Square, 0x11 L2, 0x12 R2, 0x13 L3,
// 0x14 R3, 0x15 touch pad, 0x16 Options. L1/R1 (0xf/0x10) are kept for page changes. Closing hides all pages
// (0x192e10). Pages 2 and 5 only react on the dev test map "grid00"; pages 3 and 4 need [0x1363214].
void* dm_mgr(void);                                  // 0x1927f0: menu manager (page index at +8, 10 = none)
void  dm_show(void* mgr, int page);                  // 0x192820
void  dm_hide(void* mgr);                            // 0x192e10
void* dmg0(void); void* dmg1(void); void* dmg2(void); void* dmg3(void); void* dmg4(void);
void* dmg5(void); void* dmg6(void); void* dmg7(void); void* dmg8(void); void* dmg9(void);
void dmh0(void*, void*); void dmh1(void*, void*); void dmh2(void*, void*); void dmh3(void*, void*);
void dmh4(void*, void*); void dmh5(void*, void*); void dmh6(void*, void*); void dmh7(void*, void*);
void dmh8(void*, void*); void dmh9(void*, void*);
extern volatile s32 game_dm_rep0, game_dm_rep1, game_dm_rep;   // key-repeat counters (page 0, page 1, pages 2-9)

static void* (*const k_dm_get[10])(void) = { dmg0, dmg1, dmg2, dmg3, dmg4, dmg5, dmg6, dmg7, dmg8, dmg9 };
static void (*const k_dm_pad[10])(void*, void*) = { dmh0, dmh1, dmh2, dmh3, dmh4, dmh5, dmh6, dmh7, dmh8, dmh9 };
static const u32 k_dm_bit[16] = {                    // ids 0xb..0x1a -> ScePad button bits
    0x1000, 0x2000, 0x4000, 0x8000, 0, 0, 0x0100, 0x0200, 0x0002, 0x0004, 0x100000, 0x0008,
    0x0010, 0x0020, 0x0040, 0x0080 };

static void dm_tick(void) {
    u32 c = __atomic_exchange_n(&g.dm_cmd, 0, __ATOMIC_RELAXED);
    void* mgr = dm_mgr();
    int allowed = cfg_dbgmenu || g.dm_bs;
    if (!allowed || !g.dm_open || !mgr) {
        if (g.dm_shown) { g.dm_shown = 0; if (mgr) dm_hide(mgr); logf("debug menu: closed"); }
        if (g.dm_open && (!mgr || !allowed)) g.dm_open = 0;
        return;
    }
    if (!g.dm_in) {
        u8* p = (u8*)malloc(0x600);
        if (!p) { g.dm_open = 0; logf("debug menu: no memory"); return; }
        memset(p, 0, 0x600);
        u8* devs = p + 0x400, *pad = p + 0x500, *axis = p + 0x5a0;
        *(u8**)(p + 0x3b0) = devs;
        for (int i = 0; i < 7; i++) *(u8**)(devs + 0x70 + 8 * i) = pad;   // devices 0..6 (pages 6-9 use 1)
        for (int i = 0; i < 4; i++) *(u8**)(pad + 0x50 + 8 * i) = axis;
        g.dm_in = p;
    }
    u8* pad = g.dm_in + 0x500;
    int lock = g.dm_bs && !cfg_dbgmenu;              // battle select: battle page only
    if (!g.dm_shown) {
        g.dm_shown = 1;
        if (g.dm_bs) g.dm_page = 7;
        if (g.dm_page > 9) g.dm_page = 0;
        memset(pad + 0x30, 0, 16);
        dm_show(mgr, g.dm_page);
        logf(g.dm_bs ? "battle select: open (debug menu page 7)" : "debug menu: open, page %d", g.dm_page);
        return;
    }
    if (!lock && (c & (PAD_L1 | PAD_R1))) {
        g.dm_page = (u8)((g.dm_page + ((c & PAD_R1) ? 1 : 9)) % 10);
        memset(pad + 0x30, 0, 16);
        dm_show(mgr, g.dm_page);
        logf("debug menu: page %d", g.dm_page);
        return;
    }
    // The engine reported held buttons every frame (0xf6520 only consumes them for that frame) and the handlers
    // act when their repeat counter reaches 3 (every 4th frame while held). Held state every frame; a new press
    // sets the page's counter to 3 so it acts at once; the handler runs at 30 Hz (every other pass, or on a new
    // press) like the original 30 fps game, so holding repeats at ~7.5 steps per second.
    u32 v = g.dm_btn, any = 0;
    for (int i = 0; i < 16; i++) {
        u32 b = k_dm_bit[i];
        if (!b) continue;
        pad[0x30 + i] = (v | c) & b ? 1 : 0;
        any |= c & b;
    }
    g.dm_tick ^= 1;
    if (!any && g.dm_tick) return;
    if (any) {
        volatile s32* rep = g.dm_page == 0 ? &game_dm_rep0 : g.dm_page == 1 ? &game_dm_rep1 : &game_dm_rep;
        *rep = 3;
        g.dm_tick = 0;
    }
    void* page = k_dm_get[g.dm_page]();
    if (page) k_dm_pad[g.dm_page](page, g.dm_in);
}
#endif

#pragma clang section text=""

// Game thread, once per pass (from pace_pre): change lines for the log.
#ifdef FFX60_CHEATS
void chr_learn_all(void);                            // 0x294ca0
void chr_join(int id, int on);                       // 0x294a50
extern u8 game_save[];                               // 0x18a08f80
extern u8* volatile game_btl_chrs[];                 // 0x12c90e8: battle character table (stride 0xfc0)
// Battle AI scripts get random numbers from script function 15 (table 0xa3fb00, stride 0x20, slot 0xa3fb78 =
// 0x2a6460: Btl_Rand(17)); scripts take it modulo N (e.g. Yojimbo's attack choice). The wrapper's entry jumps here:
// with g.ai_force != 0 (set by remote poke, address in the boot log) every call returns ai_force - 1 (stream still
// advanced). Test aid for random moves (Zanmato).
u32 btl_rand(int stream);                            // 0x2a00b0
u32 ai_rand(void) {
    u32 r = btl_rand(0x11), f = g.ai_force;
    g.n_airand++;
    return f ? f - 1 : r;
}

// "no haste (test)": in battle, party characters 0..7 (table [0x12c90e8], stride 0xfc0) lose Haste every pass:
// turn counter +0x61f (status turns from +0x614: Sleep..Regen, Haste = index 11; 0xff = permanent) and bit 11 of
// the status masks +0x638 (auto statuses, set by Auto-Haste) and +0x63e. For animation-speed A/B tests.
static void ch_nohaste(void) {
    if (!cfg_nohaste || !in_battle()) return;
    u8* t = *game_btl_chrs;
    if (!t) return;
    int n = 0;
    for (int i = 0; i < 8; i++) {
        u8* c = t + i * 0xfc0;
        if (c[0x61f] || (*(u16*)(c + 0x638) & 0x800) || (*(u16*)(c + 0x63e) & 0x800)) n++;
        c[0x61f] = 0; *(u16*)(c + 0x638) &= ~0x800; *(u16*)(c + 0x63e) &= ~0x800;
    }
    if (n && !g.nh_shown) { g.nh_shown = 1; logf("cheats: haste removed from %d party characters (no haste)", n); }
}

static void ch_tick(void) {
    ch_nohaste();
    if (!in_battle()) g.nh_shown = 0;
    if (!g.ai_shown) { g.ai_shown = 1; logf("cheats: AI rand force word at %p (poke value+1, 0 = off)", (void*)&g.ai_force); }
    u32 c = __atomic_exchange_n(&g.x_cheat, 0, __ATOMIC_RELAXED);
    if (!c || cfg_noextras || (!cfg_cheats && !(c & 0x80u))) return;   // 0x80: remote control request
    if (in_battle()) { logf("cheats: not in battle (request %#x dropped)", c); return; }
    if (c & 1) { chr_learn_all(); logf("cheats: all abilities learned (all characters)"); }
    if (c & 2) {
        for (int i = 0; i < 7; i++) {
            u8* r = game_save + 0x55d0 + i * 0x94;
            *(u32*)(r + 0x00) = 99999; *(u32*)(r + 0x18) = 99999;
            *(u32*)(r + 0x04) = 9999;  *(u32*)(r + 0x1c) = 9999;
            for (int k = 0x2b; k <= 0x32; k++) r[k] = 255;
        }
        logf("cheats: max HP/MP and stats (Tidus..Rikku)");
    }
    if (c & 4) { for (int i = 0; i < 7; i++) chr_join(i, 1); logf("cheats: Tidus..Rikku available in the party"); }
    if (c & 8) { for (int i = 8; i < 18; i++) chr_join(i, 1); logf("cheats: aeons (ids 8..17) joined"); }
}
#endif

static void xtra_report(void) {
#ifdef FFX60_DBGMENU
    dm_tick();
#endif
#ifdef FFX60_CHEATS
    ch_tick();
#endif
    if (g.x_speed != g.x_shown_speed) {
        logf("extras: battle speed %dx (battle state %d)", 1 << g.x_speed, game_btl_state);
        g.x_shown_speed = g.x_speed;
    }
    if (g.x_noenc != g.x_shown_noenc) {
        logf("extras: random encounters %s", g.x_noenc ? "OFF" : "on");
        g.x_shown_noenc = g.x_noenc;
    }
    u8 b = in_battle();
    if (b != g.x_shown_btl) {
        logf("extras: battle %s (state %d, speed %dx)", b ? "start" : "end", game_btl_state, 1 << g.x_speed);
        g.x_shown_btl = b;
    }
    if (g.osd_err == 1) { g.osd_err = 2; logf("osd: text object load failed, no on-screen text"); }
    if (g.osd_r != g.osd_lr || g.osd_cw != g.osd_lcw || g.osd_dy != g.osd_ldy) {
        g.osd_lr = g.osd_r; g.osd_lcw = g.osd_cw; g.osd_ldy = g.osd_dy;
        logf("osd: right edge %d/1000 advance %d/10000 line spacing %d/100 (font height %u)",
             (int)(g.osd_r * 1000.0f + 0.5f), (int)(g.osd_cw * 10000.0f + 0.5f), (int)(g.osd_dy * 100.0f + 0.5f),
             g.osd_F);
    }
}

// Runs extra skip-render logic passes (4x / 8x), then the normal pass. Entered from pace_entry with dt in xmm0.
void Sg_MainLoop(float dt);
void pace_pre(void);
void pace_post(void);
void pace_run(float dt) {
    if (game_backlog == 0) {                         // only at the start of a runner call, never mid catch-up
        int n = spd_extra();
        for (int i = 0; i < n; i++) {
            game_backlog = 2;                        // pass skips frame sync, sets skip-render, backlog -> 1
            pace_pre(); Sg_MainLoop(dt); pace_post();
            game_backlog = 0;                        // the normal pass below syncs and computes its own ticks
            g.n_extra++;
        }
    }
    pace_pre(); Sg_MainLoop(dt); pace_post();
}

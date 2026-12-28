// 5c, UI rows (prepared 2026-12-18, not yet tested on hardware): 2D/menu animations that stepped once per pass.
//
// Included at the end of ffx60.c only when built with `tools/build.py --ui` (defines FFX60_UI).
// Addresses: analysis/ffx_ps4_map.md, section "UI rows". Each row follows the PC row of the same name:
//  - UI-001  screen fades (incl. lightning flash): Sg_ScreenFadeUpdate 0x341730 (call 0x345ada) runs on draw-only
//            passes too; there its state (slots 0x1326640 x5 stride 0x10, mask 0x1326690, outputs 0x1326630..3f)
//            and the fade type 0x9f8274 are put back after the call (it still draws).
//  - UI-013  underwater distortion grid 0x445810(scene, n) (call 0x43c48a): wave phases scene+0xe5d28/+0xe5d2c
//            keep half of each paced pass's step.
//  - UI-014  minimap draw 0x4553d0(obj, mode) (tail jumps 0x4553c5, 0x45cd5c): player-arrow pulse obj+0x88 put
//            back on draw-only passes.
//  - UI-021  title screen water flipbook 0x14e650 (tail jump 0x1181ca): frame byte 0xe6f8d1 + counter 0xe6f8d2
//            put back on draw-only passes.
//  - UI-022  Lulu's Fury: the runner's stick poll 0x161cb0 (call 0x345f02, only while armed 0x1363220) is held
//            and made in pace_pre on non-draw passes, so each tick takes one sample (as at 30 fps).
//  - UI-SPH-001  Sphere Grid update 0x5f7600 (task tail jump 0x40b560) skipped on draw-only passes.
//  - UI-SPH-002  Sphere Grid particle program step (0x60318d, return 0x603192) paused like MAG-006 (particles.c).
//  - UI-SPH-003  Sphere Grid hand bob grid+0x18f88 (float) / +0x18f8c (phase), grid = [0x18f23e00]: only the hand
//            draw 0x5fea70 and the grid init write them, so they are rolled back over each draw-only pass.
// Off with "speed fixes off" or "UI fixes off".
#pragma clang section text=".cave2"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_noui = 0;     // "UI fixes off" option
#define UI_OFF (cfg_nofix || cfg_noui)

struct ui {
    u8 fury_held, sph_taken;
    u8* sph_grid;
    u32 sph[2];
    u32 n_fade, n_grid, n_mm, n_water, n_fury, n_sph, n_hand;   // per-second counters
};

extern u8 ui_fade_state[];          // 0x1326630 .. 0x1326694: fade outputs, 5 slots, active mask
extern volatile s32 ui_fade_type;   // 0x9f8274
extern volatile u8 ui_water_frame[];// 0xe6f8d1 water frame byte, +1 counter
extern volatile s32 ui_fury_armed;  // 0x1363220
extern u8* volatile ui_grid_ptr;    // 0x18f23e00
void ui_fade_fn(void);              // 0x341730
void ui_grid_fn(u8* scene, int n);  // 0x445810
void ui_mm_fn(u8* obj, int mode);   // 0x4553d0
void ui_water_fn(void);             // 0x14e650
void ui_fury_fn(void);              // 0x161cb0
void ui_sph_fn(void);               // 0x5f7600

static struct ui* ui_get(void) {
    if (!g.ui) { g.ui = malloc(sizeof(struct ui)); if (g.ui) memset(g.ui, 0, sizeof(struct ui)); }
    return (struct ui*)g.ui;
}
static int ui_draw(void) { return !UI_OFF && g.kind == K_DRAW; }

// Full-screen effect object [0xe7a4a8] (script opcode 0x2fc732, screen drawn as a 1856-point sheet): its update 0x184fd0 adds a
// fixed 0.098 to the timer +0xb8 per main loop pass, so twice as fast at 60. Fix: half the step
// (2026-12-23; the other effects updated by 0x141bf0 use the time step, tools/tests/updsteps.py). No room for a hook in
// either cave: build.py (RAW) halves the constant 0x84e580 instead, so it is too slow in the 30 fps comparison mode.

#define FADE_LEN 0x64
void ui_fade(void) {
    struct ui* u = ui_get();
    if (!u || !ui_draw()) { ui_fade_fn(); return; }
    u8 s[FADE_LEN]; s32 t = ui_fade_type;
    memcpy(s, ui_fade_state, FADE_LEN);
    ui_fade_fn();
    memcpy(ui_fade_state, s, FADE_LEN);
    ui_fade_type = t;
    u->n_fade++;
}

void ui_grid(u8* scene, int n) {
    struct ui* u = ui_get();
    if (!u || UI_OFF || (g.kind != K_LOGIC && g.kind != K_DRAW) || !scene) { ui_grid_fn(scene, n); return; }
    volatile float* ph = (volatile float*)(scene + 0xe5d28);
    float a0 = ph[0], b0 = ph[1];
    ui_grid_fn(scene, n);
    ph[0] = a0 + (ph[0] - a0) * 0.5f;
    ph[1] = b0 + (ph[1] - b0) * 0.5f;
    u->n_grid++;
}

void ui_minimap(u8* obj, int mode) {
    struct ui* u = ui_get();
    if (!u || !ui_draw() || !obj) { ui_mm_fn(obj, mode); return; }
    u32 c = *(volatile u32*)(obj + 0x88);
    ui_mm_fn(obj, mode);
    *(volatile u32*)(obj + 0x88) = c;
    u->n_mm++;
}

void ui_water(void) {
    struct ui* u = ui_get();
    if (!u || !ui_draw()) { ui_water_fn(); return; }
    u8 f = ui_water_frame[0], c = ui_water_frame[1];
    ui_water_fn();
    ui_water_frame[0] = f; ui_water_frame[1] = c;
    u->n_water++;
}

void ui_fury(void) {               // the runner's poll (it runs before pace_pre of the same pass)
    struct ui* u = ui_get();
    if (!u || UI_OFF) { ui_fury_fn(); return; }
    u->fury_held = 1;
}

void ui_sph_update(void) {
    struct ui* u = ui_get();
    if (u && ui_draw()) { u->n_sph++; return; }
    ui_sph_fn();
}

static void ui_pre(int kind) {
    struct ui* u = (struct ui*)g.ui;
    if (!u) return;
    if (u->fury_held) {
        u->fury_held = 0;
        if (kind != K_DRAW && ui_fury_armed) { ui_fury_fn(); u->n_fury++; }
    }
    u->sph_taken = 0;
    u8* gr = ui_grid_ptr;
    if (!UI_OFF && kind == K_DRAW && gr) {
        u->sph_grid = gr;
        u->sph[0] = *(volatile u32*)(gr + 0x18f88);
        u->sph[1] = *(volatile u32*)(gr + 0x18f8c);
        u->sph_taken = 1;
    }
}

static void ui_post(void) {
    struct ui* u = (struct ui*)g.ui;
    if (!u || !u->sph_taken) return;
    u->sph_taken = 0;
    u8* gr = ui_grid_ptr;
    if (gr != u->sph_grid) return;
    volatile u32* p = (volatile u32*)(gr + 0x18f88);
    if (p[0] != u->sph[0] || p[1] != u->sph[1]) u->n_hand++;
    p[0] = u->sph[0]; p[1] = u->sph[1];
}

// UI-BLUR (2026-12-23): the game's two lasting full-screen blurs mix the stored last picture in on every pass, so at 60 fps
// their trails were half as long.
//  - MotionBlur (strength 0..128 / 128; set once by 0x341390, 10 callers: field scripts, magic; stays on until set to 0. Second way:
//    fade code 0x341a9f / 0x34236a, draw 0x140494..): weight of the last picture -> its square root unless the pass is a stock
//    one, so two passes keep as much of it as one tick.
//  - BlurEffectEx (zoom blur, magic G_FLARE, type 0): a draw-only pass draws over the stored picture but does not add to it
//    (last call of its draw 0x1861d0; 5th argument 1 = the copy into the stored picture).
int blur_copy_fn(void* a, void* b, void* c, void* d, int store, int f, int h); // 0x159a90
int blur_alpha_fn(void* o, float w);                                           // 0x19b450
int blur_copy(void* a, void* b, void* c, void* d, int store, int f, int h) {
    if (store && ui_draw()) return 0;
    return blur_copy_fn(a, b, c, d, store, f, h);
}
int blur_alpha(void* o, float w) {
    if (!UI_OFF && g.kind != K_STOCK && w > 0) __asm__("vsqrtss %0, %0, %0" : "+x"(w));
    return blur_alpha_fn(o, w);
}

// UI-NAMES (2026-12-24, not in the PC mod): the battle party window 0x3a8d20 shows a character's status effects one after another, each
// for 20 passes (row data 0x1365340 + n * 0x..: -4 countdown, -2 index, +0 count): twice as fast at 60. Draw-only passes keep the
// current one: from 0x3a92fe (movzx ecx,word [r15-4]) to 0x3a8d61 (show it) without counting. rax = count, still needed.
int ui_hold(void) { return ui_draw(); }
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl ui_names\n"
    "ui_names:\n"
    "  push %rax\n  push %rax\n"                      // 2 pushes keep the call aligned
    "  call ui_hold\n"
    "  test %eax, %eax\n"
    "  pop %rax\n  pop %rax\n"
    "  jne ui_names_show\n"
    "  movzwl -4(%r15), %ecx\n"
    "  jmp ui_names_back\n"                           // 0x3a9303: lea edx,[rcx-1]
// UI-SCROLL (2026-12-24, not in the PC mod): text wider than its battle list window (0x412130, called by the window draw callbacks) waits
// 51 passes, slides 0.5 per pass, waits again: twice as fast at 60. Draw-only passes skip the step (0x41231b -> 0x41265b = draw at the
// current offset). Stack is aligned there; ui_hold touches rax only, xmm3 / xmm4 stay.
    ".globl ui_scroll\n"
    "ui_scroll:\n"
    "  call ui_hold\n"
    "  test %eax, %eax\n"
    "  jne ui_scroll_draw\n"
    "  lea ui_scroll_mode(%rip), %rax\n"
    "  jmp ui_scroll_back\n"                          // 0x412322: movsx ecx,[rbx+rax]
    ".text\n");

// UI-MSG / UI-COUNT (2026-12-24, not in the PC mod; found by tools/an_ease.py): two battle displays move a value each time they are drawn.
//  - 0x3aa630 message line: text wider than its box slides 0.8 per draw (x offset 0x1365130)
//  - 0x28a420 countdown number over a character: colour pulse, phase char+0xf78 += 0.125 * n / (n + 1) per draw
// Draw-only passes draw them and put the value back.
#pragma clang section text=".cave3"
void ui_msg_fn(void);                      // 0x3aa630
void ui_count_fn(void);                    // 0x28a420
extern volatile u32 ui_msg_x;              // 0x1365130
extern u8* volatile ui_chars;              // 0x12c90e8: battle characters, 0xfc0 bytes each, 31 of them
void ui_msg(void) {
    u32 x = ui_msg_x;
    ui_msg_fn();
    if (ui_draw()) ui_msg_x = x;
}
void ui_count(void) {
    u32 v[31]; u8* c = ui_chars;
    if (!c || !ui_draw()) { ui_count_fn(); return; }
    for (int i = 0; i < 31; i++) v[i] = *(volatile u32*)(c + i * 0xfc0 + 0xf78);
    ui_count_fn();
    for (int i = 0; i < 31; i++) *(volatile u32*)(c + i * 0xfc0 + 0xf78) = v[i];
}
// UI-BLUR3 (2026-12-24, tools/an_copies.py + an_swaps.py): the sheet effect (object [0xe7a4a8], draw 0x1853b0) keeps the last picture:
// it exchanges its two pictures (+0, +8), draws the kept one (+8) into the new frame and stores the result in the other (+0). On draw-only
// passes they are exchanged back afterwards: the kept picture stays the one of the last tick, so it is blended in 30 times a second.
int ui_sheet_fn(void** o);                 // 0x1853b0
int ui_sheet(void** o) {
    void* a = o[0];
    int r = ui_sheet_fn(o);
    if (ui_draw() && o[0] != a) { o[1] = o[0]; o[0] = a; }
    return r;
}
#pragma clang section text=".cave2"

static void ui_report(void) {
    struct ui* u = (struct ui*)g.ui;
    if (!u) return;
    if (u->n_fade || u->n_grid || u->n_mm || u->n_water || u->n_fury || u->n_sph || u->n_hand)
        logf("1s ui: fade held %u | grid %u | minimap %u | water %u | fury polls %u | sphere skips %u hand %u",
             u->n_fade, u->n_grid, u->n_mm, u->n_water, u->n_fury, u->n_sph, u->n_hand);
    u->n_fade = u->n_grid = u->n_mm = u->n_water = u->n_fury = u->n_sph = u->n_hand = 0;
}

#pragma clang section text=""

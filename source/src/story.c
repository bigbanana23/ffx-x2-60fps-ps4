// Player options in the game's own Config menu: Frame Rate, Story Mode, Cheat Shortcuts (build.py --story).
//
// Three rows are added below the game's eight. The choices live in unused high bits of the game's config word
// (save block + 0x3d0c, written into every save file); 0 = default, so old saves and saves made without the patch
// give 30 fps (user's choice), shortcuts on, Story Mode off. Option "test cheats" forces 60 fps for the test scripts.
//
// Story Mode: random battles half as often (the encounter roll 0x265e00 adds up the distance walked: it gets half of it)
// and double rewards for random battles only (AP, gil, item amounts, chance of dropped equipment); battles started by
// the story keep their normal rewards.
//
// Config menu: a row is 0x40 bytes (+8 number of values, +0xc current, +0x10 enabled, +0x18 get(row), +0x20 set(row),
// +0x28 label text id u16, +0x2c / +0x30 value text ids); the menu keeps a pointer to a list of row pointers at 0x13668e8.
// The number of rows (8) was a constant in four places, patched to 11 by build.py; the row step is 740 / rows.
#pragma clang section text=".cave4" rodata=".cave4.ro"

#define CM_60     0x01000000u                        // config word bits (all zero in stock saves)
#define CM_NOKEYS 0x02000000u
#define CM_STORY  0x04000000u
#define CM_WORD   (*(volatile u32*)(game_save_b + 0x3d0c))
#define CM_ID     0x7f00u                            // our text ids: 0x7f00 + index into k_txt

extern u8 game_save_b[];                             // 0x18a08f80
extern u8 game_btl_b[];                              // 0x18a10680: battle struct, +0x12 = battle requested
extern u8 game_reward[];                             // 0x18a12a50: +0x80 AP per character x18, +0xcc gil
extern void* volatile game_cfgrows;                  // 0x13668e8
void* cm_text_fn(u32 id);                            // 0x3cf510
void* cm_help_fn(u32 id);                            // 0x3cf720
void* sm_msg_fn(int id);                             // 0x373340: text of a message of the running event
void  sm_close_fn(int win);                          // 0x3731b0: close a message window
void  sm_grid_fn(void* p);                           // 0x5fcb70: set up the chosen sphere grid
void  sm_loot_fn(int killer, u8* mon, u8* loot, int overkill, int flags);   // 0x281a50

const float cm_rowsf = 11.0f;                        // row step = 740 / this (was 8)

// Text in the game's own alphabet (made from ASCII when the menu first opens). Per row: label, value 1, value 2, help 1, help 2.
static const char k_txt[3][5][64] = {
    { "Frame Rate", "30 FPS", "60 FPS", "Original 30 frames per second.", "Smooth 60 frames per second." },
    { "Story Mode", "ON", "OFF", "Half as many random battles, with double rewards.", "Normal random battles and rewards." },
    { "Cheat Shortcuts", "ON", "OFF", "L3+ Triangle: speed, Square: battles off, Circle: invincible", "L3 button shortcuts do nothing." },
};
static const u32 k_bit[3] = { CM_60, CM_STORY, CM_NOKEYS };
static const u8  k_inv[3] = { 0, 1, 0 };             // bit set = "ON" (Story Mode) instead of "OFF"
static const char k_mlog[] = "options: 60 fps %s, story mode %s, cheat shortcuts %s";
static const char k_ask[] = "new game: options asked";
static const char k_on[] = "on", k_off[] = "off";

struct cmem { void* list[11]; u8 row[3][0x40]; u8 txt[3][5][64]; };

static int cm_row(u8* r) { return (int)((r - &((struct cmem*)g.cm)->row[0][0]) / 0x40); }

#ifdef FFX60_CHEATS
__attribute__((noinline)) static int cm_no60(void) { return !(CM_WORD & CM_60) && !cfg_cheats; }
#else
__attribute__((noinline)) static int cm_no60(void) { return !(CM_WORD & CM_60); }
#endif
__attribute__((noinline)) static int cm_nokeys(void) { return (CM_WORD & CM_NOKEYS) != 0; }
static int cm_story(void) { return (CM_WORD & CM_STORY) != 0; }

void cm_get(u8* r) {
    int k = cm_row(r);
    *(u32*)(r + 0xc) = ((CM_WORD & k_bit[k]) != 0) ^ k_inv[k];
}

void cm_set(u8* r) {
    int k = cm_row(r);
    if ((*(u32*)(r + 0xc) != 0) ^ k_inv[k]) CM_WORD |= k_bit[k];
    else CM_WORD &= ~k_bit[k];
}

// The menu picked its list of 8 rows: use a copy with ours added.
void cm_list_c(void** base) {
    struct cmem* m = (struct cmem*)g.cm;
    if (!m) {
        m = (struct cmem*)malloc(sizeof *m);
        memset(m, 0, sizeof *m);
        for (int i = 0; i < 3; i++) {
            u8* r = m->row[i];
            *(u32*)(r + 8) = 2;
            *(u32*)(r + 0x10) = 1;
            *(void**)(r + 0x18) = (void*)cm_get;
            *(void**)(r + 0x20) = (void*)cm_set;
            *(u32*)(r + 0x28) = 0x30000u | CM_ID | (u32)(i * 8);
            *(u32*)(r + 0x2c) = CM_ID | (u32)(i * 8 + 1);
            *(u32*)(r + 0x30) = CM_ID | (u32)(i * 8 + 2);
            for (int j = 0; j < 5; j++) for (int c = 0; c < 64; c++) {
                u8 a = (u8)k_txt[i][j][c];
                m->txt[i][j][c] = (u8)(a == 0 ? 0 : a < 0x30 ? a + 0x1a : a < 0x3a ? a : a < 0x40 ? a + 0x10 : a + 0xf);
            }
        }
        g.cm = m;
    }
    for (int i = 0; i < 8; i++) m->list[i] = base[i];
    for (int i = 0; i < 3; i++) m->list[8 + i] = m->row[i];
    game_cfgrows = m->list;
}

static void* cm_own(u32 id, int help) {
    struct cmem* m = (struct cmem*)g.cm;
    u32 i = (id >> 3) & 0x1f, j = (id & 7) + (help ? 2u : 0);
    return m && i < 3 && j < 5 ? m->txt[i][j] : 0;
}
void* cm_text(u32 id) { return (id & 0xff00u) == CM_ID ? cm_own(id, 0) : cm_text_fn(id); }
void* cm_help(u32 id) { return (id & 0xff00u) == CM_ID ? cm_own(id, 1) : cm_help_fn(id); }

// Random encounter roll (extras.c enc_hook): half the distance in Story Mode; -1 = it started a battle.
__attribute__((noinline)) static void sm_roll(int area, int zone, float dist) {
    int r = enc_roll(area, zone, cm_story() ? dist * 0.5f : dist);
    if (r == -1) g.sm_rand = 1;
    else if (g.sm_rand == 1 && !game_btl_b[0x12]) g.sm_rand = 0;
}

// Once per pass: the random-battle flag lasts until that battle is over; log changes; constants of per-pass fades.
__attribute__((noinline)) static void sm_tick(int kind) {
    int half = kind == K_LOGIC || kind == K_DRAW;
    g.k_sheet = half ? 0.049f : 0.098f; g.k_blurdn = half ? -0.025f : -0.05f; g.k_blurup = half ? 0.005f : 0.01f;
    if (g.sm_rand == 1 && game_btl_state) g.sm_rand = 2;
    else if (g.sm_rand == 2 && !game_btl_state) g.sm_rand = 0;
    u8 o = (u8)(CM_WORD >> 24);
    if (o != g.sm_seen) {
        g.sm_seen = o;
        if (cm_nokeys()) { g.x_speed = 0; g.x_noenc = 0; g2.x_god = 0; }
        logf(k_mlog, cm_no60() ? k_off : k_on, cm_story() ? k_on : k_off, cm_nokeys() ? k_off : k_on);
    }
    god_tick();
}

// A defeated monster's rewards (every kill). Works on the results, so every multiplier of the game (Double AP ..) counts.
void sm_loot(int killer, u8* mon, u8* loot, int overkill, int flags) {
    if (!loot || g.sm_rand != 2 || !cm_story()) { sm_loot_fn(killer, mon, loot, overkill, flags); return; }
    s32* ap = (s32*)(game_reward + 0x80);
    s32* gil = (s32*)(game_reward + 0xcc);
    s32 before[19];
    u8 keep[0x30];
    for (int i = 0; i < 18; i++) before[i] = ap[i];
    before[18] = *gil;
    for (int i = 0; i < 0x30; i++) keep[i] = loot[i];
    for (int i = 0; i < 4; i++) {                    // items: twice as many (the chances stay)
        loot[0x14 + i] = (u8)(loot[0x14 + i] > 49 ? 99 : loot[0x14 + i] * 2);
        loot[0x20 + i] = (u8)(loot[0x20 + i] > 49 ? 99 : loot[0x20 + i] * 2);
    }
    loot[0xb] = (u8)(loot[0xb] > 127 ? 255 : loot[0xb] * 2);   // equipment: twice the chance
    sm_loot_fn(killer, mon, loot, overkill, flags);
    for (int i = 0; i < 0x30; i++) loot[i] = keep[i];
    for (int i = 0; i < 18; i++) {
        s32 v = ap[i] * 2 - before[i];
        ap[i] = v > 999999999 ? 999999999 : v;
    }
    s32 v = *gil * 2 - before[18];
    *gil = v > 999999999 ? 999999999 : v;
}

// New Game: after the sphere grid and the soundtrack the game also asks for Story Mode, Frame Rate and Cheat Shortcuts.
// The event script (test20, tools/an_ebp.py) shows header text 5, choice 6 (call 0x267) and confirmation 7 / 8 (call 0x13b) for the
// soundtrack and starts over when the answer is No. So the Yes is reported as No until our questions are done, and
// the texts are replaced meanwhile. sm_ask: 0 = off, 1 = grid chosen, 2 = soundtrack picked, 3..5 = our questions.
// The soundtrack window sets the soundtrack from the cursor all the time (0x3c6e80): held at the player's pick.
#include "story_text.h"
static const u8 k_askrow[3] = { 1, 0, 2 };           // question -> Config row (k_bit, k_inv)
static const u8 k_askdef[3] = { 1, 0, 0 };           // cursor starts on the default: OFF, 30 FPS, ON

static int sm_asking(void) {                         // only in the room where the grid was chosen
    if (g.sm_ask && *(volatile u16*)game_save_b != g.sm_room) g.sm_ask = 0;
    return g.sm_ask;
}
void sm_newgame(void* p) {
    g.sm_room = *(volatile u16*)game_save_b;
    g.sm_ask = 1;
    sm_grid_fn(p);
}
void* sm_msg(int id) {                               // text of a message window
    void* t = sm_msg_fn(id);
    int q = sm_asking() - 3;
    g.sm_id = (u8)id;
    if (q < 0 || id < 5 || id > 8) return t;
    return (void*)k_askt[q][id == 5 ? 0 : id == 6 ? 1 : 2 + g.sm_pick];
}
int sm_cursor_c(int first) { return sm_asking() >= 3 && g.sm_id == 6 ? g.sm_pick : first; }
int sm_sound_c(int v) { return sm_asking() >= 3 ? g.sm_snd : v; }
void sm_choice_c(u8* w) {                            // choice window answered: +4 = answer
    int a = sm_asking(), v = *(s16*)(w + 4);
    if (!a || (v & ~1)) return;
    if (a < 3) { g.sm_snd = (u8)v; g.sm_ask = 2; }
    else g.sm_pick = (u8)v;
}
void sm_confirm_c(u8* w) {                           // Yes / No window answered: 0 = Yes
    int a = sm_asking();
    if (a < 2 || *(s16*)(w + 4) != 0) return;
    if (a >= 3) {
        int k = k_askrow[a - 3];
        if (g.sm_pick ^ k_inv[k]) CM_WORD |= k_bit[k];
        else CM_WORD &= ~k_bit[k];
    }
    if (a == 5) { g.sm_ask = 0; logf(k_ask); return; }
    g.sm_pick = k_askdef[a - 2];
    g.sm_ask = (u8)(a + 1);
    *(s16*)(w + 4) = 1;                              // "No": the script asks again, with our next question
    sm_close_fn(0);                                  // header window: opens again with the new text
}

__asm__(
    ".section .cave4,\"ax\",@progbits\n"
    ".globl cm_list\n"
    "cm_list:\n"                                     // replaces mov [0x13668e8], rax
    "  mov %rax, %rdi\n"
    "  jmp cm_list_c\n"
    ".globl sm_choice\n"
    "sm_choice:\n"                                   // window closed: r13 = the call's work area
    "  push %rdi\n"
    "  mov %r13, %rdi\n"
    "  call sm_choice_c\n"
    "  pop %rdi\n"
    "  jmp sm_close_fn\n"
    ".globl sm_confirm\n"
    "sm_confirm:\n"
    "  push %rdi\n"
    "  mov %r13, %rdi\n"
    "  call sm_confirm_c\n"
    "  pop %rdi\n"
    "  jmp sm_close_fn\n"
    ".globl sm_cursor\n"
    "sm_cursor:\n"                                   // choice window opens: ebx = first answer
    "  push %rdi\n"
    "  mov %ebx, %edi\n"
    "  call sm_cursor_c\n"
    "  mov %eax, %ebx\n"
    "  pop %rdi\n"
    "  jmp sm_win_fn\n"
    ".globl sm_sound\n"
    "sm_sound:\n"                                    // soundtrack setter: ebx = wanted soundtrack
    "  sub $8, %rsp\n"
    "  mov %ebx, %edi\n"
    "  call sm_sound_c\n"
    "  mov %eax, %ebx\n"
    "  add $8, %rsp\n"
    "  xor %eax, %eax\n"
    "  jmp sm_save_fn\n"
    ".text\n");
#pragma clang section text="" rodata=""

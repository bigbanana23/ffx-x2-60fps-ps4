// Feature OPT (test17): player options in FFX-2's own Config menu, as in FFX (src/story.c, src/extras.c).
//
//   Frame Rate       30 FPS / 60 FPS   (default 60: FFX-2 asks nothing at New Game, so an untouched save keeps the 60 fps of the earlier builds)
//   Story Mode       ON / OFF          (default OFF) random battles half as often, double EXP, AP, gil and items for random battles only
//   Cheat Shortcuts  ON / OFF          (default ON)  L3+Triangle: battle speed 1x / 2x / 4x / 8x; L3+Square: random battles off / on;
//                                                 L3+Circle: party invincible on / off
//   Always: Options pressed twice within 0.6 s during a video ends the video.
//
// The choices are bits 24..26 of the game's config word (save block + 0x77d0, in every save file); stock code never uses them.
//
// Config page: a row is 0x28 bytes: +0 u16 enabled, +2 label id, +4 number of values, +6 s16 value ids[3], +0xc s16 current, +0x10 init(row) when
// the page opens, +0x18 apply(row) when it closes, +0x20 / +0x24 kind flags (0 = plain). The page keeps a count byte (0x129388c) and a pointer to a list of
// row pointers (0x1293880), both set in 0x493fc0; it scrolls by itself (9 rows in the window). The help line shows the text of the current value.
// Random battles: roll 0x2edd40(map, zone, distance), one caller (0x440624); -1 = it asked for a battle (game_btl +0x11 = 1; scripts write 2).
// Rewards: 0x310df0, called for every defeated monster (0x2f914a): EXP monster +0x6b8 u32, AP +0x6bc u16, gil +0x6c0 u32, two items
// (id, amount) u16 pairs from +0x6cc. The monster's numbers are doubled for the call, so every multiplier of the game still counts.
// Battle speed: with a speed on, every pass is a logic pass (stock motion, 60 Hz = 2x); 4x / 8x add 1 / 3 passes without picture before each
// one, through the game's own catch-up path (backlog = 2 on entry: no frame sync, skip-render flags), with the work the runner 0x33ada0 does between passes.
// Video skip: the player object asks sceAvPlayerIsActive every pass (0x10174b); "no" makes the game stop the player and report the end to the
// story script, exactly as at a normal end. Only with a picture on screen, never while paused and never for looping videos.
// Invincible: every hit goes through 0x2f9c80(attacker, .., target, target record, hit record, ..); damage to the party (ids 0..14) becomes 0 and a
// new KO / petrify / (from a monster) eject is taken out of the hit. Story scripts that set HP themselves still work.
#pragma clang section text=".cave2" rodata=".cave2.ro"
COLD_BEGIN
CFG u8 cfg_noopt = 0;                                // "options off": rows, Story Mode and shortcuts do nothing

#define CM_30     0x01000000u                        // config word bits
#define CM_NOKEYS 0x02000000u
#define CM_STORY  0x04000000u
#define CM_WORD   game_cfgword
#define CM_ID     0x7e00u                            // our text ids: 0x7e00 + row * 8 + (0 label, 1 / 2 values)

extern volatile u32 game_cfgword;                    // 0x1aadf80 = save block 0x1aa67b0 + 0x77d0
extern u8 game_btl[];                                // 0x183dc870: +0x10 battle state (0 = none; 1 = running, others = start / end steps), +0x11 battle asked for
#define OBTL(i) (*(volatile u8*)(game_btl + (i)))
extern volatile s8 game_cfgcount;                    // 0x129388c
extern void* volatile game_cfgrows;                  // 0x1293880
void* cfg_text(int bank, u32 id, int x);             // 0x314830
void* cfg_help(int bank, u32 id, int x);             // 0x3148d0
int   enc_roll(int map, int zone, float dist);       // 0x2edd40
int   mv_playing(u8* pl);                            // 0x6f01a0: sceAvPlayerIsActive of the video player object
int   hit_first(int target);                         // 0x2fd5d0: first call inside 0x2f9c80
void  btl_reward(int killer, void* kchr, int id, u8* mon, void* rewards);     // 0x310df0
int   scePadReadState(int handle, void* data);
void* game_new(u64 n);                               // 0x8f9b30 operator new, used by the memory overlay 0x18c730
void  txt_ctor(void* t);                             // debug text object (0xe0 bytes), the same code as in FFX
int   txt_load(void* t);
void  txt_set(void* t, const char* s);
void  txt_pos(void* t, float x, float y);
void  txt_layout(void* t, int w, int h);
void  txt_vis(void* t, int on);
void  txt_draw(void* t, void* rend);
void  md_draw(void* o, void* rend);                  // 0x18cd70: memory overlay draw (the call we take over)
void  run_reset0(void); void run_reset1(void); void run_reset2(void); void run_reset3(void);  // 0x10bfb0 0x10e790 0x564fe0 0x113ce0
void  Sg_MainLoop(float dt);
void  pace_pre(void);
void  pace_post(void);

struct opt {
    void* list[16]; u8 row[3][0x28]; u8 txt[3][5][64];
    volatile u8 speed, noenc, god; u32 prev, mask;   // written by the pad hook
    volatile u64 t_opt, t_skip;                      // Options button: last press, last double press (us)
    u8 rand;                                         // 1 = random battle asked for, 2 = it runs
    u8 seen, s_speed, s_noenc, s_god, s_btl, s_err;         // last values in the log
    void* t[3]; float dy; u8 st, rdy, n, err;        // text at the top right
    u32 n_extra, n_skip, n_text, n_hit, n_ko, n_video, s_video;
};
static struct opt* op_mem(void) { return gp_magic == MAGIC ? g.opt : 0; }

// Text in the game's own alphabet (made from ASCII at start). Per row: label, value 1, value 2, help 1, help 2.
static const char k_txt[3][5][64] = {
    { "Frame Rate", "30 FPS", "60 FPS", "Original 30 frames per second.", "Smooth 60 frames per second." },
    { "Story Mode", "ON", "OFF", "Half as many random battles, with double rewards.", "Normal random battles and rewards." },
    { "Cheat Shortcuts", "ON", "OFF", "L3+ Triangle: speed, Square: battles off, Circle: invincible", "L3 button shortcuts do nothing." },
};
static const u32 k_bit[3] = { CM_30, CM_STORY, CM_NOKEYS };
static const u8  k_inv[3] = { 1, 1, 0 };             // 1: bit set = the first value

static int op_30(void)     { return !cfg_noopt && (CM_WORD & CM_30) != 0; }
static int op_story(void)  { return !cfg_noopt && (CM_WORD & CM_STORY) != 0; }
static int op_nokeys(void) { return cfg_noopt || (CM_WORD & CM_NOKEYS) != 0; }
static int in_battle(void) { return OBTL(0x10) != 0; }

// ---- Config rows
static int cm_row(u8* r) { return (int)((r - &g.opt->row[0][0]) / 0x28); }
void cm_init(u8* r) {
    int k = cm_row(r);
    *(s16*)(r + 0xc) = (s16)(((CM_WORD & k_bit[k]) != 0) ^ k_inv[k]);
}
void cm_apply(u8* r) {
    int k = cm_row(r);
    if ((*(s16*)(r + 0xc) != 0) ^ k_inv[k]) CM_WORD |= k_bit[k];
    else CM_WORD &= ~k_bit[k];
}

static void opt_init(void) {
    struct opt* m = (struct opt*)malloc(sizeof *m);
    if (!m) return;
    memset(m, 0, sizeof *m);
    for (int i = 0; i < 3; i++) {
        u8* r = m->row[i];
        *(u16*)r = 1;
        *(u16*)(r + 2) = (u16)(CM_ID + i * 8);
        *(u16*)(r + 4) = 2;
        *(u16*)(r + 6) = (u16)(CM_ID + i * 8 + 1);
        *(u16*)(r + 8) = (u16)(CM_ID + i * 8 + 2);
        *(u16*)(r + 0xa) = 0xff;
        *(void**)(r + 0x10) = (void*)cm_init;
        *(void**)(r + 0x18) = (void*)cm_apply;
        for (int j = 0; j < 5; j++) for (int c = 0; c < 64; c++) {
            u8 a = (u8)k_txt[i][j][c];
            m->txt[i][j][c] = (u8)(a == 0 ? 0 : a < 0x30 ? a + 0x1a : a < 0x3a ? a : a < 0x40 ? a + 0x10 : a + 0xf);
        }
    }
    m->seen = 0xff;
    g.opt = m;
}

// The page picked its list of 9 or 10 rows: use a copy with ours added.
void cm_list_c(void** base) {
    struct opt* m = op_mem();
    int n = game_cfgcount;
    if (m && !cfg_noopt && n > 0 && n <= 13) {
        for (int i = 0; i < n; i++) m->list[i] = base[i];
        for (int i = 0; i < 3; i++) m->list[n + i] = m->row[i];
        game_cfgcount = (s8)(n + 3);
        base = m->list;
    }
    game_cfgrows = base;
}

static void* cm_own(u32 id, u32 help) {
    struct opt* m = op_mem();
    u32 i = (id >> 3) & 0x1f, j = (id & 7) + help;
    return m && i < 3 && j < 5 ? m->txt[i][j] : 0;
}
void* cm_text(int bank, u32 id, int x) {
    void* t = (id & 0xffffff00u) == CM_ID ? cm_own(id, 0) : 0;
    return t ? t : cfg_text(bank, id, x);
}
void* cm_help(int bank, u32 id, int x) {
    void* t = (id & 0xffffff00u) == CM_ID ? cm_own(id, 2) : 0;
    return t ? t : cfg_help(bank, id, x);
}

// ---- random battles and rewards
void enc_hook(int map, int zone, float dist) {
    struct opt* m = op_mem();
    if (!m) { enc_roll(map, zone, dist); return; }
    if (m->noenc && !op_nokeys()) { m->n_skip++; return; }
    int r = enc_roll(map, zone, op_story() ? dist * 0.5f : dist);
    if (r == -1) m->rand = OBTL(0x11) == 1;
    else if (m->rand == 1 && !OBTL(0x11)) m->rand = 0;
}

static u16 dbl16(u16 v, u16 max) { return v > max / 2 ? (v > max ? v : max) : (u16)(v * 2); }
void reward_hook(int killer, void* kchr, int id, u8* mon, void* rewards) {
    struct opt* m = op_mem();
    if (!m || m->rand != 2 || !op_story()) { btl_reward(killer, kchr, id, mon, rewards); return; }
    u32 exp = *(u32*)(mon + 0x6b8), gil = *(u32*)(mon + 0x6c0);
    u16 ap = *(u16*)(mon + 0x6bc), a0 = *(u16*)(mon + 0x6ce), a1 = *(u16*)(mon + 0x6d2);
    if (exp < 0x10000000u) *(u32*)(mon + 0x6b8) = exp * 2;
    if (gil < 0x01000000u) *(u32*)(mon + 0x6c0) = gil * 2;          // the game may multiply it by 100 and more
    *(u16*)(mon + 0x6bc) = dbl16(ap, 0xffff);
    *(u16*)(mon + 0x6ce) = dbl16(a0, 99);
    *(u16*)(mon + 0x6d2) = dbl16(a1, 99);
    btl_reward(killer, kchr, id, mon, rewards);
    *(u32*)(mon + 0x6b8) = exp; *(u32*)(mon + 0x6c0) = gil;
    *(u16*)(mon + 0x6bc) = ap; *(u16*)(mon + 0x6ce) = a0; *(u16*)(mon + 0x6d2) = a1;
}

// ---- invincible party
#define ST_KO    0x003u                              // status word: 1 KO, 2 petrify
#define ST_EJECT 0x400u
int hit_hook(int target, u8* hit, u8* chr, int attacker) {
    struct opt* m = op_mem();
    if (m && m->god && !op_nokeys() && (u8)target < 15 && *(s32*)(chr + 0x3d0) > 0) {
        for (int i = 0x74; i <= 0x7c; i += 4) if (*(s32*)(hit + i) > 0) { *(s32*)(hit + i) = 0; *(s32*)(chr + 0x1610 + i) = 0; m->n_hit++; }
        u32 bad = (u8)attacker < 15 ? ST_KO : ST_KO | ST_EJECT;
        for (int i = 0; i < 2; i++) {                // new status word, and the one with a time limit; the target's own record holds the old ones
            u32 o = i ? 0x50 : 0x34, add = *(u32*)(hit + o) & bad & ~*(u32*)(chr + (i ? 0x56c : 0x46c));
            if (add) { *(u32*)(hit + o) &= ~add; *(u32*)(chr + 0x1610 + o) &= ~add; m->n_ko++; }
        }
    }
    return hit_first(target);
}

// ---- video skip: pl = video player, 0x50 into the video manager
int mv_hook(u8* pl) {
    struct opt* m = op_mem();
    int r = mv_playing(pl) & 0xff;
    if (!r || !m || !m->t_skip) return r;
    u8* mg = pl - 0x50;
    if (sceKernelGetProcessTime() - m->t_skip > 1500000) { m->t_skip = 0; return r; }                    // too old: no video was there
    if (!mg[0x618] || mg[0x642] || *(u32*)(pl + 0x110) == 4) return r;                                   // no picture yet, looping, paused (+0x641 is 1 in normal play)
    m->t_skip = 0; m->n_video++;
    return 0;
}

// ---- L3 shortcuts. May run on another thread: only writes speed / noenc / god / t_opt / t_skip / prev / mask, never logs.
#define PAD_L3  0x0002u
#define PAD_R3  0x0004u
#define PAD_OPT 0x0008u
#define PAD_CIR 0x2000u
#define PAD_TRI 0x1000u
#define PAD_SQR 0x8000u
int pad_hook(int handle, u32* data) {
    int r = scePadReadState(handle, data);
    struct opt* m = op_mem();
    if (r != 0 || !m || cfg_noopt) return r;
    u32 v = data[0], edge = v & ~m->prev;
    if (edge & PAD_OPT) {
        u64 t = sceKernelGetProcessTime();
        if (t - m->t_opt < 600000) { m->t_skip = t; t = 0; }
        m->t_opt = t;
    }
    if (op_nokeys()) { m->prev = v; return r; }
    if ((v & PAD_L3) && !(v & PAD_R3)) {
        if (edge & PAD_TRI) m->speed = (u8)((m->speed + 1) & 3);
        if (edge & PAD_SQR) m->noenc ^= 1;
        if (edge & PAD_CIR) m->god ^= 1;
        m->mask |= v & (PAD_TRI | PAD_SQR | PAD_CIR);
    }
    m->mask &= v;                                    // hidden from the game until released, even if L3 goes first
    m->prev = v;
    data[0] = v & ~m->mask;
    return r;
}

// Battle speed on for this pass; not under a menu / title / voice hold.
static int spd_active(void) { return g.opt && g.opt->speed && !op_nokeys() && in_battle(); }

// Runs the extra passes without picture (4x / 8x), then the normal pass. Entered from pace_entry with dt in xmm0.
static const u8 k_extra[4] = { 0, 0, 1, 3 };
void pace_run(float dt) {
    if (gp_magic == MAGIC && game_backlog == 0 && spd_active() && !(g.hold & (HOLD_MENU | HOLD_TITLE | HOLD_SYNC))) {
        for (int n = k_extra[g.opt->speed & 3]; n > 0; n--) {
            game_backlog = 2;                        // the pass skips the frame sync and the picture and counts down to 1
            pace_pre(); Sg_MainLoop(dt); pace_post();
            game_backlog = 0;                        // the next pass syncs and works out its own ticks
            run_reset0(); run_reset1(); run_reset2(); run_reset3();
            g.opt->n_extra++;
        }
    }
    pace_pre(); Sg_MainLoop(dt); pace_post();
}

// Battle-start shatter (0x3d2210 ends it 120 ticks after its start). Its pieces take 33 steps, only on passes with a picture, then ask the
// renderer for "draw once" instead of "keep drawing". At 8x one pass in four has a picture = 30 steps: "keep drawing" stayed on and the glass
// stood on the screen for good (console 12/27). Now the end itself asks for "draw once".
void shat_once(void);                                // 0x115120: renderer +0xb = 1
int  shat_flag(int on);                              // 0x308330
int shat_end_hook(int on) { shat_once(); return shat_flag(on); }

// ---- text at the top right: positions tuned on hardware in FFX (test 10g), same text object. One object per line: it centres lines in a block.
#define OSD_R  1.78f                                 // right edge, screen units
#define OSD_Y  17.0f
#define OSD_CW 0.024f                                // width of a character
static const char k_s2[] = "Battle Speed 2x", k_s4[] = "Battle Speed 4x", k_s8[] = "Battle Speed 8x", k_ne[] = "Random Encounters Disabled", k_gd[] = "Invincible";

static void* osd_new(struct opt* m) {
    void* t = game_new(0xe0);
    if (!t) return 0;
    txt_ctor(t);
    if (txt_load(t) != 0) { m->err = 1; return 0; }
    txt_vis(t, 1);
    return t;
}

void osd_draw(void* o, void* rend) {
    md_draw(o, rend);
    struct opt* m = op_mem();
    if (!m || m->err || op_nokeys()) return;
    u8 st = (u8)(m->speed | (m->noenc << 2) | (m->god << 3));
    if (!st) return;
    for (int i = 0; i < 3; i++) if (!m->t[i] && !(m->t[i] = osd_new(m))) return;
    if (m->dy == 0.0f) {                             // line step of the layout: 1.3 * glyph height / 720 * 0.5 screen units, 0.1 per y
        void* font = *(void**)((u8*)m->t[0] + 0x18);
        void* fi = font ? *(void**)((u8*)font + 0x50) : 0;
        u32 F = fi ? *(u32*)((u8*)fi + 4) : 0;
        if (F) m->dy = 1.3f * (float)F / 720.0f * 0.5f / 0.1f;
    }
    // Loading puts a default text into the object once its mesh (+0x20) exists: set ours until then and once more after.
    u8 rdy = 0;
    for (int i = 0; i < 3; i++) if (*(void**)((u8*)m->t[i] + 0x20)) rdy |= (u8)(1 << i);
    if (rdy != 7 || rdy != m->rdy || st != m->st) {
        const char* l[3] = { (st & 3) == 1 ? k_s2 : (st & 3) == 2 ? k_s4 : (st & 3) == 3 ? k_s8 : 0, (st & 4) ? k_ne : 0, (st & 8) ? k_gd : 0 };
        float y = OSD_Y;
        m->n = 0;
        for (int i = 0; i < 3; i++) {
            if (!l[i]) continue;
            int w = 0;
            while (l[i][w]) w++;
            void* t = m->t[m->n++];
            txt_set(t, l[i]);
            txt_pos(t, -(OSD_R - ((float)w - (i == 2 ? 0.7f : 0.0f)) * OSD_CW) / 0.32f - 1.7778f, y);
            y -= m->dy > 0.0f ? m->dy : 0.6f;
        }
        m->st = m->dy > 0.0f ? st : 0;
        m->rdy = rdy;
    }
    for (int i = 0; i < m->n; i++) { txt_layout(m->t[i], 1280, 720); txt_draw(m->t[i], rend); }      // nothing until font and mesh are there
    m->n_text++;
}

// Once per pass (pace_pre, game thread).
static const char k_mlog[] = "options: 60 fps %s, story mode %s, cheat shortcuts %s";
static const char k_on[] = "on", k_off[] = "off";
static void opt_tick(void) {
    struct opt* m = g.opt;
    if (!m) return;
    if (m->rand == 1 && in_battle()) m->rand = 2;
    else if (m->rand == 2 && !in_battle()) m->rand = 0;
    u8 o = (u8)(CM_WORD >> 24);
    if (o != m->seen) {
        m->seen = o;
        if (op_nokeys()) { m->speed = 0; m->noenc = 0; m->god = 0; }
        logf(k_mlog, op_30() ? k_off : k_on, op_story() ? k_on : k_off, op_nokeys() ? k_off : k_on);
    }
    if (m->speed != m->s_speed || m->noenc != m->s_noenc) {
        m->s_speed = m->speed; m->s_noenc = m->noenc;
        logf("options: battle speed %dx, random battles %s", 1 << m->speed, m->noenc ? k_off : k_on);
    }
    if (m->god != m->s_god) { m->s_god = m->god; logf("options: invincible %s", m->god ? k_on : k_off); }
    if (m->n_video != m->s_video) { m->s_video = m->n_video; logf("options: video skipped"); }
    u8 b = (u8)(in_battle() ? m->rand == 2 ? 2 : 1 : 0);
    if (b != m->s_btl) {
        m->s_btl = b;
        logf("options: battle %s", b == 2 ? "start, random" : b ? "start, story" : "end");
    }
    if (m->err && !m->s_err) { m->s_err = 1; logf("options: text object could not load, no text on screen"); }
}
static void opt_report(void) {
    struct opt* m = g.opt;
    if (!m || !(m->n_extra | m->n_skip | m->n_text | m->n_hit | m->n_ko)) return;
    logf("1s opt: extra passes %u, rolls left out %u, text drawn %u (ready %d), hits blocked %u, KO blocked %u", m->n_extra, m->n_skip, m->n_text, m->rdy, m->n_hit, m->n_ko);
    m->n_extra = m->n_skip = m->n_text = m->n_hit = m->n_ko = 0;
}

#ifndef X2_HOSTTEST
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl cm_list\n"
    "cm_list:\n"                                     // replaces mov [0x1293880], rax (stack 16-aligned there)
    "  sub $8, %rsp\n"
    "  mov %rax, %rdi\n"
    "  call cm_list_c\n"
    "  add $8, %rsp\n"
    "  ret\n"
    ".globl hit_stub\n"
    "hit_stub:\n"                                    // call at 0x2f9d00: rdi target, rbx hit record, r15 target record, r12 attacker
    "  mov %rbx, %rsi\n"
    "  mov %r15, %rdx\n"
    "  mov %r12d, %ecx\n"
    "  jmp hit_hook\n"
    ".text\n");
#endif
COLD_END
#pragma clang section text="" rodata=""

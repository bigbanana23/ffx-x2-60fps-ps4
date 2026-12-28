// FFX PS4 60 fps runtime (CUSA01244 v1.01). Linked at a fixed address in the code padding after .eh_frame_hdr
// (src/ffx60.ld) and shipped as XML patch lines by tools/build.py. No writable sections: all state lives in `g`,
// a fixed block past the end of the game's data segment; the log ring comes from the game's malloc.
//
// Threads: the game thread runs pace_pre() once per Sg_MainLoop pass and is the ONLY writer of log lines.
// log_thread() only drains the ring to a file and a TCP socket and reports its status through fields of `g`.
#include <stdarg.h>

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef signed char s8; typedef short s16; typedef int s32; typedef long long s64; typedef __SIZE_TYPE__ size_t;

#define VERSION "0.9"

#pragma GCC visibility push(hidden)
// ---- game imports (PLT stubs; addresses generated into build/imports.ld)
void* malloc(size_t);
void* memcpy(void*, const void*, size_t);
int   memcmp(const void*, const void*, size_t);
void* memset(void*, int, size_t);
int   vsnprintf(char*, size_t, const char*, va_list);
u64   sceKernelGetProcessTime(void);
int   sceKernelUsleep(u32);
int   sceKernelOpen(const char*, int, int);
s64   sceKernelWrite(int, const void*, size_t);
int   scePthreadCreate(void* thr, const void* attr, void* (*fn)(void*), void* arg, const char* name);
int   sceNetInit(void);
int   sceNetSocket(const char*, int, int, int);
int   sceNetConnect(int, const void*, u32);
int   sceNetSend(int, const void*, size_t, int);
int   sceNetSocketClose(int);
int   sceNetInetPton(int, const char*, void*);
u16   sceNetHtons(u16);
int   sceNetSetsockopt(int, int, int, const void*, u32);
int   sceVideoOutSetFlipRate(int, int);

// ---- game data (analysis/ffx_ps4_map.md)
extern volatile u32 game_flip_rate;      // 0 = game wants 60 Hz, 1 = 30 Hz
extern volatile s32 game_backlog;
extern volatile u8  game_exec;
extern u8* volatile game_map_owner;      // map id at +0x1eb98
extern volatile s32 game_event_id;       // -1 = none
extern u8* volatile game_video;          // video state; +0x754 = VideoOut handle

// ---- config, written by the XML patch's own lines (zero = off)
// volatile: the XML patch writes this after compilation, so the compiler must not fold the all-zero default away.
#ifndef FFX60_RELEASE
__attribute__((section(".cfg"), used)) const volatile char cfg_host[16] = {0};   // PC address for the TCP log
#endif
#define HOST ((const char*)cfg_host)
#define LOG_PORT 50060
#define LOG_FILE "/data/ffx60.log"

// ---- state
#define MAGIC 0x30365846u   // "FX60"
#define RING  (256u * 1024u)
enum { K_STOCK, K_LOGIC, K_DRAW, K_CATCHUP, K_N };
enum { H_N = 6 };            // frame-time buckets: <13.3, <20, <26.7, <40, <60, >=60 ms

struct cam;
struct act;
struct lim;
struct state {
    u32 magic;
    u32 flip_rate, map, event;          // last seen, for change lines
    u64 t0, last, report_t;
    u64 passes;
    u32 cnt[K_N];
    u32 hist[H_N];
    u64 dt_sum; u32 dt_n, dt_min, dt_max;
    char* ring;
    volatile u64 head;                   // bytes ever written (game thread)
    u64 cur_file, cur_net;               // bytes consumed (log thread)
    volatile s32 fd, sock;
    volatile s32 file_err, net_err, net_state, net_seen; // log thread -> game thread status
    s32 file_reported, net_shown, net_shown_seen;
    u64 dropped, dropped_shown;
    u64 thr[2];                          // scePthread_t (a pointer)
    struct cam* cam;                     // camera smoothing state (game malloc)
    struct act* act;                     // character smoothing state (game malloc)
    struct lim* lim;                     // limb smoothing state (game malloc)
    s32 kind;                            // kind of the current pass
    u8* rb;                              // speed fixes: rollback snapshot (game malloc)
    u8  rb_taken, l5_saved, l5_cleared;
    u32 n_rb, n_l5, n_m8skip, n_m8pass;  // per-second counters
    u32 n_padskip, n_padrun;             // pad latch (UI-017): skipped on draw-only passes / run
#ifdef FFX60_EXTRAS
    volatile u8 x_speed, x_noenc;        // extras (src/extras.c): 0..3 = 1x/2x/4x/8x; encounters off
    u8 x_shown_speed, x_shown_noenc, x_shown_btl;
    u32 x_prev, x_mask;                  // pad buttons last read; combo buttons hidden until released
    u32 n_osd, n_osdtxt, n_extra, n_encskip;   // per-second counters
#endif
#ifdef FFX60_EXTRAS
    void* osd_t[2];                      // extras.c top-right text objects, one per line (frame draw thread)
    float osd_dy, osd_ldy;               // line spacing in y units (from the font height; R3+Up/Down tunes)
    u32 osd_F; u8 osd_n, osd_rdy;        // font glyph height read for the spacing; lines shown; meshes built
    u32 osd_calrdy;                      // calibration markers whose text was set after their mesh existed
    void** osd_cal;                      // calibration markers
    float osd_px, osd_py;                // position the text was laid out with
    float osd_r, osd_cw, osd_lr, osd_lcw;   // live right edge / glyph advance (calibration tuning); last logged
    volatile u32 osd_adj;                // L3+d-pad edges while calibrating (pad thread -> draw)
    u8 osd_st, osd_err;                  // shown state (speed | noenc << 2 | battle << 3); load failed (1 = to log)
#endif
#ifdef FFX60_CHEATS
    volatile u32 x_cheat;                // extras.c test cheats: requests (pad thread -> game thread)
    volatile u32 ai_force;               // extras.c: battle AI script rand (stream 17) forced to ai_force-1 when != 0
    u32 n_airand;                        // AI rand calls per second
    u8 ai_shown;                         // force-word address logged
    u8 nh_shown;                         // "no haste" logged for this battle
#endif
#ifdef FFX60_DBGMENU
    volatile u8 dm_bs;                   // menu opened as battle select (L3+Circle): page 7 only
    volatile u8 dm_open;                 // extras.c debug menu: open (pad thread toggles)
    u8 dm_shown, dm_page, dm_tick;       // game thread: open handled, page shown (0..9), 30 Hz phase
    volatile u32 dm_btn, dm_cmd;         // pad buttons held / press edges (pad thread -> game thread)
    u8* dm_in;                           // fake Phyre input object for the menu's pad handlers (game malloc)
#endif
#ifdef FFX60_TEXANIM
    u32 n_texskip, n_texrun;             // src/texanim.c, per-second counters (worker threads, atomic)
#endif
#ifdef FFX60_PARTICLES
    u32 n_ppprx, n_ppunit, n_ppexe, n_ppfresh;   // src/particles.c, per-second counters (atomic)
#endif
#ifdef FFX60_MAGCLOCK
    u32 mc_before, n_mcheld;             // src/magclock.c
    u8 mc_init;
#endif
#ifdef FFX60_FIELDFX
    u32 n_fxpaused, n_fxfresh, n_fxlogic;   // src/fieldfx.c, per-second counters
    u32 n_fxdefer, n_fxapplied, n_fxdropped;  // loop restarts queued / replayed / dropped (per second)
    u32 fx_qn, fx_n;                     // queue length, logic step count (queue stamps)
    u8 fx_deferring;                     // 1 during a paced logic step (fx_defer queues)
    void* fx_cur;                        // program of the step running now
    void* fx_q;                          // restart queue (game malloc)
#ifdef FFX60_FXDIAG
    void* fx_diag;                       // draw-op log tables (game malloc)
#endif
#endif
#ifdef FFX60_MAG025
    void* m25;                           // src/mag025.c state (game malloc)
#endif
#ifdef FFX60_UI
    void* ui;                            // src/ui.c state (game malloc)
#endif
#ifdef FFX60_SYNCHOLD
    u8 sh_on;                            // src/synchold.c: SyncData hold active
#endif
#ifdef FFX60_MAG030
    void* m30;                           // src/mag030.c state (game malloc)
#endif
#ifdef FFX60_PCROWS
    u32 n_w2s, n_m26, n_fxfree;          // src/pcrows.c, per second
#endif
#ifdef FFX60_MAG020
    u32 n_m20draw, n_m20run;             // src/mag020.c: family-X node walks draw-only / full, per second
#endif
#ifdef FFX60_MAGNODES
    u8* mn_base;                         // src/magnodes.c: recognised module base, its profile, new flag
    const void* mn_curp; s16 mn_prof; u16 mn_id;      // profile in use during a draw-only dispatch; module number for the log
    u8 mn_new;
    void* mn_sw;                         // node swaps of the extra rules (the wrappers look their game fn up there)
    u32 n_mndisp, n_mn[4], n_mnrec;      // per second: draw-only dispatches; driver-only / skipped / mover /
                                         // draw node held; PPP records held (MAG-016)
#endif
#ifdef FFX60_MAGMODS
    void* volatile mm_fn;                // src/magmods.c: last module start address, magic id, new flag
    volatile s32 mm_id;
    volatile u8 mm_new;
    volatile u8 mm_act;                  // particles.c: a PRX stepped a particle program this pass
    u8 mm_on;                            // a module is being timed
    s32 mm_tid;                          // its magic id
    u64 mm_t0, mm_tlast, mm_tmod;        // start / last PRX particle step / magic id changed (process time, us)
    u32 mm_ticks, mm_tlticks, mm_tmticks, mm_passes;   // non-draw passes since start / at those points; all passes
#endif
#ifdef FFX60_MAG028
    s32 m28_wanted;                     // src/mag028.c: last value the game's setter wrote
    volatile u8 m28_prx;                 // a magic PRX stepped a particle program (particles.c, any thread)
    u8 m28_dirty;                        // passes left in which a leftover 1 is reset
    u32 n_m28;
#endif
#ifdef FFX60_MAG018
    u8* m18_base[4];                     // src/mag018.c: family-E modules (base, table index), next slot, log
    s16 m18_ent[4], m18_log;
    u8 m18_next;
    u8* m18_st[4];                       // address of the module's frame stamp byte, 0 = unknown
    u32 n_m18c, n_m18p, n_m18k;         // per second: cache / pause flag resets, summon fix suspended
#endif
#ifdef FFX60_MAG027
    u8* m27_base;                        // src/mag027.c: module with event lists, table entry, saved flags (malloc)
    void* m27_sv;
    s16 m27_ent; u8 m27_log, m27_lx; u8* m27_gate;
    u16 m27_nsaved;
    u32 n_m27;
#endif
#ifdef FFX60_MAG032
    void* m32_buf; u8 m32_nodel, m32_bad; // src/mag025.c m32_walk: unit state saved around a replay
    u8 m32_hold, m32_logged;             // src/mag032.c: family-B update replay running (MAG-025 holds pass 0)
    u32 n_m32;
#endif
#ifdef FFX60_MAG031
    u8* m31_base;                        // src/mag031.c: magic_0705 base, log flag, counter held this pass
    u8 m31_log, m31_held;
    s32 m31_saved;
    u32 n_m31;
#endif
#ifdef FFX60_REMOTE
    void* rc;                            // src/remote.c state (game malloc)
    u8 lab_on;                           // src/lab.c: battle turns wait for `cast`
#endif
#ifdef FFX60_SAVESWAP
    u8* ss_tmp;                          // src/saveswap.c: staging buffer for /data/ffx_swap.bin (game malloc)
#endif
#ifdef FFX60_STORY
    void* cm;                            // src/story.c: Config menu rows and text (game malloc)
    volatile float k_sheet, k_blurdn, k_blurup;   // steps of per-pass fades: half on 60 fps passes (read by game code)
    u8 sm_rand, sm_seen;                 // random battle: 1 = started, 2 = running; last logged option bits
    u8 sm_ask, sm_pick, sm_snd, sm_id;   // New Game questions: step, answer under the cursor, soundtrack picked, last message
    u16 sm_room;
#endif
#ifdef FFX60_MESHFIX
    u32 n_mesh[2];                       // src/meshfix.c: zero-texture mesh creates skipped [draw-only, other] per second
    u8 mesh_seen[2];
#endif
#ifdef FFX60_MAPCLOCK
    u32 mk_last[2], mk_base[2], mk_acc[2];   // src/mapclock.c: source at last commit, clock at seed, half units
    u32 n_mkfc, n_mkvb;                  // getter calls per second
    u8 mk_init;
#endif
};
extern struct state g;
#ifdef FFX60_STORY
struct state2 {                          // src/god.c; g is full, this sits in the 0x40 bytes before it
    volatile u64 t_opt, t_skip;          // Options button: last press / last double press (pad thread, us)
    void* osd_t3;                        // third text line
    u32 n_godhit, n_godko, n_video;      // hits / KOs kept off the party, videos skipped
    volatile u8 x_god; u8 x_shown_god;   // invincible party
};
extern struct state2 g2;                 // 0x18f59bc0
_Static_assert(sizeof(struct state2) <= 0x40, "state2 must end before g");
#endif
_Static_assert(sizeof(struct state) <= 0x400, "state must fit the slack after the data segment");
#ifdef FFX60_FIELDFX
_Static_assert(sizeof(struct state) <= 0x3f8, "fieldfx skip byte lives at g + 0x3f8");
#endif
#ifdef FFX60_EXTRAS
extern volatile u8 game_btl_state;       // src/extras.c
static int spd_active(void);
static void xtra_report(void);
#endif
#ifdef FFX60_MAPCLOCK
static void mk_post(void);               // src/mapclock.c
extern volatile u32 game_frame_ctr;      // 0x18c2d170: global frame counter (every pass)
extern volatile u32 game_vb2;            // 0x132730c: +2 per pass
#endif
#ifdef FFX60_MAG025
static void m25_report(void);            // src/mag025.c
#endif
#ifdef FFX60_SYNCHOLD
static int sh_pre(int kind);             // src/synchold.c
#endif
#ifdef FFX60_STORY
static int cm_no60(void);                // src/story.c
static int cm_nokeys(void);
static void sm_roll(int area, int zone, float dist);
static void sm_tick(int kind);
static void god_tick(void);              // src/god.c
#else
#define cm_no60() 0
#define cm_nokeys() 0
#endif
#ifdef FFX60_MAG030
static void m30_report(void);            // src/mag030.c
#endif
#ifdef FFX60_PCROWS
static void pcr_report(void);            // src/pcrows.c
#endif
#ifdef FFX60_MAG020
static void m20_report(void);            // src/mag020.c
#endif
#ifdef FFX60_MAGNODES
static void mn_report(void);             // src/magnodes.c
#endif
#ifdef FFX60_MAG028
static void m28_pre(int kind);           // src/mag028.c
#endif
#ifdef FFX60_MAG018
static void m18_add(s32 id, u8* fn);     // src/mag018.c
static void m18_pre(int kind);
#ifdef FFX60_CAMDBG
static void m18_dbg(int kind);
#endif
static void m18_report(void);
static int m18_keep(void);
#endif
#ifdef FFX60_MAG027
__attribute__((noinline)) static void m27_add(s32 id, u8* fn);     // src/mag027.c (noinline: code stays in .cave2)
__attribute__((noinline)) static void m27_pre(int kind);
__attribute__((noinline)) static void m27_post(void);
__attribute__((noinline)) static void m27_report(void);
#endif
#ifdef FFX60_MAG032
__attribute__((noinline)) static void m32_replay(void);            // src/mag032.c (noinline: code stays in .cave2)
__attribute__((noinline)) static void m32_report(void);
#endif
#ifdef FFX60_MAG031
static void m31_add(s32 id, u8* fn);     // src/mag031.c
static void m31_pre(int kind);
static void m31_post(void);
static void m31_report(void);
#endif
#ifdef FFX60_MESHFIX
static void mesh_report(void);           // src/meshfix.c
#endif
#ifdef FFX60_MAGMODS
static void mm_report(int kind, u64 now); // src/magmods.c
#endif
#ifdef FFX60_REMOTE
__attribute__((noinline)) static void rc_poll(int sock);   // src/remote.c (noinline: keeps the code in .cave2)
__attribute__((noinline)) static void rc_reset_input(void);
__attribute__((noinline)) static void rc_pad(u32* data);
__attribute__((noinline)) static void rc_tick(void);
__attribute__((noinline)) static void rc_dpre(int kind);
__attribute__((noinline)) static void rc_dpost(void);
__attribute__((noinline)) static void rc_init(void);
#endif
#ifdef FFX60_UI
static void ui_pre(int kind);            // src/ui.c
static void ui_post(void);
static void ui_report(void);
#endif
#ifdef FFX60_MAGCLOCK
static void mc_pre(void);                // src/magclock.c
static void mc_post(void);
extern volatile u32 game_frame_ctr;      // 0x18c2d170: global frame counter (every pass)
extern volatile s32 mc_counter;          // g + 0x3fc (src/ffx60.ld): tick-rate counter for magic modules
_Static_assert(sizeof(struct state) <= 0x3fc, "magclock counter lives at g + 0x3fc");
#endif

// ---- logging (game thread only)
#ifdef FFX60_RELEASE                    // release build: no log. The arguments still run (two of them set the flip rate).
__attribute__((format(printf, 1, 2), always_inline)) static inline void logf(const char* fmt, ...) { (void)fmt; }
#else
static u32 fmt_u(char* p, u64 v, int width) {
    char t[24]; int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    int pad = width > n ? width - n : 0, k = 0;
    for (; k < pad; k++) p[k] = ' ';
    while (n) p[k++] = t[--n];
    return (u32)k;
}

__attribute__((format(printf, 1, 2)))
static void logf(const char* fmt, ...) {
    if (!g.ring) return;
    char buf[320];
    u64 ms = (sceKernelGetProcessTime() - g.t0) / 1000;
    u32 n = fmt_u(buf, ms / 1000, 6);
    buf[n++] = '.';
    u32 frac = (u32)(ms % 1000);
    buf[n++] = (char)('0' + frac / 100); buf[n++] = (char)('0' + frac / 10 % 10); buf[n++] = (char)('0' + frac % 10);
    buf[n++] = ' ';
    va_list ap; va_start(ap, fmt);
    int m = vsnprintf(buf + n, sizeof buf - n - 1, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    if (m > (int)(sizeof buf - n - 2)) m = (int)(sizeof buf - n - 2);
    n += (u32)m;
    buf[n++] = '\n';
    u64 h = g.head;
    for (u32 i = 0; i < n; i++) g.ring[(h + i) % RING] = buf[i];
    __asm__ volatile("" ::: "memory");
    g.head = h + n;
}

#endif

#ifndef FFX60_RELEASE
// ---- log thread: ring -> file and TCP
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)   // cold code: size over speed
static int net_connect(void) {
    int s = sceNetSocket("ffx60log", 2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 0);
    if (s < 0) { g.net_err = s; return -1; }
    int one = 1;
    sceNetSetsockopt(s, 0xffff /*SOL_SOCKET*/, 0x800 /*SO_NOSIGPIPE*/, &one, 4);
    struct { u8 len, family; u16 port; u32 addr; u8 zero[8]; } sa = { 16, 2, sceNetHtons(LOG_PORT), 0, {0} };
    if (sceNetInetPton(2, HOST, &sa.addr) <= 0) { g.net_err = -2; sceNetSocketClose(s); return -1; }
    int r = sceNetConnect(s, &sa, 16);
    if (r < 0) { g.net_err = r; sceNetSocketClose(s); return -1; }
    return s;
}

// Sends ring bytes [*cur, head) to one sink; a sink that falls more than RING behind skips ahead (lossy).
static int drain(u64* cur, int (*sink)(const char*, u32)) {
    u64 h = g.head;
    if (h - *cur > RING) { g.dropped += h - *cur - RING; *cur = h - RING; }
    while (*cur < h) {
        u32 off = (u32)(*cur % RING), n = (u32)(h - *cur);
        if (n > RING - off) n = RING - off;
        if (sink(g.ring + off, n) < 0) return -1;
        *cur += n;
    }
    return 0;
}
static int sink_file(const char* p, u32 n) { return sceKernelWrite(g.fd, p, n) < 0 ? -1 : 0; }
static int sink_net(const char* p, u32 n) {
    while (n) {
        int r = sceNetSend(g.sock, p, n, 0x20000 /*MSG_NOSIGNAL*/);
        if (r <= 0) { g.net_err = r; return -1; }
        p += r; n -= (u32)r;
    }
    return 0;
}

static void* log_thread(void* arg) {
    (void)arg;
    int fd = sceKernelOpen(LOG_FILE, 0x1 | 0x200 | 0x400 /*O_WRONLY|O_CREAT|O_TRUNC*/, 0666);
    if (fd < 0) g.file_err = fd; else g.fd = fd;
    // The "send log to PC" option is a separate patch entry that etaHEN may apply after the main patch has started
    // the runtime, so look for the address on every round, not only at start.
    int net = 0;
    u32 retry = 0;
    for (;;) {
        if (g.fd >= 0 && drain(&g.cur_file, sink_file) < 0) { g.file_err = -3; g.fd = -1; }
        if (!net && cfg_host[0] != 0) { net = 1; sceNetInit(); }
        if (net) {
            if (g.sock < 0 && retry == 0) {
                int s = net_connect();
                if (s >= 0) {
                    g.sock = s; g.net_state = 1; g.net_seen++;
#ifdef FFX60_REMOTE
                    rc_reset_input();
#endif
                }
                else { g.net_state = 2; retry = 30; }            // 3 s
            } else if (retry) retry--;
            if (g.sock >= 0 && drain(&g.cur_net, sink_net) < 0) {
                sceNetSocketClose(g.sock); g.sock = -1; g.net_state = 3; retry = 30;
            }
#ifdef FFX60_REMOTE
            if (g.sock >= 0) rc_poll(g.sock);
#endif
        }
#ifdef FFX60_REMOTE
        sceKernelUsleep(g.sock >= 0 ? 20000 : 100000);   // commands answered within ~20 ms
#else
        sceKernelUsleep(100000);
#endif
    }
    return 0;
}
#pragma clang attribute pop
#endif

// ---- camera smoothing (port of PC SMOOTH-001; analysis/ffx_ps4_map.md "Camera")
// The view is built once per logic tick. On a logic pass the finalize hook draws the view halfway between the
// previous tick and the one the game just built (t = 0.5); a draw-only pass draws tick k as built. The game's own
// view is put back (and re-committed) at the start of the next pass, so logic only ever sees game state.
// Matrices are row-vector 4x4 (translation in row 3), as on PC. nlerp == slerp at t = 0.5, so no trig is needed.
#define CUT_DIST 500.0f
static float fabsf_(float x) { return x < 0 ? -x : x; }
static float sqrtf_(float x) { float r; __asm__("vsqrtss %1, %1, %0" : "=x"(r) : "x"(x)); return r; }
static int finite_(float x) { return x == x && x - x == 0.0f; }
static float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static int is_affine(const float* m) {
    for (int i = 0; i < 16; i++) if (!finite_(m[i])) return 0;
    return fabsf_(m[3]) < 1e-4f && fabsf_(m[7]) < 1e-4f && fabsf_(m[11]) < 1e-4f && fabsf_(m[15] - 1.0f) < 1e-4f;
}
static float det3(const float* m) {
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
}
static int affine_inverse(const float* m, float* out) {
    if (!is_affine(m)) return 0;
    float d = det3(m);
    if (!(fabsf_(d) > 1e-12f)) return 0;
    float id = 1.0f / d, o[16];
    o[0] = (m[5] * m[10] - m[6] * m[9]) * id;  o[1] = (m[2] * m[9] - m[1] * m[10]) * id; o[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    o[4] = (m[6] * m[8] - m[4] * m[10]) * id;  o[5] = (m[0] * m[10] - m[2] * m[8]) * id; o[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    o[8] = (m[4] * m[9] - m[5] * m[8]) * id;   o[9] = (m[1] * m[8] - m[0] * m[9]) * id;  o[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    o[3] = o[7] = o[11] = 0.0f; o[15] = 1.0f;
    for (int c = 0; c < 3; c++) o[12 + c] = -(m[12] * o[c] + m[13] * o[4 + c] + m[14] * o[8 + c]);
    for (int i = 0; i < 16; i++) { if (!finite_(o[i])) return 0; out[i] = o[i]; }
    return 1;
}
static void mat_to_quat(const float* R, float* q) {
    float tr = R[0] + R[4] + R[8];
    if (tr > 0.0f) {
        float s = sqrtf_(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * s; q[0] = (R[7] - R[5]) / s; q[1] = (R[2] - R[6]) / s; q[2] = (R[3] - R[1]) / s;
    } else if (R[0] > R[4] && R[0] > R[8]) {
        float s = sqrtf_(1.0f + R[0] - R[4] - R[8]) * 2.0f;
        q[3] = (R[7] - R[5]) / s; q[0] = 0.25f * s; q[1] = (R[1] + R[3]) / s; q[2] = (R[2] + R[6]) / s;
    } else if (R[4] > R[8]) {
        float s = sqrtf_(1.0f + R[4] - R[0] - R[8]) * 2.0f;
        q[3] = (R[2] - R[6]) / s; q[0] = (R[1] + R[3]) / s; q[1] = 0.25f * s; q[2] = (R[5] + R[7]) / s;
    } else {
        float s = sqrtf_(1.0f + R[8] - R[0] - R[4]) * 2.0f;
        q[3] = (R[3] - R[1]) / s; q[0] = (R[2] + R[6]) / s; q[1] = (R[5] + R[7]) / s; q[2] = 0.25f * s;
    }
    float n = sqrtf_(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) q[i] /= n;
}
static void quat_to_mat(const float* q, float* R) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    R[0] = 1 - 2 * (y * y + z * z); R[1] = 2 * (x * y - z * w);     R[2] = 2 * (x * z + y * w);
    R[3] = 2 * (x * y + z * w);     R[4] = 1 - 2 * (x * x + z * z); R[5] = 2 * (y * z - x * w);
    R[6] = 2 * (x * z - y * w);     R[7] = 2 * (y * z + x * w);     R[8] = 1 - 2 * (x * x + y * y);
}
// Row-normalised rotation of a 4x4 (mirrored basis flipped to a proper rotation) and its quaternion.
static int basis_quat(const float* m, float* q, float* len, int* mirrored) {
    float R[9];
    for (int r = 0; r < 3; r++) {
        len[r] = sqrtf_(dot3(m + r * 4, m + r * 4));
        if (!(len[r] > 1e-6f)) return 0;
        for (int c = 0; c < 3; c++) R[r * 3 + c] = m[r * 4 + c] / len[r];
    }
    *mirrored = det3(m) < 0.0f;
    if (*mirrored) for (int c = 0; c < 3; c++) R[6 + c] = -R[6 + c];
    mat_to_quat(R, q);
    return 1;
}
// a..b at t: translation lerp, rotation nlerp, row lengths lerp. 0 (out untouched) on a cut: translation step
// > cut_dist, turn > 60 degrees, handedness change, or not affine.
static int interp(const float* a, const float* b, float t, float* out) {
    if (!is_affine(a) || !is_affine(b)) return 0;
    float d[3] = { b[12] - a[12], b[13] - a[13], b[14] - a[14] };
    if (dot3(d, d) > CUT_DIST * CUT_DIST) return 0;
    float o[16];
    int same3 = 1;
    for (int i = 0; i < 12; i++) if (a[i] != b[i]) { same3 = 0; break; }
    if (same3) {
        for (int i = 0; i < 16; i++) o[i] = b[i];
    } else {
        float qa[4], qb[4], la[3], lb[3]; int ma, mb;
        if (!basis_quat(a, qa, la, &ma) || !basis_quat(b, qb, lb, &mb) || ma != mb) return 0;
        float c = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
        if (c < 0.0f) { c = -c; for (int i = 0; i < 4; i++) qb[i] = -qb[i]; }
        if (c < 0.8660254f) return 0;
        float q[4], n = 0.0f;
        for (int i = 0; i < 4; i++) { q[i] = (1.0f - t) * qa[i] + t * qb[i]; n += q[i] * q[i]; }
        n = sqrtf_(n);
        if (!(n > 1e-6f)) return 0;
        for (int i = 0; i < 4; i++) q[i] /= n;
        float R[9];
        quat_to_mat(q, R);
        if (ma) for (int k = 0; k < 3; k++) R[6 + k] = -R[6 + k];
        for (int r = 0; r < 3; r++) {
            float l = la[r] + t * (lb[r] - la[r]);
            for (int k = 0; k < 3; k++) o[r * 4 + k] = R[r * 3 + k] * l;
            o[r * 4 + 3] = b[r * 4 + 3];
        }
        o[15] = b[15];
    }
    for (int k = 0; k < 3; k++) o[12 + k] = a[12 + k] + t * d[k];
    for (int i = 0; i < 16; i++) { if (!finite_(o[i])) return 0; out[i] = o[i]; }
    return 1;
}
static int interp_view(const float* a, const float* b, float t, float* out) {
    float ia[16], ib[16], io[16];
    return affine_inverse(a, ia) && affine_inverse(b, ib) && interp(ia, ib, t, io) && affine_inverse(io, out);
}
// Eye distance and turn (degrees, small-angle estimate 2*sin(half angle)) between two views.
static int view_step(const float* a, const float* b, float* dist, float* deg) {
    float ia[16], ib[16], qa[4], qb[4], la[3], lb[3]; int ma, mb;
    if (!affine_inverse(a, ia) || !affine_inverse(b, ib)) return 0;
    float d[3] = { ib[12] - ia[12], ib[13] - ia[13], ib[14] - ia[14] };
    *dist = sqrtf_(dot3(d, d));
    if (!basis_quat(ia, qa, la, &ma) || !basis_quat(ib, qb, lb, &mb)) return 0;
    if (ma != mb) { *deg = 180.0f; return 1; }
    float c = fabsf_(qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3]);
    if (c > 1.0f) c = 1.0f;
    *deg = 2.0f * sqrtf_(1.0f - c * c) * 57.29578f;
    return 1;
}

// game camera (PC equivalents in the map)
int  cam_finalize(int vp);               // viewport finalize, 0x2bb7c0 (PC 0x7BC110)
void cam_commit(float* view);            // view commit, 0x10f480 (PC 0x639860); returns at once on skip-render
void cam_fovcommit(int vp);              // MsCommitCameraFovAspect 0x2bb560: FOV/aspect from the block, then commit
extern float game_view[16];              // 0x18a15b40 (PC 0x02311440)
extern volatile u32 game_cam_src2;       // != 0: look-at camera (PC src2)
extern volatile u32 game_cam_src3;       // != 0: field map camera (PC src3)
extern u8 game_cam_blocks[];             // 3 x 0x1c0, FOV fields +0x10/+0x14/+0x1c
static const int k_fovoff[3] = { 0x10, 0x14, 0x1c };

// config: the "camera smoothing off" patch writes 1 here (A/B checks)
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nosmooth = 0;

struct camhist {
    float prev[16], pend[16], last[16];
    float prevfov[3], pendfov[3], lastfov[3];
    float step_d, step_a;
    s32 tag, pend_tag;
    u8 valid, has_pend, last_valid, pend_cut, prev_cut, step_valid;
};
struct cam {
    struct camhist h[3];
    float orig[16], out[16];
    u8 written, committed;
    s32 kind;
    u32 interp, cut, jump, fov, fovcut, skip;   // per-second counters
#ifdef FFX60_CAMDBG
    float dv[2][16]; s32 dk[2]; float dsum[2][3]; u32 dn[2], mvn;   // vp 0 view per pass: [into logic / into draw]
#endif
};

static int src_tag(void) { return game_cam_src3 ? 3 : (game_cam_src2 ? 2 : 1); }
static float* fovp(int vp, int i) { return (float*)(game_cam_blocks + vp * 0x1c0 + k_fovoff[i]); }

static void write_view(struct cam* c, const float* out, int tag) {
    memcpy(c->orig, game_view, 64);
    memcpy(c->out, out, 64);
    memcpy(game_view, out, 64);
    c->written = 1;
    if (tag == 3 || tag == 1) { cam_commit(game_view); c->committed = 1; }
}

static int draw_between(struct cam* c, int vp, int tag, const float* a, const float* b,
                        const float* fa, const float* fb, float t) {
    int fov_mid = 0;
    float mid[3], cur[3];
    if (tag == 1) {
        for (int i = 0; i < 3; i++) {
            cur[i] = *fovp(vp, i);
            float x = fa[i], y = fb[i], m = fabsf_(x) > fabsf_(y) ? fabsf_(x) : fabsf_(y);
            if (m > 0 && fabsf_(x - y) > 0.25f * m) { c->fovcut++; return 0; }
            mid[i] = x + t * (y - x);
            if (x != y) fov_mid = 1;
        }
    }
    float out[16];
    if (!interp_view(a, b, t, out)) { c->cut++; return 0; }
    if (fov_mid) {
        for (int i = 0; i < 3; i++) *fovp(vp, i) = mid[i];
        cam_fovcommit(vp);                       // commits the game view; write_view commits ours after
        for (int i = 0; i < 3; i++) *fovp(vp, i) = cur[i];
        c->fov++;
    }
    if (memcmp(out, game_view, 64) == 0) return 1;
    write_view(c, out, tag);
    c->interp++;
    return 1;
}

static void cam_on_call(struct cam* c, int vp) {
    struct camhist* h = &c->h[vp];
    int tag = src_tag();
    // 60 fps: the logic pass draws t = 0.5, the draw-only pass draws tick k; a catch-up pass only records.
    if (c->kind != K_LOGIC && c->kind != K_CATCHUP) return;
    int ours = c->written && memcmp(game_view, c->out, 64) == 0;
    memcpy(h->pend, ours ? c->orig : game_view, 64);      // history keeps the game's matrix, never ours
    h->pend_tag = tag;
    h->has_pend = 1;
    for (int i = 0; i < 3; i++) h->pendfov[i] = *fovp(vp, i);
    if (cfg_nosmooth || ours || c->kind != K_LOGIC) return;
    if (tag == 1 && vp == 1) return;                      // special commit paths (0x10f890 / 0x10fe60)
    if (!h->valid || h->tag != tag) { c->skip++; return; }
    h->pend_cut = 1;
    float sd, sa;
    if (h->step_valid && view_step(h->prev, game_view, &sd, &sa) &&
        ((sd > 20.0f && sd > 4.0f * h->step_d) || (sa > 10.0f && sa > 4.0f * h->step_a))) {
        if (++c->jump <= 20) logf("cam: jump cut vp %d src %d: %d units %d deg (previous tick %d units %d deg)",
                                  vp, tag, (int)sd, (int)sa, (int)h->step_d, (int)h->step_a);
        return;
    }
    if (draw_between(c, vp, tag, h->prev, game_view, h->prevfov, h->pendfov, 0.5f)) h->pend_cut = 0;
}

// Replaces the three viewport-finalize CALLs in Sg_MainLoop (0x345544, 0x3457ac, 0x3457cd).
int cam_finalize_hook(int vp) {
    int r = cam_finalize(vp);
    struct cam* c = g.cam;
    if (r != 0 || vp < 0 || vp > 2 || !c) return r;
    cam_on_call(c, vp);
#ifdef FFX60_CAMDBG
    c->dk[1]++;
#endif
#ifdef FFX60_CAMTRACE
    // debug (Ixion double image): how far the committed vp-0 view moves from the previous pass (d1) and from two
    // passes back (d2), summed by the kind of the pass that ends here. Zigzag between two views: d1 big, d2 small.
    if (vp == 0 && (c->kind == K_LOGIC || c->kind == K_DRAW)) {
        const float* v = c->written ? c->out : game_view;
        int k = c->kind == K_DRAW;
        float d1 = 0, d2 = 0, r1 = 0;
        for (int i = 12; i < 15; i++) { d1 += fabsf_(v[i] - c->dv[0][i]); d2 += fabsf_(v[i] - c->dv[1][i]); }
        for (int i = 0; i < 11; i++) r1 += fabsf_(v[i] - c->dv[0][i]);
        c->dsum[k][0] += d1; c->dsum[k][1] += d2; c->dsum[k][2] += r1; c->dn[k]++;
        if ((d1 > 0.3f || r1 > 0.01f) && c->dk[0] < 24)
            { c->dk[0]++; logf("cv %c %d %d %d r %d", k ? 'D' : 'L', (int)(10 * v[12]), (int)(10 * v[13]), (int)(10 * v[14]), (int)(1000 * r1)); }
        memcpy(c->dv[1], c->dv[0], 64); memcpy(c->dv[0], v, 64);
    }
#endif
    return r;
}

#ifdef FFX60_CAMDBG
// magic service +0x16a0 (stock 0x2b7790: copy game_view to dst): which view a magic module takes, per pass kind
void mv_view(float* dst) {
    struct cam* c = g.cam;
    memcpy(dst, game_view, 64);
    if (!c || c->mvn >= 40) return;
    c->mvn++;
    logf("mv %c fin %d ours %d view %d %d %d", c->kind == K_DRAW ? 'D' : c->kind == K_LOGIC ? 'L' : 'O', c->dk[1],
         c->written && memcmp(game_view, c->out, 64) == 0, (int)(10 * game_view[12]), (int)(10 * game_view[13]), (int)(10 * game_view[14]));
}
#endif

static void cam_pre(int kind) {
    struct cam* c = g.cam;
    if (!c) return;
    if (c->written) {                     // put the game's view back before anything reads it
        if (memcmp(game_view, c->out, 64) == 0) {
            memcpy(game_view, c->orig, 64);
            if (c->committed) cam_commit(game_view);
        }
        c->written = c->committed = 0;
    }
    c->kind = kind;
#ifdef FFX60_CAMDBG
    c->dk[1] = 0;                         // finalize calls so far in this pass
#endif
    for (int i = 0; i < 3; i++) {
        c->h[i].has_pend = 0;
        c->h[i].pend_cut = 0;
        if (kind == K_STOCK) c->h[i].valid = c->h[i].last_valid = 0;
    }
}

static void cam_post(void) {
    struct cam* c = g.cam;
    if (!c || (c->kind != K_LOGIC && c->kind != K_CATCHUP)) return;
    for (int i = 0; i < 3; i++) {
        struct camhist* h = &c->h[i];
        if (!h->has_pend) { h->valid = h->last_valid = h->step_valid = 0; continue; }
        h->step_valid = h->valid && h->tag == h->pend_tag && !h->pend_cut &&
                        view_step(h->prev, h->pend, &h->step_d, &h->step_a);
        memcpy(h->last, h->prev, 64);
        memcpy(h->lastfov, h->prevfov, sizeof h->lastfov);
        h->last_valid = h->valid;
        h->prev_cut = h->pend_cut;
        memcpy(h->prev, h->pend, 64);
        memcpy(h->prevfov, h->pendfov, sizeof h->prevfov);
        h->tag = h->pend_tag;
        h->valid = 1;
    }
}

// ---- character smoothing (port of PC SMOOTH-002, actor roots; analysis/ffx_ps4_map.md "Actors")
// Ch_DrawMain draws every actor from its root matrix (actor + 0x210), rebuilt once per logic tick. A logic pass
// draws each root halfway between the last two ticks; a draw-only pass draws tick k (a root moved outside a tick is
// pinned back to it: PC RENDERHOLD). Written roots are put back at the start of the next pass (act_pre), so logic
// never sees them. History is recorded from the game's own roots once per logic pass, before anything is written.
void act_drawmain(void);                 // Ch_DrawMain 0x32fe00 (PC 0x82ED50)
extern u8* volatile game_actors;         // actor array, stride 0x970 (PC 0x023C44E4, stride 0x880)
extern volatile s32 game_actor_count;    // (PC 0x023C44E0)
#define A_MAX    512
#define A_STRIDE 0x970
#define A_ROOT   0x210                   // PC 0x1D0
#define WARP_MIN 30.0f                   // PC SMOOTH-002-WARP: a step > 30 units and > 3x the previous one is a warp
#define WARP_RATIO 3.0f
__attribute__((section(".cfg"), used)) const volatile u8 cfg_noactors = 0;   // "character smoothing off" option

struct ahist { float m[2][16]; float step[2]; u16 id; u8 n, ns; };   // m[0] tick k-1, m[1] tick k
struct act {
    struct ahist h[A_MAX];
    float orig[A_MAX][16], out[A_MAX][16];
    u16 widx[A_MAX];
    u8* hist_base;                        // actor array the history belongs to
    u8* w_base; s32 w_n;
    s32 kind; u8 applied, recorded;
    u32 interp, cut, warp, hold, skip_hist, skip_moved, draws;   // per-second counters
    u32 warp_lines, hold_lines;
};

static float tdist(const float* a, const float* b) {
    float d[3] = { a[12] - b[12], a[13] - b[13], a[14] - b[14] };
    return sqrtf_(dot3(d, d));
}

static void act_record(struct act* s) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0) { s->hist_base = 0; return; }
    if (n > A_MAX) n = A_MAX;
    if (base != s->hist_base) { for (int i = 0; i < A_MAX; i++) s->h[i].n = 0; s->hist_base = base; }
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        struct ahist* h = &s->h[i];
        u16 id = *(u16*)a;
        if (a[2] == 0) { h->n = 0; continue; }
        if (h->n && h->id != id) h->n = 0;
        if (!h->n) h->ns = 0;
        memcpy(h->m[0], h->m[1], 64);
        memcpy(h->m[1], a + A_ROOT, 64);
        if (h->n) { h->step[0] = h->step[1]; h->step[1] = tdist(h->m[0], h->m[1]); if (h->ns < 2) h->ns++; }
        h->id = id;
        if (h->n < 2) h->n++;
    }
    for (int i = n; i < A_MAX; i++) s->h[i].n = 0;
}

static void act_write(struct act* s, int i, float* root, const float* out) {
    int w = s->w_n++;
    s->widx[w] = (u16)i;
    memcpy(s->orig[w], root, 64);
    memcpy(s->out[w], out, 64);
    memcpy(root, out, 64);
}

static int is_warp(const struct ahist* h) {
    float cur = h->step[1], prev = h->ns >= 2 ? h->step[0] : 0.0f;
    return cur > WARP_MIN && cur > WARP_RATIO * prev;
}

// logic: 1 = draw at t = 0.5 (logic pass), 0 = draw tick k (draw-only pass)
static void act_apply(struct act* s, int logic) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0 || base != s->hist_base) return;
    if (n > A_MAX) n = A_MAX;
    s->w_base = base; s->w_n = 0;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        if (a[2] == 0) continue;
        struct ahist* h = &s->h[i];
        if (h->n < (logic ? 2 : 1) || h->id != *(u16*)a) { s->skip_hist++; continue; }
        float* root = (float*)(a + A_ROOT);
        int moved = memcmp(root, h->m[1], 64) != 0;
        if (!logic) {                                   // draw-only: pin a root moved outside a tick back to tick k
            if (!moved) continue;
            if (s->hold_lines < 20) {
                s->hold_lines++;
                logf("act: slot %d id %#x moved on a draw-only pass, drawn at tick k", i, h->id);
            }
            act_write(s, i, root, h->m[1]);
            s->hold++;
            continue;
        }
        if (moved) { s->skip_moved++; continue; }
        if (is_warp(h)) {
            s->warp++;
            if (s->warp_lines < 30) {
                s->warp_lines++;
                logf("act: warp, no blend: slot %d id %#x step %d (previous %d) pos (%d, %d, %d)", i, h->id,
                     (int)h->step[1], h->ns >= 2 ? (int)h->step[0] : -1, (int)root[12], (int)root[13], (int)root[14]);
            }
            continue;
        }
        float out[16];
        if (!interp(h->m[0], h->m[1], 0.5f, out)) { s->cut++; continue; }
        if (memcmp(out, root, 64) == 0) continue;
        act_write(s, i, root, out);
        s->interp++;
    }
}

// PC SMOOTH-002-SCRUB: Ch_DrawMain reads stack it never wrote; this hook runs it one frame deeper than stock, so
// zero the stack below us first and every pass reads the same leftovers (on PC: save-sphere ring flicker).
__attribute__((noinline)) static void scrub_stack(void) {
    volatile u32 buf[0x1000];
    for (int i = 0; i < 0x1000; i++) buf[i] = 0;
}

// Replaces both Ch_DrawMain CALLs in Sg_MainLoop (0x3456b2, 0x345785).
void act_draw_hook(void) {
    struct act* s = g.act;
    if (s && !s->applied) {
        s->applied = 1;
        if (s->kind == K_LOGIC || s->kind == K_CATCHUP) {
            act_record(s);
            s->recorded = 1;
            if (s->kind == K_LOGIC && !cfg_noactors) act_apply(s, 1);
        } else if (s->kind == K_DRAW && !cfg_noactors) act_apply(s, 0);
    }
    if (s) s->draws++;
    scrub_stack();
    act_drawmain();
}

static void act_pre(int kind) {
    struct act* s = g.act;
    if (!s) return;
    if (s->w_n && game_actors == s->w_base) {
        s32 n = game_actor_count;
        for (int w = 0; w < s->w_n; w++) {
            int i = s->widx[w];
            if (i >= n) continue;
            float* root = (float*)(s->w_base + (u64)i * A_STRIDE + A_ROOT);
            if (memcmp(root, s->out[w], 64) == 0) memcpy(root, s->orig[w], 64);
        }
    }
    s->w_n = 0;
    s->kind = kind;
    s->applied = s->recorded = 0;
    if (kind == K_STOCK) s->hist_base = 0;   // history restarts after 60 Hz stretches
}

static void act_post(void) {
    struct act* s = g.act;
    if (s && (s->kind == K_LOGIC || s->kind == K_CATCHUP) && !s->recorded) act_record(s);
}

// ---- limbs (milestone 3c, PC SMOOTH-003 core). With SMOOTH-002 the root moves at 60 fps but the pose steps at
// 30 Hz. The engine has a half-rate motion switch (Ch_StepMotion halves its step while it is set): logic passes
// take half a step, and the draw-only pass takes the other half (render-only walk, mirrors Ch_UpdateAllActors) and
// rebuilds those skeletons. A half step the draw-only pass does not take is paid, clock only, at the next logic
// step (the debt). Ch_SeqFrame (script VM) and Ch_MotevDispatch (motion events) must not run on the extra step.
// State the skeleton jobs ease per call (hold regions) is saved before the walk and put back at the next pass.
// Not ported (yet): SLERP / KEYHOLD / FORMMATCH / SANITY / ENDEXTRAP pose nets, CLOTHHOLD, diagnostics.
void lim_step(u8* a, int full);          // Ch_StepMotion 0x3264a0 (PC 0x838C..; call 0x32b8f2)
void lim_seq(u8* a);                     // Ch_SeqFrame 0x339290 (call 0x326579)
void lim_motev(u8* a);                   // Ch_MotevDispatch 0x32aa00 (calls 0x32cddd, 0x32ce7d)
void lim_noskel(void);                   // Ch_NoSkelPass 0x32cc60 (call 0x345440)
void lim_sync(void);                     // skeleton job sync 0x5e7af0
void lim_dispatch(u8* start, int mode, int span);   // skeleton job batch 0x5e79b0 (job fn 0x32cab0)
extern volatile s32 game_half;           // half-rate motion switch 0x1320c10
extern volatile s8  game_freeze;         // actor freeze byte 0x1327750 (getter 0x342f40)
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nolimbs = 0;   // "limb smoothing off" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nonets = 0;    // "limb pose fixes off" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nocloth = 0;   // "cloth hold off" option

// PS4 actor offsets (PC + shift): flags u64 +0x1b0 (PC +0x194), parent +0x1b8 (0x19C), skeleton header +0x1f0
// (0x1C0), dirty +0x968 (0x878), visibility pair +0x19c/+0x19d (0x180/0x181), motion clock block PC +0xC0.
#define L_FLAGS  0x1b0
#define L_PARENT 0x1b8
#define L_HDR    0x1f0
#define L_DIRTY  0x968
#define L_SEQ    0x7d0                   // u64 motion sequence (PC 0x714)
#define L_START  0x7d8
#define L_END    0x7dc
#define L_LEN    0x7e0
#define L_LOOPS  0x7e4                   // s16
#define L_CLOCK  0x800                   // 24.8 fixed (PC 0x740)
struct lreg { u16 off, len; };
// Hold regions (PC COMMON {0x15C,4},{0x510,0x1C4}; FACE {0x418,8},{0x4BC,4},{0x4D0,4},{0x4DC,8}), PS4 from the
// writes of the job's sub-functions 0x3291f0 / 0x329f90 (skeleton) and 0x32c1a0 / 0x32bac0 (face, blink).
static const struct lreg k_common[] = { { 0x178, 4 }, { 0x580, 0x1d0 } };
static const struct lreg k_face[] = { { 0x48c, 8 }, { 0x530, 4 }, { 0x544, 4 }, { 0x550, 8 }, { 0x568, 8 } };
#define L_HOLD 0x200

struct lim {
    u8* debt_base;
    u8 debt[A_MAX], walked[A_MAX], held[A_MAX];
    u16 debt_id[A_MAX];
    u8* hold_base; s32 hold_n;
    s32 kind; u8 in_step, walked_any, first;
    u32 walks, stepped, pays, batches, gseq, gmotev, wrap, clamp, ghold, loopend, stock;   // per-second counters
    struct pnet* pn;                     // pose nets (3c polish, game malloc)
    u8 hold[A_MAX][L_HOLD];
};
struct pnet;
static void rec_angles(struct pnet* P, int i, const u8* a);

static int lim_slot(const u8* a, u8* base, s32 n) {
    if (!base || a < base) return -1;
    u64 d = (u64)(a - base);
    if (d % A_STRIDE) return -1;
    u64 i = d / A_STRIDE;
    return (i < (u64)n && i < A_MAX) ? (int)i : -1;
}

static void hold_save(struct lim* L, int i, u8* a, int face) {
    u8* p = L->hold[i];
    for (u32 r = 0; r < sizeof k_common / sizeof *k_common; r++) { memcpy(p, a + k_common[r].off, k_common[r].len); p += k_common[r].len; }
    if (face) for (u32 r = 0; r < sizeof k_face / sizeof *k_face; r++) { memcpy(p, a + k_face[r].off, k_face[r].len); p += k_face[r].len; }
    L->held[i] = face ? 2 : 1;
}

static void hold_restore(struct lim* L) {
    if (!L->hold_base) return;
    if (game_actors == L->hold_base) {
        s32 n = game_actor_count;
        if (n > L->hold_n) n = L->hold_n;
        for (int i = 0; i < n; i++) {
            if (!L->held[i]) continue;
            u8* a = L->hold_base + (u64)i * A_STRIDE;
            u8* p = L->hold[i];
            for (u32 r = 0; r < sizeof k_common / sizeof *k_common; r++) { memcpy(a + k_common[r].off, p, k_common[r].len); p += k_common[r].len; }
            if (L->held[i] == 2) for (u32 r = 0; r < sizeof k_face / sizeof *k_face; r++) { memcpy(a + k_face[r].off, p, k_face[r].len); p += k_face[r].len; }
        }
    }
    memset(L->held, 0, sizeof L->held);
    L->hold_base = 0;
}

static void lim_call_step(struct lim* L, u8* a, int full) {
    L->in_step = 1;
    lim_step(a, full);
    L->in_step = 0;
}

// PC SMOOTH-003-SHORTLOOP: a looping motion of at most one frame is only sampled at whole frames at stock.
static int short_loop(const u8* a) {
    u64 fl = *(const u64*)(a + L_FLAGS);
    if ((fl & 0x40) || *(const u64*)(a + L_SEQ) == 0) return 0;
    return *(const s16*)(a + L_LOOPS) != 1 && *(const s32*)(a + L_LEN) <= 0x100;
}

// Replaces Ch_UpdateAllActors' CALL of Ch_StepMotion (0x32b8f2).
void lim_step_hook(u8* a, int full) {
    struct lim* L = (struct lim*)g.lim;
    if (!L || cfg_nolimbs) { lim_step(a, full); return; }
    u8* base = game_actors; s32 n = game_actor_count;
    if (base != L->debt_base) { memset(L->debt, 0, sizeof L->debt); L->debt_base = base; }
    int i = lim_slot(a, base, n);
    if (i >= 0 && L->debt[i]) {
        u8 owed = L->debt[i];
        L->debt[i] = 0;
        if (L->debt_id[i] == *(u16*)a) {                // pay the half steps no draw-only pass took: clock only
            s32 old = game_half;
            game_half = 1;
            for (u8 k = 0; k < owed; k++) lim_call_step(L, a, 0);
            game_half = old;
            L->pays++;
        }
    }
    if (game_half && short_loop(a)) {                   // whole stock step: no half step, no debt
        game_half = 0;
        lim_step(a, full);
        game_half = 1;
        L->stock++;
        if (full && L->pn && !cfg_nonets) rec_angles(L->pn, i, a);
        return;
    }
    lim_step(a, full);
    if (full && L->pn && !cfg_nonets) rec_angles(L->pn, i, a);
    if (i >= 0 && game_half) { L->debt[i] = 1; L->debt_id[i] = *(u16*)a; }
}

// Ch_StepMotion's CALL of Ch_SeqFrame (0x326579): not on our extra step.
void lim_seq_hook(u8* a) {
    struct lim* L = (struct lim*)g.lim;
    if (L && L->in_step) { L->gseq++; return; }
    lim_seq(a);
}

// Ch_NoSkelPass's CALLs of Ch_MotevDispatch: not for actors the walk stepped.
void lim_motev_hook(u8* a) {
    struct lim* L = (struct lim*)g.lim;
    if (L && L->walked_any) {
        int i = lim_slot(a, game_actors, game_actor_count);
        if (i >= 0 && L->walked[i]) { L->gmotev++; return; }
    }
    lim_motev(a);
}

// PC SMOOTH-003-LOOPGUARD: the clock the stock logic step would sample at for clock c (Ch_SeqFrame's loop-wrap
// arithmetic, read-only). kind: 0 unchanged, 1 wrapped, 2 clamped (play once), 3 no stock equivalent (hold).
static s32 guard_clock(const u8* a, s32 c, int* kind) {
    *kind = 0;
    s32 end = *(const s32*)(a + L_END), len = *(const s32*)(a + L_LEN);
    s16 loops = *(const s16*)(a + L_LOOPS);
    if (c < 0) { *kind = 1; return 0; }
    if (loops == 1) {
        s32 last = end & ~0xFF;
        if (c > last) { *kind = 2; return last; }
        return c;
    }
    if (c <= end) return c;
    if (len <= 0) {
        if (loops == 0 && len == 0) { *kind = 1; return *(const s32*)(a + L_START); }
        *kind = 3;
        return c;
    }
    int k = 64;
    while (c > end && k-- > 0) c -= len;
    if (c > end) { *kind = 3; return c; }
    *kind = 1;
    return c;
}

// ---- limb pose nets (3c polish): PC SMOOTH-003 SLERP, KEYHOLD, FORMMATCH, SANITY, ENDEXTRAP, CLOTHHOLD (mode 2).
// They repair the render-only half-frame pose where a per-channel Euler lerp gives a pose neither key has.
// PS4 layout (Ch_StepMotion's decoder 0x3255b0 and pose apply 0x3260b0 / 0x325950): pose entries at actor+0x808,
// 9 nodes of 0x40 each; decoder node list at +0x810 (next +0, type +9 with 0 = linear, key value s16 +0x2a, key prev
// +0x2c, out floats +0x30 / +0x34 in turns); pose entry -> bone table at +0x820 (count u16 +2, u16 entries +8);
// bones at +0x380, 0x180 each, rotation x/y/z radians at +0x100 and its target copy at +0x130.
#pragma clang section text=".cave2"   // test 9: pose nets live in the dead Gnm cave 0x62ffa0..0x63c760
#pragma clang attribute push(__attribute__((minsize, noinline)), apply_to = function)   // code cave is small
float sinf(float); float cosf(float); float acosf(float); float asinf(float); float atan2f(float, float);
void rot_x(float* dst, float* src, float ang);   // 0x5e7f60, the skeleton job's bone rotations (0x3297a6..)
void rot_y(float* dst, float* src, float ang);   // 0x5e81d0
void rot_z(float* dst, float* src, float ang);   // 0x5e8450
void cloth_attach(u8* a, int z);                 // 0x328c80 \  the cloth job 0x32fd90 (dispatched by Ch_DrawMain)
void cloth_sim(u8* a);                           // 0x335140  > runs these per actor
void cloth_deform(u8* a);                        // 0x32f560 /
#define P_POSE  0x808
#define P_NODES 0x810
#define P_MAP   0x820
#define P_BONES 0x380
#define P_SCLK  0x804                    // sample clock (PC 0x744)
#define P_BLEND 0x81a                    // s16 blend count (PC 0x752)
#define PE_STRIDE 0x240
#define N_SIZE  0x40
#define B_STRIDE 0x180
#define B_ANG   0x100
#define P_MAXB  1024                     // bones per actor for the pose nets (Bahamut has > 256)
#define R_MAXB  256                      // bones per actor for the tick records (SANITY, ENDEXTRAP)
#define R_N     64                       // tick records, shared by slot
#define TWO_PI  6.2831853f
#define PI_F    3.14159265f

struct prec { u16 id, owner; u8 n, cur; u32 stamp; s16 ang[2][R_MAXB * 3]; };   // turns * 65536; owner = slot + 1
struct pnet {
    float psave[P_MAXB][6];              // per pose entry: node +0x30 / +0x34 of channels 0..2 (tick k)
    float bsave[P_MAXB][6];              // per bone: angles +0x100.. and targets +0x130.. (tick k)
    u8 hold[P_MAXB], anim[P_MAXB * 3];
    u8 rec_of[A_MAX];                    // slot -> record + 1
    struct prec rec[R_N];
    u32 tick;
    float sgn[3];
    u8 slerp_ok, first_slerp, first_keyhold, first_form, first_endx, first_sanity, cloth_logged;
    u32 n_slerp, n_keyhold, n_form, n_sanity, n_endx;   // per second (game thread)
    volatile u32 n_cloth;                // per second (cloth job workers, atomic)
    volatile u32 n_cloth2;               // of those: actors the render-only walk did not step
};
static struct pnet* pnet_get(void) { struct lim* L = (struct lim*)g.lim; return L ? L->pn : 0; }

static float floorf_(float x) { float r; __asm__("vroundss $9, %1, %1, %0" : "=x"(r) : "x"(x)); return r; }
static float turn_diff(float x, float y) {      // |x - y| in turns, wrapped to [0, 0.5]
    float d = x - y;
    d -= (float)(s32)d;
    if (d > 0.5f) d -= 1.0f;
    if (d < -0.5f) d += 1.0f;
    return d < 0 ? -d : d;
}
static float* bang(u8* bones, int b, int c) { return (float*)(bones + (u64)b * B_STRIDE + B_ANG + c * 4); }

static int bone_count(const u8* a) {
    const u8* hdr = *(u8* const*)(a + L_HDR);
    if (!hdr) return 0;
    int n = *(const u16*)(hdr + 10);
    return n <= P_MAXB ? n : 0;
}

// Pose entry -> bone (PC FUN_00838f70; PS4 0x3260b0's loop): -1 = none.
static int bone_of(const u8* a, int c, int nb) {
    const u8* map = *(const u8* const*)(a + P_MAP);
    if (!map) return c < nb ? c : -1;
    if (c >= *(const u16*)(map + 2)) return -1;
    u16 v = *(const u16*)(map + 8 + 2 * c);
    return (v == 0xFFFF || v >= nb) ? -1 : (int)v;
}

static struct prec* rec_find(struct pnet* P, int i, u16 id) {
    if (i < 0 || i >= A_MAX || !P->rec_of[i]) return 0;
    struct prec* r = &P->rec[P->rec_of[i] - 1];
    return (r->owner == i + 1 && r->id == id && r->n >= 2) ? r : 0;
}

// After a logic step of slot i: tick k-1 <- tick k <- this pose (PC record_angles).
static void rec_angles(struct pnet* P, int i, const u8* a) {
    if (i < 0 || i >= A_MAX) return;
    int nb = bone_count(a);
    u8* bones = *(u8* const*)(a + P_BONES);
    u16 id = *(const u16*)a;
    struct prec* r = P->rec_of[i] ? &P->rec[P->rec_of[i] - 1] : 0;
    if (r && r->owner != i + 1) { r = 0; P->rec_of[i] = 0; }
    if (!nb || nb > R_MAXB || !bones) { if (r) r->n = 0; return; }
    if (!r) {                            // a free record, or one unused for 4+ logic ticks
        for (int k = 0; k < R_N && !r; k++)
            if (!P->rec[k].owner || P->rec[k].stamp + 4 < P->tick) r = &P->rec[k];
        if (!r) return;
        if (r->owner && P->rec_of[r->owner - 1] == (u8)(r - P->rec + 1)) P->rec_of[r->owner - 1] = 0;
        r->owner = (u16)(i + 1); r->id = id; r->n = 0;
        P->rec_of[i] = (u8)(r - P->rec + 1);
    }
    if (r->id != id) { r->id = id; r->n = 0; }
    r->stamp = P->tick;
    r->cur ^= 1;
    s16* o = r->ang[r->cur];
    for (int b = 0; b < nb; b++)
        for (int c = 0; c < 3; c++) o[b * 3 + c] = (s16)(s32)(*bang(bones, b, c) * (65536.0f / TWO_PI));
    if (r->n < 2) r->n++;
}

// Before the render-only step: save the tick-k node outputs and bone angles. Returns the bone count (0 = no checks).
static int pn_save(struct pnet* P, const u8* a) {
    int nb = bone_count(a);
    u8* pose = *(u8* const*)(a + P_POSE);
    u8* bones = *(u8* const*)(a + P_BONES);
    if (!nb || !pose || !bones) return 0;
    for (int b = 0; b < nb; b++) {
        for (int c = 0; c < 3; c++) {
            const u8* n = pose + (u64)b * PE_STRIDE + c * N_SIZE;
            P->psave[b][c * 2] = *(const float*)(n + 0x30);
            P->psave[b][c * 2 + 1] = *(const float*)(n + 0x34);
            P->bsave[b][c] = *bang(bones, b, c);
            P->bsave[b][3 + c] = *(bang(bones, b, c) + 12);
        }
    }
    return nb;
}

// PC SMOOTH-003-KEYHOLD: a bone whose two stream keys differ by more than 0x300/4096 turn on a rotation node (two
// Euler forms in neighbouring keys, gimbal) keeps tick k on all three channels. Stream cursors are not touched.
static void keyhold(struct pnet* P, u8* a, int nb) {
    if ((*(const u32*)(a + P_SCLK) & 0xFF) == 0) return;
    u8* pose = *(u8**)(a + P_POSE);
    u8* bones = *(u8**)(a + P_BONES);
    memset(P->hold, 0, (size_t)nb);
    int any = 0, guard = 0;
    for (u8* node = *(u8**)(a + P_NODES); node && guard < nb * 9; node = *(u8**)node, guard++) {
        if (node < pose || node >= pose + (u64)nb * PE_STRIDE || node[9] == 0) continue;
        int d = (int)(u16)(*(const s16*)(node + 0x2a) - *(const s16*)(node + 0x2c)) & 0xFFF;
        if (d > 0x800) d = 0x1000 - d;
        if (d <= 0x300) continue;
        P->hold[(node - pose) / PE_STRIDE] = 1;
        any = 1;
    }
    if (!any) return;
    for (int pe = 0; pe < nb; pe++) {
        if (!P->hold[pe]) continue;
        int bi = bone_of(a, pe, nb);
        for (int c = 0; c < 3; c++) {
            u8* n = pose + (u64)pe * PE_STRIDE + c * N_SIZE;
            *(float*)(n + 0x30) = P->psave[pe][c * 2];
            *(float*)(n + 0x34) = P->psave[pe][c * 2 + 1];
            if (bi < 0) continue;
            *bang(bones, bi, c) = P->bsave[bi][c];
            *(bang(bones, bi, c) + 12) = P->bsave[bi][3 + c];
        }
        P->n_keyhold++;
        if (!P->first_keyhold) { P->first_keyhold = 1; logf("limbs: first key hold (id %#x pose entry %d)", *(u16*)a, pe); }
    }
}

// PC SMOOTH-003-FORMMATCH: a bone more than a quarter turn off tick k is rewritten in the other Euler form
// (x+1/2, 1/2-y, z+1/2 turn: the same rotation) when that one is closer to tick k.
static void form_match(struct pnet* P, u8* a, int nb) {
    u8* bones = *(u8**)(a + P_BONES);
    for (int b = 0; b < nb; b++) {
        float L[3], K[3], worst = 0;
        for (int c = 0; c < 3; c++) {
            L[c] = *bang(bones, b, c);
            K[c] = P->bsave[b][c];
            float d = turn_diff(L[c] / TWO_PI, K[c] / TWO_PI);
            if (d > worst) worst = d;
        }
        if (worst <= 0.25f) continue;
        float f[3] = { L[0] + PI_F, PI_F - L[1], L[2] + PI_F }, e[3] = { L[0], L[1], L[2] };
        float de = 0, df = 0;
        for (int c = 0; c < 3; c++) {
            e[c] += TWO_PI * floorf_((K[c] - e[c]) / TWO_PI + 0.5f);
            f[c] += TWO_PI * floorf_((K[c] - f[c]) / TWO_PI + 0.5f);
            de += fabsf_(e[c] - K[c]); df += fabsf_(f[c] - K[c]);
        }
        if (df >= de) continue;
        for (int c = 0; c < 3; c++) { *bang(bones, b, c) = f[c]; *(bang(bones, b, c) + 12) = f[c]; }
        P->n_form++;
        if (!P->first_form) { P->first_form = 1; logf("limbs: first Euler form match (id %#x bone %d)", *(u16*)a, b); }
    }
}

// PC SMOOTH-003-SANITY: a channel whose half-frame sample moved > max(0.06 turn, 3x its last tick delta + 0.01)
// from tick k keeps its tick value.
static void sanity(struct pnet* P, int i, u8* a, int nb) {
    struct prec* r = rec_find(P, i, *(u16*)a);
    if (!r || nb > R_MAXB) return;
    u8* bones = *(u8**)(a + P_BONES);
    const s16* cur = r->ang[r->cur];
    const s16* prev = r->ang[r->cur ^ 1];
    for (int b = 0; b < nb; b++)
        for (int c = 0; c < 3; c++) {
            float dh = turn_diff(*bang(bones, b, c) / TWO_PI, P->bsave[b][c] / TWO_PI);
            s16 t = (s16)(cur[b * 3 + c] - prev[b * 3 + c]);
            float dt = (float)(t < 0 ? -t : t) * (1.0f / 65536.0f);
            if (dh <= 0.06f || dh <= 3.0f * dt + 0.01f) continue;   // NaN falls through to the restore
            *bang(bones, b, c) = P->bsave[b][c];
            *(bang(bones, b, c) + 12) = P->bsave[b][3 + c];
            P->n_sanity++;
            if (!P->first_sanity) { P->first_sanity = 1; logf("limbs: first sanity hold (id %#x bone %d ch %d, %d/1000 turn)", *(u16*)a, b, c, (int)(dh * 1000)); }
        }
}

// PC SMOOTH-003-ENDEXTRAP (loop end only, ENDEXTRAP-ONCE stays off): at a held loop end, continue each bone
// rotation half a tick from its last tick delta instead of repeating the pose; a channel that moved > 0.08 turn
// in the last tick keeps tick k. Continues from the bone's own value (tick k), so the angle stays continuous.
static void end_extrap(struct pnet* P, int i, u8* a) {
    struct prec* r = rec_find(P, i, *(u16*)a);
    int nb = bone_count(a);
    u8* bones = *(u8**)(a + P_BONES);
    if (!r || !nb || nb > R_MAXB || !bones) return;
    const s16* cur = r->ang[r->cur];
    const s16* prev = r->ang[r->cur ^ 1];
    for (int b = 0; b < nb; b++)
        for (int c = 0; c < 3; c++) {
            s16 t = (s16)(cur[b * 3 + c] - prev[b * 3 + c]);
            if (t > 5243 || t < -5243) continue;                    // 0.08 turn
            float v = *bang(bones, b, c) + 0.5f * (float)t * (TWO_PI / 65536.0f);
            *bang(bones, b, c) = v;
            *(bang(bones, b, c) + 12) = v;
        }
    P->n_endx++;
    if (!P->first_endx) { P->first_endx = 1; logf("limbs: first loop-end extrapolation (id %#x)", *(u16*)a); }
}

// PC SMOOTH-003-SLERP. Bone matrix M = Rx(x) . Ry(y) . Rz(z), row vectors; signs fitted at start against the game's
// own rotation helpers (slerp stays off if no fit matches). Per bone with an animated rotation node: slerp the two
// key rotations at the sample fraction and, if the engine's per-channel lerp is > 3 deg off it, write the slerp in
// the Euler form closest to the engine's values.
typedef struct { float m[3][3]; } m3;
typedef struct { float w, x, y, z; } quat;
static m3 m3_mul(const m3* A, const m3* B) {
    m3 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r.m[i][j] = A->m[i][0] * B->m[0][j] + A->m[i][1] * B->m[1][j] + A->m[i][2] * B->m[2][j];
    return r;
}
static m3 m3_t(const m3* c) { m3 r; for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i][j] = c->m[j][i]; return r; }
static m3 rot_row(int ax, float t) {
    float c = cosf(t), s = sinf(t);
    m3 r = { { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
    if (ax == 0) { r.m[1][1] = c; r.m[1][2] = s; r.m[2][1] = -s; r.m[2][2] = c; }
    else if (ax == 1) { r.m[0][0] = c; r.m[0][2] = -s; r.m[2][0] = s; r.m[2][2] = c; }
    else { r.m[0][0] = c; r.m[0][1] = s; r.m[1][0] = -s; r.m[1][1] = c; }
    return r;
}
static m3 euler_model(const float* e, const float* sg) {
    m3 x = rot_row(0, sg[0] * e[0]), y = rot_row(1, sg[1] * e[1]), z = rot_row(2, sg[2] * e[2]);
    m3 xy = m3_mul(&x, &y);
    return m3_mul(&xy, &z);
}
static void euler_of(const m3* R, const float* sg, float* out) {
    m3 C = m3_t(R);
    float r20 = C.m[2][0];
    if (r20 > 1) r20 = 1;
    if (r20 < -1) r20 = -1;
    out[0] = atan2f(C.m[2][1], C.m[2][2]) * sg[0];
    out[1] = asinf(-r20) * sg[1];
    out[2] = atan2f(C.m[1][0], C.m[0][0]) * sg[2];
}
static quat quat_of_row(const m3* R) {          // quaternion of the column form C = R^T
    m3 C = m3_t(R);
    float m00 = C.m[0][0], m11 = C.m[1][1], m22 = C.m[2][2], tr = m00 + m11 + m22, s;
    quat q;
    if (tr > 0) {
        s = sqrtf_(tr + 1.0f) * 2;
        q.w = 0.25f * s; q.x = (C.m[2][1] - C.m[1][2]) / s; q.y = (C.m[0][2] - C.m[2][0]) / s; q.z = (C.m[1][0] - C.m[0][1]) / s;
    } else if (m00 > m11 && m00 > m22) {
        s = sqrtf_(1.0f + m00 - m11 - m22) * 2;
        q.w = (C.m[2][1] - C.m[1][2]) / s; q.x = 0.25f * s; q.y = (C.m[0][1] + C.m[1][0]) / s; q.z = (C.m[0][2] + C.m[2][0]) / s;
    } else if (m11 > m22) {
        s = sqrtf_(1.0f + m11 - m00 - m22) * 2;
        q.w = (C.m[0][2] - C.m[2][0]) / s; q.x = (C.m[0][1] + C.m[1][0]) / s; q.y = 0.25f * s; q.z = (C.m[1][2] + C.m[2][1]) / s;
    } else {
        s = sqrtf_(1.0f + m22 - m00 - m11) * 2;
        q.w = (C.m[1][0] - C.m[0][1]) / s; q.x = (C.m[0][2] + C.m[2][0]) / s; q.y = (C.m[1][2] + C.m[2][1]) / s; q.z = 0.25f * s;
    }
    return q;
}
static m3 row_of_quat(const quat* q) {
    float w = q->w, x = q->x, y = q->y, z = q->z;
    m3 r = { { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
               { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) },
               { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) } } };
    return r;
}
static quat slerp_q(quat a, quat b, float t) {
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z, ka, kb;
    if (d < 0) { b.w = -b.w; b.x = -b.x; b.y = -b.y; b.z = -b.z; d = -d; }
    if (d > 0.9995f) { ka = 1 - t; kb = t; }
    else { float th = acosf(d), sn = sinf(th); ka = sinf((1 - t) * th) / sn; kb = sinf(t * th) / sn; }
    quat r = { ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z };
    float n = sqrtf_(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
    if (n > 0) { r.w /= n; r.x /= n; r.y /= n; r.z /= n; }
    return r;
}

// Start-up fit: the game helpers vs euler_model for the 8 sign choices, plus both round trips (PC slerp_selftest).
static int slerp_selftest(struct pnet* P) {
    static const float T[6][3] = { { 0.3f, 0, 0 }, { 0, 0.4f, 0 }, { 0, 0, 0.5f },
                                   { 0.7f, -1.1f, 2.3f }, { -2.9f, 0.6f, -0.4f }, { 1.4f, 1.2f, -2.2f } };
    for (int combo = 0; combo < 8; combo++) {
        float sg[3] = { (combo & 1) ? -1.0f : 1.0f, (combo & 2) ? -1.0f : 1.0f, (combo & 4) ? -1.0f : 1.0f };
        int good = 1;
        for (int k = 0; k < 6 && good; k++) {
            float gm[16] __attribute__((aligned(16))) = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
            rot_x(gm, gm, T[k][0]); rot_y(gm, gm, T[k][1]); rot_z(gm, gm, T[k][2]);
            m3 m = euler_model(T[k], sg);
            float e[3]; euler_of(&m, sg, e);
            m3 m2 = euler_model(e, sg);
            quat q = quat_of_row(&m);
            m3 m3q = row_of_quat(&q);
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    if (fabsf_(gm[i * 4 + j] - m.m[i][j]) > 1e-4f || fabsf_(m2.m[i][j] - m.m[i][j]) > 1e-4f ||
                        fabsf_(m3q.m[i][j] - m.m[i][j]) > 1e-4f) good = 0;
        }
        if (good) { P->sgn[0] = sg[0]; P->sgn[1] = sg[1]; P->sgn[2] = sg[2]; return 1; }
    }
    return 0;
}

// Returns 1 if it judged the actor (KEYHOLD and SANITY then skip it).
static int slerp_pose(struct pnet* P, u8* a) {
    u32 frac = *(const u32*)(a + P_SCLK) & 0xFF;
    if (!frac || *(const s16*)(a + P_BLEND) > 1) return 0;
    int nb = bone_count(a);
    u8* pose = *(u8**)(a + P_POSE);
    u8* bones = *(u8**)(a + P_BONES);
    if (!nb || !pose || !bones) return 0;
    const u8* map = *(const u8* const*)(a + P_MAP);
    int npe = map ? *(const u16*)(map + 2) : nb;
    if (npe > P_MAXB) npe = P_MAXB;
    memset(P->anim, 0, (size_t)npe * 3);
    int guard = 0;
    for (u8* node = *(u8**)(a + P_NODES); node && guard < npe * 9; node = *(u8**)node, guard++) {
        if (node < pose || node >= pose + (u64)npe * PE_STRIDE || node[9] == 0) continue;
        int pe = (int)((node - pose) / PE_STRIDE), ch = (int)(((node - pose) % PE_STRIDE) / N_SIZE);
        if (ch < 3) P->anim[pe * 3 + ch] = 1;
    }
    float t = (float)frac / 256.0f;
    const float TURN = TWO_PI / 4096.0f;
    for (int pe = 0; pe < npe; pe++) {
        if (!P->anim[pe * 3] && !P->anim[pe * 3 + 1] && !P->anim[pe * 3 + 2]) continue;
        int b = bone_of(a, pe, nb);
        if (b < 0) continue;
        float kp[3], kn[3], L[3];
        for (int c = 0; c < 3; c++) {
            const u8* n = pose + (u64)pe * PE_STRIDE + c * N_SIZE;
            if (P->anim[pe * 3 + c]) { kp[c] = *(const s16*)(n + 0x2c) * TURN; kn[c] = *(const s16*)(n + 0x2a) * TURN; }
            else kp[c] = kn[c] = *(const float*)(n + 0x34) * TWO_PI;
            L[c] = *bang(bones, b, c);
        }
        m3 mp = euler_model(kp, P->sgn), mn = euler_model(kn, P->sgn), ml = euler_model(L, P->sgn);
        quat qs = slerp_q(quat_of_row(&mp), quat_of_row(&mn), t), ql = quat_of_row(&ml);
        float dq = fabsf_(ql.w * qs.w + ql.x * qs.x + ql.y * qs.y + ql.z * qs.z);
        if (dq > 0.99966f) continue;                     // within 3 deg of the engine's own sample
        m3 ms = row_of_quat(&qs);
        float e[3], f[3], de = 0, df = 0;
        euler_of(&ms, P->sgn, e);
        f[0] = e[0] + PI_F; f[1] = PI_F - e[1]; f[2] = e[2] + PI_F;
        for (int c = 0; c < 3; c++) {
            e[c] += TWO_PI * floorf_((L[c] - e[c]) / TWO_PI + 0.5f);
            f[c] += TWO_PI * floorf_((L[c] - f[c]) / TWO_PI + 0.5f);
            de += fabsf_(e[c] - L[c]); df += fabsf_(f[c] - L[c]);
        }
        const float* w = de <= df ? e : f;
        for (int c = 0; c < 3; c++) { *bang(bones, b, c) = w[c]; *(bang(bones, b, c) + 12) = w[c]; }
        P->n_slerp++;
        if (!P->first_slerp) { P->first_slerp = 1; logf("limbs: first slerped bone (id %#x pose entry %d)", *(u16*)a, pe); }
    }
    return 1;
}

// PC SMOOTH-003-CLOTHHOLD mode 2, per actor: the cloth job (attach, Verlet step with no dt, deform) would run a
// second time per tick for actors the render-only walk stepped (hair/cloth 2x, vibrating): skip it for them, so
// the cloth keeps its tick shape (30 Hz) on those passes. Runs on job worker threads: reads only.
// 2026-12-19: also for actors the walk did not step (e.g. battle idles stepped 2 frames per tick by the game, Lulu's
// belts / hair): their pose does not change on a draw-only pass, but the Verlet step ran again (cloth 2x).
static int cloth_skip(u8* a) {
    struct lim* L = (struct lim*)g.lim;
    if (!L || cfg_nocloth || cfg_nolimbs || L->kind != K_DRAW) return 0;
    int i = lim_slot(a, game_actors, game_actor_count);
    struct pnet* P = pnet_get();
    if (P) {
        __atomic_fetch_add(&P->n_cloth, 1, __ATOMIC_RELAXED);
        if (i < 0 || !L->walked[i]) __atomic_fetch_add(&P->n_cloth2, 1, __ATOMIC_RELAXED);
    }
    return 1;
}
void cloth_attach_hook(u8* a, int z) { if (!cloth_skip(a)) cloth_attach(a, z); }
void cloth_sim_hook(u8* a) { if (!cloth_skip(a)) cloth_sim(a); }
void cloth_deform_hook(u8* a) { if (!cloth_skip(a)) cloth_deform(a); }
#pragma clang attribute pop
#pragma clang section text=""

static void walk_step(struct lim* L, int i, u8* a, u64 fl) {
    struct pnet* P = cfg_nonets ? 0 : L->pn;
    s32 c0 = *(s32*)(a + L_CLOCK), cs = c0;
    int kind = 0, keyed = (fl & 0x40) == 0 && *(u64*)(a + L_SEQ) != 0;
    if (keyed) cs = guard_clock(a, c0, &kind);
    // PC SMOOTH-003-LOOPEND: a half-frame sample in the last frame of a loop reads past the loop end: hold the pose.
    if (keyed && kind <= 1 && (cs & 0xFF) && *(s16*)(a + L_LOOPS) != 1 && *(s32*)(a + L_LEN) > 0 &&
        (cs >> 8) >= (*(s32*)(a + L_END) >> 8)) {
        lim_call_step(L, a, 0);
        L->loopend++;
        if (P) end_extrap(P, i, a);
        return;
    }
    if (kind == 3) { lim_call_step(L, a, 0); L->ghold++; return; }
    if (kind) *(s32*)(a + L_CLOCK) = cs;
    int nb = P ? pn_save(P, a) : 0;
    lim_call_step(L, a, 1);
    if (P) {          // pose nets, in the PC's order
        int sl = P->slerp_ok ? slerp_pose(P, a) : 0;
        if (nb && !sl) keyhold(P, a, nb);
        if (nb) form_match(P, a, nb);
        if (nb && !sl) sanity(P, i, a, nb);
    }
    if (kind) {       // unwrapped clock + the half step just added: the next logic Ch_SeqFrame wraps as stock
        *(s32*)(a + L_CLOCK) = c0 + (*(s32*)(a + L_CLOCK) - cs);
        if (kind == 2) L->clamp++; else L->wrap++;
    }
}

// Render-only walk: mirrors Ch_UpdateAllActors' logic walk for actors that owe a half step, then dispatches the
// skeleton jobs (mode 0, batches of > 199 bones) like it does.
static void lim_walk(struct lim* L) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0 || base != L->debt_base) return;
    if (n > A_MAX) n = A_MAX;
    lim_sync();
    L->hold_base = base; L->hold_n = n;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        if (a[2] == 0 || (a[0x19c] != 0 && a[0x19d] == 0)) continue;
        if (*(u64*)(a + L_PARENT) == 0) hold_save(L, i, a, 1);   // mode-0 jobs touch every parent in a batch
        else if (L->debt[i]) hold_save(L, i, a, 0);               // children: only the rebuild state
    }
    u8* cursor = base;
    int span = 0, bones = 0;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        span++;
        if (a[2] != 0 && (a[0x19c] == 0 || a[0x19d] != 0) && L->debt[i]) {
            u64 fl = *(u64*)(a + L_FLAGS);
            if (L->debt_id[i] != *(u16*)a) L->debt[i] = 0;        // slot reused: drop the stale debt
            else if (!short_loop(a)) {
                L->debt[i]--;
                *(u64*)(a + L_FLAGS) = fl | 0x1000000;
                walk_step(L, i, a, fl);
                L->walked[i] = 1;
                L->walked_any = 1;
                L->stepped++;
                if (*(u64*)(a + L_PARENT) == 0) {
                    u8* hdr = *(u8**)(a + L_HDR);
                    if (hdr) { *(u32*)(a + L_DIRTY) = 1; bones += *(u16*)(hdr + 10); }
                }
            }
        }
        if (bones > 199) {
            lim_dispatch(cursor, 0, span);
            L->batches++;
            cursor = a + A_STRIDE;
            span = 0; bones = 0;
        }
    }
    if (bones) { lim_dispatch(cursor, 0, span); L->batches++; }
}

// Replaces Sg_MainLoop's CALL of Ch_NoSkelPass (0x345440).
void lim_noskel_hook(void) {
    struct lim* L = (struct lim*)g.lim;
    if (L && !cfg_nolimbs && L->kind == K_DRAW && game_freeze == 0) {
        L->walks++;
        lim_walk(L);
        if (L->stepped && !L->first) { L->first = 1; logf("limbs: first render-only motion walk (%u actors)", L->stepped); }
    }
    lim_noskel();
}

static void lim_pre(int kind) {
    struct lim* L = (struct lim*)g.lim;
    if (!L) return;
    hold_restore(L);
    L->kind = kind;
    if (L->pn && kind != K_DRAW) L->pn->tick++;
    game_half = (!cfg_nolimbs && (kind == K_LOGIC || kind == K_DRAW)) ? 1 : 0;
    if (L->walked_any) { memset(L->walked, 0, sizeof L->walked); L->walked_any = 0; }
}

// ---- init and per-pass pacing (game thread)
// ---- speed fixes (milestone 5): game state a draw-only pass must not advance (exec 0 -> Sg_MainLoop's fallback
// path and its second loop still run once). Addresses: analysis/ffx_ps4_map.md, "Speed fixes".
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nofix = 0;    // "speed fixes off" option
// Default on (2026-12-20, user) in builds with MAG-018 + MAG-032 (option "summon speed fix off" writes 0); else the
// opt-in option "summon speed fix (experimental)" writes 1.
#if defined(FFX60_MAG018) && defined(FFX60_MAG032)
__attribute__((section(".cfg"), used)) const volatile u8 cfg_mag008 = 1;
#else
__attribute__((section(".cfg"), used)) const volatile u8 cfg_mag008 = 0;
#endif
extern u8 game_btl_seed9[];              // Btl_Rand (0x2a00b0) seed of stream 9 (PC LOOP-004)
extern u8 game_fx_ctr_a[], game_fx_ctr_b[]; // effect time counters, inc'd by 0x2f3970 (PC FX-014)
extern volatile u8 game_cam_ease;        // exec==0 fallback camera ease gate (PC LOOP-005, 0x012FBBB0)
void mag_dispatch(int pass);             // 0x27a990, PC MsBattleScene_DrawDispatch 0x787E00
extern u8 game_ppp_rng[];                // state of the effects' random numbers (0x9e4080; 23 bit LFSR, 52 user functions)
// Rolled back after each draw-only pass (PC LOOP-004 + FX-014): camera tween/shake blocks, RNG stream 9, effect clocks.
// + the effects' random state (2026-12-24): draw ops draw numbers on draw-only passes too, and this generator is so simple
// that emitters asking it "spawn this tick?" then got far more / fewer hits (bika0300 sand: 3x the particles in one program).
#define RB_N 5
__attribute__((minsize, noinline)) static u8* rb_at(int i) {
    return i == 0 ? game_cam_blocks : i == 1 ? game_btl_seed9 : i == 2 ? game_fx_ctr_a : i == 3 ? game_fx_ctr_b : game_ppp_rng;
}
static u32 rb_len(int i) { return i == 0 ? 3 * 0x1c0 : 4; }
#define RB_BYTES (3 * 0x1c0 + 16)

__attribute__((minsize, noinline)) static void fix_pre(int kind) {
    g.rb_taken = g.l5_cleared = 0;
    if (cfg_nofix || kind != K_DRAW) return;
    if (g.rb) {
        u8* p = g.rb;
        for (int i = 0; i < RB_N; i++) { memcpy(p, rb_at(i), rb_len(i)); p += rb_len(i); }
        g.rb_taken = 1;
    }
    g.l5_saved = game_cam_ease;
    if (g.l5_saved) { game_cam_ease = 0; g.l5_cleared = 1; g.n_l5++; }
}
__attribute__((minsize, noinline)) static void fix_post(void) {
    if (g.rb_taken) {
        u8* p = g.rb;
        for (int i = 0; i < RB_N; i++) { memcpy(rb_at(i), p, rb_len(i)); p += rb_len(i); }
        g.n_rb++;
    }
    if (g.l5_cleared && game_cam_ease == 0) game_cam_ease = g.l5_saved;
    g.rb_taken = g.l5_cleared = 0;
}
// Sg_MainLoop's exec==0 fallback CALL (0x3453fe): summon/overlay updates (PC MAG-008), skipped on draw-only passes
// when the option is on. Off by default: on PC some magic modules then soft-lock without their MAG-018 fix.
__attribute__((minsize)) void mag_dispatch_hook(int pass) {
    if (cfg_mag008 && !cfg_nofix && g.kind == K_DRAW
#ifdef FFX60_MAG018
        && !m18_keep()
#endif
       ) {
        g.n_m8skip++;
#ifdef FFX60_MAG032
        m32_replay();
#endif
        return;
    }
    g.n_m8pass++;
    mag_dispatch(pass);
}
// UI-017: the pad latch 0x39e110 (PC FUN_008893e0) takes press edges against the previous sample on every pass, so
// a press latched on a draw-only pass was gone before the next logic pass (buttons needed several presses).
// Its two Sg_MainLoop calls (0x344991 frame sync, 0x34419f pause path) skip it on draw-only passes.
void pad_latch(void);
__attribute__((section(".cave2"), minsize)) void pad_latch_hook(void) {      // cave 2: cave 1 is full
    if (!cfg_nofix && g.kind == K_DRAW) { g.n_padskip++; return; }
    g.n_padrun++;
    pad_latch();
}

#ifdef FFX60_STORY
#pragma clang section text=".cave4"      // main cave is full: start-up and report code go to cave 4
#endif
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)   // cold code: size over speed
__attribute__((noinline)) static void init(u64 now) {
    char* p = (char*)&g;
    for (u32 i = 0; i < sizeof g; i++) p[i] = 0;
    g.magic = MAGIC;
    g.t0 = g.report_t = now;
    g.fd = g.sock = -1;
    g.flip_rate = 0xffffffffu; g.map = 0xffffffffu; g.event = 0x7fffffffu;
    g.dt_min = 0xffffffffu;
#ifndef FFX60_RELEASE
    g.ring = (char*)malloc(RING);
#endif
    g.cam = (struct cam*)malloc(sizeof(struct cam));
    if (g.cam) memset(g.cam, 0, sizeof(struct cam));
    g.act = (struct act*)malloc(sizeof(struct act));
    if (g.act) memset(g.act, 0, sizeof(struct act));
    g.rb = (u8*)malloc(RB_BYTES);
    g.lim = (struct lim*)malloc(sizeof(struct lim));
    if (g.lim) memset(g.lim, 0, sizeof(struct lim));
    struct pnet* pn = g.lim ? (struct pnet*)malloc(sizeof(struct pnet)) : 0;
    if (pn) { memset(pn, 0, sizeof(struct pnet)); pn->slerp_ok = (u8)slerp_selftest(pn); g.lim->pn = pn; }
#ifndef FFX60_RELEASE
    logf("ffx60 " VERSION " runtime up: state %p, ring %p, log host '%s'", (void*)&g, g.ring, HOST);
#endif
    // A patch switched on after boot misses the game's start-up flip-rate call, so ask for 60 Hz here once.
    u8* v = game_video;
    s32 h = v ? *(volatile s32*)(v + 0x754) : -1;
    logf("camera smoothing: %s (state %p)", cfg_nosmooth ? "off (patch option)" : "on", (void*)g.cam);
    logf("character smoothing: %s (state %p, %u bytes)", cfg_noactors ? "off (patch option)" : "on",
         (void*)g.act, (u32)sizeof(struct act));
    logf("speed fixes: %s (camera tween/RNG/effect-clock rollback %s, camera ease skip), summon fix (MAG-008): %s",
         cfg_nofix ? "off (patch option)" : "on", g.rb ? "on" : "NO MEMORY", cfg_mag008 ? "on" : "off");
    logf("limb smoothing: %s (state %p, %u bytes, half switch was %d)", cfg_nolimbs ? "off (patch option)" : "on",
         (void*)g.lim, (u32)sizeof(struct lim), game_half);
    if (pn) logf("limb pose fixes: %s (state %p, %u bytes; slerp %s, signs %d %d %d), cloth hold: %s",
                 cfg_nonets ? "off (patch option)" : "on", (void*)pn, (u32)sizeof(struct pnet),
                 pn->slerp_ok ? "on" : "OFF (no sign fit)", (int)pn->sgn[0], (int)pn->sgn[1], (int)pn->sgn[2],
                 cfg_nocloth ? "off (patch option)" : "on");
    else logf("limb pose fixes: NO MEMORY");
    if (h >= 0) logf("flip rate: forced 60 Hz at start (%#x)", sceVideoOutSetFlipRate(h, 0));
    else logf("flip rate: no video handle yet, waiting for the game's own call");
#ifdef FFX60_REMOTE
    rc_init();
#endif
#ifndef FFX60_RELEASE
    if (g.ring) {
        int r = scePthreadCreate(g.thr, 0, log_thread, 0, "ffx60_log");
        if (r < 0) logf("log thread: scePthreadCreate failed %#x", r);
    }
#endif
}

static u32 map_id(void) {
    u8* o = game_map_owner;
    return o ? *(volatile u32*)(o + 0x1eb98) : 0xffffffffu;
}

static void report(u64 now) {
    u32 avg = g.dt_n ? (u32)(g.dt_sum / g.dt_n) : 0;
    logf("1s: passes %u logic %u draw %u catchup %u stock %u | dt avg %u.%02u min %u.%02u max %u.%02u ms | "
         "<13 %u <20 %u <27 %u <40 %u <60 %u >=60 %u | game %s Hz map %u event %d",
         g.dt_n, g.cnt[K_LOGIC], g.cnt[K_DRAW], g.cnt[K_CATCHUP], g.cnt[K_STOCK],
         avg / 1000, avg % 1000 / 10, g.dt_min / 1000, g.dt_min % 1000 / 10, g.dt_max / 1000, g.dt_max % 1000 / 10,
         g.hist[0], g.hist[1], g.hist[2], g.hist[3], g.hist[4], g.hist[5],
         g.flip_rate ? "30" : "60", map_id(), game_event_id);
    struct cam* c = g.cam;
    if (c && (c->interp || c->cut || c->fovcut || c->skip || c->fov))
        logf("1s cam: interp %u cut %u fov %u fovcut %u skip %u src %d", c->interp, c->cut, c->fov, c->fovcut, c->skip, src_tag());
    if (c) c->interp = c->cut = c->fov = c->fovcut = c->skip = 0;
#ifdef FFX60_CAMDBG
    if (c) c->mvn = c->dk[0] = 0;
#endif
#ifdef FFX60_CAMTRACE
    if (c && (c->dn[0] || c->dn[1])) {
        u32 a = c->dn[0] ? c->dn[0] : 1, b = c->dn[1] ? c->dn[1] : 1;
        logf("1s camdbg: into logic n %u d1 %d d2 %d rot %d | into draw n %u d1 %d d2 %d rot %d (x100)",
             c->dn[0], (int)(100 * c->dsum[0][0] / a), (int)(100 * c->dsum[0][1] / a), (int)(100 * c->dsum[0][2] / a),
             c->dn[1], (int)(100 * c->dsum[1][0] / b), (int)(100 * c->dsum[1][1] / b), (int)(100 * c->dsum[1][2] / b));
        memset(c->dsum, 0, sizeof c->dsum); c->dn[0] = c->dn[1] = 0; c->dk[0] = 0; c->mvn = 0;
    }
#endif
    struct act* s = g.act;
    if (s && (s->interp || s->cut || s->warp || s->hold || s->skip_moved))
        logf("1s act: actors %d interp %u cut %u warp %u hold %u skip(hist %u moved %u) draws %u", game_actor_count,
             s->interp, s->cut, s->warp, s->hold, s->skip_hist, s->skip_moved, s->draws);
    if (s) s->interp = s->cut = s->warp = s->hold = s->skip_hist = s->skip_moved = s->draws = 0;
    if (g.n_rb || g.n_l5 || g.n_m8skip || g.n_m8pass || g.n_padskip)
        logf("1s fix: rollback %u ease-skip %u dispatch skip %u run %u | pad latch skip %u run %u",
             g.n_rb, g.n_l5, g.n_m8skip, g.n_m8pass, g.n_padskip, g.n_padrun);
    g.n_rb = g.n_l5 = g.n_m8skip = g.n_m8pass = g.n_padskip = g.n_padrun = 0;
    struct lim* L = g.lim;
    if (L && (L->walks || L->pays || L->stock))
        logf("1s limb: walks %u stepped %u batches %u pays %u gated(seq %u motev %u) guard(wrap %u clamp %u hold %u) "
             "loopend %u stock %u", L->walks, L->stepped, L->batches, L->pays, L->gseq, L->gmotev, L->wrap, L->clamp,
             L->ghold, L->loopend, L->stock);
    if (L) L->walks = L->stepped = L->batches = L->pays = L->gseq = L->gmotev = L->wrap = L->clamp = L->ghold =
           L->loopend = L->stock = 0;
    struct pnet* P = L ? L->pn : 0;
    if (P) {
        u32 cl = __atomic_exchange_n(&P->n_cloth, 0, __ATOMIC_RELAXED);
        u32 cl2 = __atomic_exchange_n(&P->n_cloth2, 0, __ATOMIC_RELAXED);
        if (P->n_slerp || P->n_keyhold || P->n_form || P->n_sanity || P->n_endx || cl)
            logf("1s pose: slerp %u keyhold %u formmatch %u sanity %u endextrap %u cloth-held %u (unwalked %u)",
                 P->n_slerp, P->n_keyhold, P->n_form, P->n_sanity, P->n_endx, cl, cl2);
        if (cl && !P->cloth_logged) { P->cloth_logged = 1; logf("limbs: first cloth job skipped on a render-only pass"); }
        P->n_slerp = P->n_keyhold = P->n_form = P->n_sanity = P->n_endx = 0;
    }
#ifdef FFX60_EXTRAS
    if (g.n_osd || g.n_extra || g.n_encskip || g.x_speed || g.x_noenc)
        logf("1s xtra: osd calls %u with text %u | extra passes %u | encounter rolls skipped %u | speed %dx enc %s btl %d",
             g.n_osd, g.n_osdtxt, g.n_extra, g.n_encskip, 1 << g.x_speed, g.x_noenc ? "off" : "on", game_btl_state);
    g.n_osd = g.n_osdtxt = g.n_extra = g.n_encskip = 0;
#endif
#ifdef FFX60_TEXANIM
    {
        u32 sk = __atomic_exchange_n(&g.n_texskip, 0, __ATOMIC_RELAXED);
        u32 rn = __atomic_exchange_n(&g.n_texrun, 0, __ATOMIC_RELAXED);
        if (sk || rn) logf("1s texanim: steps run %u skipped %u", rn, sk);
    }
#endif
#ifdef FFX60_PARTICLES
    {
        u32 a = __atomic_exchange_n(&g.n_ppprx, 0, __ATOMIC_RELAXED);
        u32 b = __atomic_exchange_n(&g.n_ppunit, 0, __ATOMIC_RELAXED);
        u32 c = __atomic_exchange_n(&g.n_ppexe, 0, __ATOMIC_RELAXED);
        u32 d = __atomic_exchange_n(&g.n_ppfresh, 0, __ATOMIC_RELAXED);
        if (a || b || c || d) logf("1s ppp: draw-only steps paused prx %u unit %u | stock exe %u fresh %u", a, b, c, d);
    }
#endif
#ifdef FFX60_FIELDFX
    if (g.n_fxpaused || g.n_fxfresh || g.n_fxlogic)
        logf("1s fieldfx: draw-only steps paused %u fresh %u | logic steps %u | loop restarts deferred %u replayed %u dropped %u queued %u",
             g.n_fxpaused, g.n_fxfresh, g.n_fxlogic, g.n_fxdefer, g.n_fxapplied, g.n_fxdropped, g.fx_qn);
    g.n_fxpaused = g.n_fxfresh = g.n_fxlogic = g.n_fxdefer = g.n_fxapplied = g.n_fxdropped = 0;
#endif
#ifdef FFX60_MAG025
    m25_report();
#endif
#ifdef FFX60_UI
    ui_report();
#endif
#ifdef FFX60_MAG030
    m30_report();
#endif
#ifdef FFX60_PCROWS
    pcr_report();
#endif
#ifdef FFX60_MAG020
    m20_report();
#endif
#ifdef FFX60_MAGNODES
    mn_report();
#endif
#ifdef FFX60_MAG018
    m18_report();
#endif
#ifdef FFX60_MAG031
    m31_report();
#endif
#ifdef FFX60_MAG032
    m32_report();
#endif
#ifdef FFX60_MAG027
    m27_report();
#endif
#ifdef FFX60_MESHFIX
    mesh_report();
#endif
#ifdef FFX60_MAGCLOCK
    logf("1s magclock: ours %d game %u held %u", mc_counter, game_frame_ctr, g.n_mcheld);
    g.n_mcheld = 0;
#endif
#ifdef FFX60_MAPCLOCK
    if (g.n_mkfc || g.n_mkvb)
        logf("1s mapclock: calls fc %u vb %u | clock fc %u (src %u) vb %u (src %u)", g.n_mkfc, g.n_mkvb,
             g.mk_base[0] + g.mk_acc[0] / 2, game_frame_ctr * 2, g.mk_base[1] + g.mk_acc[1] / 2, game_vb2);
    g.n_mkfc = g.n_mkvb = 0;
#endif
    for (int i = 0; i < K_N; i++) g.cnt[i] = 0;
    for (int i = 0; i < H_N; i++) g.hist[i] = 0;
    g.dt_sum = 0; g.dt_n = 0; g.dt_min = 0xffffffffu; g.dt_max = 0;
    g.report_t = now;
}

__attribute__((noinline)) static void status_lines(void) {
#ifndef FFX60_RELEASE
    if (!g.file_reported && (g.fd >= 0 || g.file_err)) {
        g.file_reported = 1;
        if (g.fd >= 0) logf("file log: " LOG_FILE " open");
        else logf("file log: cannot open " LOG_FILE " (%#x)", g.file_err);
    }
    s32 st = g.net_state, seen = g.net_seen;
    if (st != g.net_shown || seen != g.net_shown_seen) {
        g.net_shown = st; g.net_shown_seen = seen;
        if (st == 1) logf("tcp log: connected to %s:%d", HOST, LOG_PORT);
        else if (st == 2) logf("tcp log: connect to %s:%d failed (%#x), retrying every 3 s", HOST, LOG_PORT, g.net_err);
        else if (st == 3) logf("tcp log: connection lost (%#x)", g.net_err);
    }
    if (g.dropped != g.dropped_shown) { logf("log: %llu bytes dropped (ring full)", g.dropped); g.dropped_shown = g.dropped; }
#endif
}
#pragma clang attribute pop
#pragma clang section text=""

void pace_pre(void) {
    u64 now = sceKernelGetProcessTime();
    if (g.magic != MAGIC) init(now);
    g.passes++;

    // Pacing (same as test 1): while the game wants 30 Hz, alternate logic and draw-only passes; a catch-up pass
    // (backlog > 1) is always a logic pass; when the game wants 60 Hz every pass is a logic pass.
    u32 rate = game_flip_rate;
    int kind;
    if (rate == 0)             { game_exec = 1; kind = K_STOCK; }
    else if (game_backlog > 1) { game_exec = 1; kind = K_CATCHUP; }
    else { u8 e = game_exec == 1 ? 0 : 1; game_exec = e; kind = e ? K_LOGIC : K_DRAW; }
#ifdef FFX60_EXTRAS
    if (kind != K_CATCHUP && spd_active()) { game_exec = 1; kind = K_STOCK; }   // battle speed: every pass a tick
    xtra_report();
#endif
#ifdef FFX60_REMOTE
    rc_tick();
#endif
#ifdef FFX60_SYNCHOLD
    kind = sh_pre(kind);
#endif
#ifdef FFX60_STORY
    sm_tick(kind);
#endif
    g.cnt[kind]++;
    cam_pre(kind);
    act_pre(kind);
    lim_pre(kind);
    g.kind = kind;
    fix_pre(kind);
#ifdef FFX60_MAGCLOCK
    mc_pre();
#endif
#ifdef FFX60_UI
    ui_pre(kind);
#endif
#ifdef FFX60_MAG028
    m28_pre(kind);
#endif
#ifdef FFX60_MAG018
    m18_pre(kind);
#ifdef FFX60_CAMDBG
    m18_dbg(kind);
#endif
#endif
#ifdef FFX60_MAG031
    m31_pre(kind);
#endif
#ifdef FFX60_MAG027
    m27_pre(kind);
#endif
#ifdef FFX60_REMOTE
    rc_dpre(kind);
#endif
#ifdef FFX60_MAGMODS
    mm_report(kind, now);
#endif

    if (g.last) {
        u64 dt = now - g.last;
        u32 d = dt > 0xffffffffu ? 0xffffffffu : (u32)dt;
        g.dt_sum += d; g.dt_n++;
        if (d < g.dt_min) g.dt_min = d;
        if (d > g.dt_max) g.dt_max = d;
        int b = d < 13333 ? 0 : d < 20000 ? 1 : d < 26667 ? 2 : d < 40000 ? 3 : d < 60000 ? 4 : 5;
        g.hist[b]++;
    }
    g.last = now;

    if (rate != g.flip_rate) {
        logf("game asks %s Hz (map %u event %d)", rate ? "30" : "60", map_id(), game_event_id);
        g.flip_rate = rate;
    }
    u32 m = map_id(); u32 ev = (u32)game_event_id;
    if (m != g.map || ev != g.event) {
        logf("map %u event %d", m, (s32)ev);
        g.map = m; g.event = ev;
    }
    status_lines();
    if (now - g.report_t >= 1000000) report(now);
}
void pace_post(void) {
    fix_post(); cam_post(); act_post();
#ifdef FFX60_MAGCLOCK
    mc_post();
#endif
#ifdef FFX60_MAPCLOCK
    mk_post();
#endif
#ifdef FFX60_UI
    ui_post();
#endif
#ifdef FFX60_MAG031
    m31_post();
#endif
#ifdef FFX60_MAG027
    m27_post();
#endif
#ifdef FFX60_REMOTE
    rc_dpost();
#endif
}
#ifdef FFX60_EXTRAS
#include "extras.c"
#endif
#ifdef FFX60_TEXANIM
#include "texanim.c"
#endif
#ifdef FFX60_PARTICLES
#include "particles.c"
#endif
#ifdef FFX60_MAGCLOCK
#include "magclock.c"
#endif
#ifdef FFX60_MAPCLOCK
#include "mapclock.c"
#endif
#ifdef FFX60_FIELDFX
#include "fieldfx.c"
#endif
#ifdef FFX60_MAG025
#include "mag025.c"
#endif
#ifdef FFX60_UI
#include "ui.c"
#endif
#ifdef FFX60_SYNCHOLD
#include "synchold.c"
#endif
#ifdef FFX60_MAG030
#include "mag030.c"
#endif
#ifdef FFX60_MAG020
#include "mag020.c"
#endif
#ifdef FFX60_PCROWS
#include "pcrows.c"
#endif
#ifdef FFX60_MAGNODES
#include "magnodes.c"
#endif
#ifdef FFX60_MAG028
#include "mag028.c"
#endif
#ifdef FFX60_MAG018
#include "mag018.c"
#endif
#ifdef FFX60_MAG031
#include "mag031.c"
#endif
#ifdef FFX60_MAG032
#include "mag032.c"
#endif
#ifdef FFX60_MAG027
#include "mag027.c"
#endif
#ifdef FFX60_MAGMODS
#include "magmods.c"
#endif
#ifdef FFX60_REMOTE
#include "remote.c"
#include "lab.c"
#endif
#ifdef FFX60_MESHFIX
#include "meshfix.c"
#endif
#ifdef FFX60_STORY
#include "story.c"
#include "god.c"
#endif
#ifdef FFX60_SAVESWAP
#include "saveswap.c"
#endif
#ifdef FFX60_OFFS                       // build.py reads these offsets from the assembly
void offs(void) {
    __asm__ volatile("# OFFS k_sheet %0\n# OFFS k_blurdn %1\n# OFFS k_blurup %2\n" :: "n"(__builtin_offsetof(struct state, k_sheet)),
        "n"(__builtin_offsetof(struct state, k_blurdn)), "n"(__builtin_offsetof(struct state, k_blurup)));
}
#endif
#pragma GCC visibility pop

// ---- entry stubs, patched in by tools/build.py
//  pace_entry: the backlog runner's `call Sg_MainLoop` now calls here: pace_pre, Sg_MainLoop(dt), pace_post.
//  flip_entry: SetFlipInterval's tail jump to sceVideoOutSetFlipRate now jumps here: always ask for 60 Hz.
__asm__(
    ".section .text.entry,\"ax\",@progbits\n"
    ".globl pace_entry\n"
    "pace_entry:\n"
#ifdef FFX60_EXTRAS
    "  jmp pace_run\n"                       // src/extras.c: extra battle-speed passes, then the normal pass
#else
    "  sub $0x18, %rsp\n"
    "  vmovss %xmm0, (%rsp)\n"
    "  call pace_pre\n"
    "  vmovss (%rsp), %xmm0\n"
    "  call Sg_MainLoop\n"
    "  call pace_post\n"
    "  add $0x18, %rsp\n"
    "  ret\n"
#endif
    ".globl flip_entry\n"
    "flip_entry:\n"
    "  xor %esi, %esi\n"
    "  jmp sceVideoOutSetFlipRate\n"
    ".text\n");

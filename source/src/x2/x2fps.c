// FFX-2 PS4 60 fps runtime (CUSA01244 v1.01, ffx2_phyreApp.elf). Port of ref/FFX-60fps/src/x2, modelled on
// src/ffx60.c (the FFX runtime). Linked by src/x2/x2fps.ld into padding of the game's text segment and shipped as XML
// patch lines by tools/x2/build_x2.py. UNTESTED ON HARDWARE. Addresses and evidence: analysis/x2/PLAN_X2.md.
//
// No writable sections: all state is one malloc'd `struct state`; its pointer sits in the 200-byte slack between the
// end of the game's bss and its 16 KB page end (`gp`, valid when gp_magic == MAGIC).
//
// Threads: the game thread runs pace_pre() / pace_post() around every Sg_MainLoop pass and is the ONLY writer of log
// lines. log_thread() only drains the ring to a file and a TCP socket and reports through fields of the state.
#include <stdarg.h>

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef signed char s8; typedef short s16; typedef int s32; typedef long long s64; typedef __SIZE_TYPE__ size_t;

#ifndef VERSION
#define VERSION "?"
#endif

#pragma GCC visibility push(hidden)
// ---- game imports (PLT stubs; addresses generated into build/x2/imports.ld)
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

// ---- game data
extern volatile u32 game_flip_rate;      // what the game asked for: 0 = 60 Hz, 1 = 30 Hz
extern volatile s32 game_backlog;
extern volatile u8  game_exec;           // 1 = run logic, 0 = draw only
extern u8* volatile game_video;          // video state; +0x754 = VideoOut handle
extern volatile s32 game_map;            // map id (PC 0x00D61748); 0x17 = title
extern volatile s32 game_magic_id, game_magic_on;     // current magic / event id, valid when magic_on != -1
extern volatile s32 game_menu_up, game_menu_up2;      // PS2-layer menu in progress (PC 0x016BC55C / 560, order open)
extern volatile s32 game_menu_req;       // requested menu mode, -1 = none (PC 0x00DF6870)
extern volatile s32 game_sync_mode;      // 1 = SyncData voice timeline running (PC 0x00DF6508)

// ---- config, written by the XML patch's own lines. volatile: written after compilation, must not be folded away.
#define CFG __attribute__((section(".cfg"), used)) const volatile
#ifndef X2_RELEASE
CFG char cfg_host[16] = {0};             // PC address for the TCP log
#endif
CFG u8 cfg_stock = 0;                    // "60 fps off": stock 30 Hz pacing, log stays on
CFG u8 cfg_nohold = 0;                   // "menu holds off": menus / title / SyncData scenes at 60 Hz too
#define HOST ((const char*)cfg_host)
#define LOG_PORT 50060                   // same port as the FFX runtime: tools/loglisten.py receives either game
#define LOG_FILE "/data/ffx2_60.log"

// ---- state
#define MAGIC 0x3158305632584646ull      // "FFX2V0X1"
#define RING  (256u * 1024u)
enum { K_STOCK, K_LOGIC, K_DRAW, K_CATCHUP, K_N };
enum { H_N = 6 };                        // frame-time buckets: <13.3, <20, <26.7, <40, <60, >=60 ms
enum { HOLD_MENU = 1, HOLD_TITLE = 2, HOLD_SYNC = 4, HOLD_USER = 8, HOLD_FX = 16 };

struct cam; struct act;
#ifdef X2_LIMB
struct lim;
#endif
#ifdef X2_UI
struct ui;
#endif
#ifdef X2_BLINK
struct blk;
#endif
#ifdef X2_PPP
struct ppp;
#endif
#ifdef X2_OPU
struct opu;
#endif
#ifdef X2_FAMX
struct famx;
#endif
#ifdef X2_OPT
struct opt;
#endif
struct state {
    u64 t0, last, report_t, passes;
    u32 flip_rate; s32 map, magic; u32 hold;          // last seen, for change lines
    u32 cnt[K_N], hist[H_N];
    u64 dt_sum; u32 dt_n, dt_min, dt_max;
    char* ring;
    volatile u64 head;                                // bytes ever written (game thread)
    u64 cur_file, cur_net;                            // bytes consumed (log thread)
    volatile s32 fd, sock, file_err, net_err, net_state, net_seen;   // log thread -> game thread
    s32 file_reported, net_shown, net_shown_seen;
    volatile u64 dropped; u64 dropped_shown;
    u8  thr[64];
    s32 kind;                                         // kind of the current pass
#ifdef X2_CAM
    struct cam* cam;
#endif
#ifdef X2_ACT
    struct act* act;
#endif
#ifdef X2_LIMB
    struct lim* lim;
#endif
#ifdef X2_UI
    struct ui* ui;
#endif
#ifdef X2_BLINK
    struct blk* blk;
#endif
#ifdef X2_PPP
    struct ppp* ppp;
#endif
#ifdef X2_OPU
    struct opu* opu;
#endif
#ifdef X2_FAMX
    struct famx* famx;
#endif
#ifdef X2_FIX
    u8* rb; u8 rb_taken, l5_saved, l5_cleared, clk3_taken; s32 clk3[2];
    u32 fc_before; volatile s32 fc_logic;             // MAG-009: tick-rate frame counter for magic modules
    u32 n_rb, n_l5, n_m8skip, n_m8run, n_padskip, n_padrun, n_fade, n_clk3;      // per second
#endif
#ifdef X2_RC
    void* rc;
#endif
#ifdef X2_MESH
    u32 n_mesh[2], mesh_total[2];
#endif
#ifdef X2_STAMP
    u8* st_fn; u8* st_at; s32 st_id;
#endif
#ifdef X2_KEEP
    u8* kp_fn; u8* kp_at; s32 kp_id; u32 n_keep;
#endif
#ifdef X2_NODES
    struct nd* nd;
#endif
#ifdef X2_OPT
    struct opt* opt;
#endif
};
extern struct state* gp;
extern volatile u64 gp_magic;
#define g (*gp)

// ---- logging (game thread only)
#ifdef X2_RELEASE                    // release build: no log. The arguments still run (two of them set the flip rate).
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

__attribute__((format(printf, 1, 2), noinline))
static void logf(const char* fmt, ...) {
    if (!g.ring) return;
    char buf[400];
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

// ---- log thread: ring -> file and TCP
#define COLD_BEGIN _Pragma("clang attribute push(__attribute__((minsize)), apply_to = function)")
#define COLD_END   _Pragma("clang attribute pop")
#ifndef X2_RELEASE
COLD_BEGIN
static int net_connect(void) {
    int s = sceNetSocket("ffx2log", 2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 0);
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

#ifdef X2_RC
static void rc_poll(int sock);
#endif
static void* log_thread(void* arg) {
    (void)arg;
    int fd = sceKernelOpen(LOG_FILE, 0x1 | 0x200 | 0x400 /*O_WRONLY|O_CREAT|O_TRUNC*/, 0666);
    if (fd < 0) g.file_err = fd; else g.fd = fd;
    // cfg_host is its own patch entry and may be written after the runtime started: look at it on every round.
    int net = 0; u32 retry = 0;
    for (;;) {
        if (g.fd >= 0 && drain(&g.cur_file, sink_file) < 0) { g.file_err = -3; g.fd = -1; }
        if (!net && cfg_host[0] != 0) { net = 1; sceNetInit(); }
        if (net) {
            if (g.sock < 0 && retry == 0) {
                int s = net_connect();
                if (s >= 0) { g.sock = s; g.net_state = 1; g.net_seen++; }
                else { g.net_state = 2; retry = 30; }            // 3 s
            } else if (retry) retry--;
            if (g.sock >= 0 && drain(&g.cur_net, sink_net) < 0) {
                sceNetSocketClose(g.sock); g.sock = -1; g.net_state = 3; retry = 30;
            }
#ifdef X2_RC
            if (g.sock >= 0) rc_poll(g.sock);
#endif
        }
        sceKernelUsleep(100000);
    }
    return 0;
}
COLD_END
#endif

#if defined(X2_CAM) || defined(X2_ACT)
#include "x2math.c"
#endif
#ifdef X2_CAM
#include "x2cam.c"
#endif
#ifdef X2_ACT
#include "x2act.c"
#endif
#ifdef X2_LIMB
static s32 magic_id(void);
#include "x2limb.c"
#endif
#ifdef X2_BLINK
static int blk_pass(void);
#ifndef X2_LIMB
static s32 magic_id(void);
#endif
#endif
#ifdef X2_FIX
#include "x2fix.c"
#endif
#ifdef X2_UI
#include "x2ui.c"
#endif
#ifdef X2_BLINK
#include "x2blink.c"
#endif
#ifdef X2_PPP
#include "x2ppp.c"
#endif
#ifdef X2_OPU
#include "x2opu.c"
#endif
#ifdef X2_FAMX
#include "x2famx.c"
#endif

#ifdef X2_OPT
#include "x2opt.c"
#endif

// ---- pacing
static s32 video_handle(void) {
    u8* v = game_video;
    return v ? *(volatile s32*)(v + 0x754) : -1;
}
static int flip_wanted(void) { return g.hold ? (game_flip_rate ? 1 : 0) : 0; }    // 60 Hz unless a hold is on

// SetFlipInterval (0xfb5d0) stores the game's request in game_flip_rate, then jumps here instead of the import.
int flip_hook(int handle, int rate) {
    (void)rate;
    return sceVideoOutSetFlipRate(handle, gp_magic == MAGIC ? flip_wanted() : 0);
}

#ifdef X2_NODES
static int nodes_stock(void);
#endif
// Scenes that step once per host frame (or on the wall clock) run at the stock rate (PC MENU-001, TITLE-001, CLK-013).
static u32 holds(void) {
    u32 h = 0;
    if (cfg_stock) h |= HOLD_USER;
#ifdef X2_OPT
    if (op_30()) h |= HOLD_USER;                      // Config menu: Frame Rate 30 FPS
#endif
    if (!cfg_nohold) {
        if (game_menu_up || game_menu_up2 || game_menu_req != -1) h |= HOLD_MENU;
        if (game_map == 0x17) h |= HOLD_TITLE;
        if (game_sync_mode == 1) h |= HOLD_SYNC;
    }
#ifdef X2_NODES
    if (nodes_stock()) h |= HOLD_FX;
#endif
    return h;
}
static s32 magic_id(void) { return game_magic_on == -1 ? -1 : game_magic_id; }

#ifdef X2_MESH
#include "x2mesh.c"
#endif
#ifdef X2_STAMP
#include "x2stamp.c"
#endif
#ifdef X2_NODES
#include "x2nodes.c"
#endif
#ifdef X2_KEEP
#include "x2keep.c"
#endif
#ifdef X2_HOLD
#include "x2hold.c"
#endif
#ifdef X2_RC
#include "x2rc.c"
#endif

COLD_BEGIN
static void init(u64 now) {
    struct state* s = (struct state*)malloc(sizeof(struct state));
    if (!s) return;
    memset(s, 0, sizeof *s);
    gp = s;
    g.t0 = g.report_t = now;
    g.fd = g.sock = -1;
    g.flip_rate = 0xffffffffu; g.map = g.magic = 0x7fffffff;
    g.dt_min = 0xffffffffu;
#ifndef X2_RELEASE
    g.ring = (char*)malloc(RING);
#endif
    __asm__ volatile("" ::: "memory");
    gp_magic = MAGIC;                    // from here on flip_hook may use the state
#ifndef X2_RELEASE
    logf("ffx2-60 " VERSION " runtime up: state %p (%u bytes), ring %p, log host '%s'", (void*)s, (u32)sizeof *s, (void*)g.ring, HOST);
#endif
#ifdef X2_CAM
    cam_init();
#endif
#ifdef X2_ACT
    act_init();
#endif
#ifdef X2_LIMB
    lim_init();
#endif
#ifdef X2_FIX
    fix_init();
#endif
#ifdef X2_UI
    ui_init();
#endif
#ifdef X2_BLINK
    blk_init();
#endif
#ifdef X2_PPP
    ppp_init();
#endif
#ifdef X2_OPU
    opu_init();
#endif
#ifdef X2_FAMX
    famx_init();
#endif
#ifdef X2_OPT
    opt_init();
#endif
#ifdef X2_RC
    rc_init();
#endif
    // A patch switched on after boot misses the game's own start-up call, so ask for 60 Hz here once.
    s32 h = video_handle();
    if (h >= 0) logf("flip rate: forced 60 Hz at start (%#x)", sceVideoOutSetFlipRate(h, 0));
    else logf("flip rate: no video handle yet, waiting for the game's own call");
#ifndef X2_RELEASE
    if (g.ring) {
        int r = scePthreadCreate(g.thr, 0, log_thread, 0, "ffx2_60_log");
        if (r < 0) logf("log thread: scePthreadCreate failed %#x", r);
    }
#endif
}

static void report(u64 now) {
    u32 avg = g.dt_n ? (u32)(g.dt_sum / g.dt_n) : 0;
    logf("1s: passes %u logic %u draw %u catchup %u stock %u | dt avg %u.%02u min %u.%02u max %u.%02u ms | "
         "<13 %u <20 %u <27 %u <40 %u <60 %u >=60 %u | game %s Hz map %d magic %d hold %#x",
         g.dt_n, g.cnt[K_LOGIC], g.cnt[K_DRAW], g.cnt[K_CATCHUP], g.cnt[K_STOCK],
         avg / 1000, avg % 1000 / 10, g.dt_min / 1000, g.dt_min % 1000 / 10, g.dt_max / 1000, g.dt_max % 1000 / 10,
         g.hist[0], g.hist[1], g.hist[2], g.hist[3], g.hist[4], g.hist[5],
         g.flip_rate ? "30" : "60", game_map, magic_id(), g.hold);
#ifdef X2_CAM
    cam_report();
#endif
#ifdef X2_ACT
    act_report();
#endif
#ifdef X2_LIMB
    lim_report();
#endif
#ifdef X2_FIX
    fix_report();
#endif
#ifdef X2_UI
    ui_report();
#endif
#ifdef X2_BLINK
    blk_report();
#endif
#ifdef X2_PPP
    ppp_report();
#endif
#ifdef X2_OPU
    opu_report();
#endif
#ifdef X2_FAMX
    famx_report();
#endif
#ifdef X2_MESH
    mesh_report();
#endif
#ifdef X2_KEEP
    keep_report();
#endif
#ifdef X2_NODES
    nodes_report();
#endif
#ifdef X2_OPT
    opt_report();
#endif
    for (int i = 0; i < K_N; i++) g.cnt[i] = 0;
    for (int i = 0; i < H_N; i++) g.hist[i] = 0;
    g.dt_sum = 0; g.dt_n = 0; g.dt_min = 0xffffffffu; g.dt_max = 0;
    g.report_t = now;
}

static void change_lines(u32 rate) {
    if (rate != g.flip_rate) {
        logf("game asks %s Hz (map %d magic %d)", rate ? "30" : "60", game_map, magic_id());
        g.flip_rate = rate;
    }
    if (game_map != g.map || magic_id() != g.magic) {
        g.map = game_map; g.magic = magic_id();
        logf("map %d (%#x) magic %d", g.map, g.map, g.magic);
    }
#ifndef X2_RELEASE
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
    u64 dr = g.dropped;
    if (dr != g.dropped_shown) { logf("log: %llu bytes dropped (ring full)", dr); g.dropped_shown = dr; }
#endif
}
COLD_END

void pace_pre(void) {
    u64 now = sceKernelGetProcessTime();
    if (gp_magic != MAGIC) {
        init(now);
        if (gp_magic != MAGIC) return;                // no memory: the game runs unpaced (all passes as it set them)
    }
    g.passes++;

    u32 rate = game_flip_rate, hold = holds();
#ifdef X2_OPT
    int fast = spd_active() && !(hold & (HOLD_MENU | HOLD_TITLE | HOLD_SYNC));
    if (fast) hold = 0;                               // battle speed: 60 passes, each one a tick
#endif
    if (hold != g.hold) {
        int was = flip_wanted();
        logf("hold %#x -> %#x (menu %d/%d req %#x, map %d, sync %d): %s", g.hold, hold, game_menu_up, game_menu_up2,
             game_menu_req, game_map, game_sync_mode, hold ? "stock pacing" : "60 Hz");
        g.hold = hold;
        if (flip_wanted() != was) { s32 h = video_handle(); if (h >= 0) sceVideoOutSetFlipRate(h, flip_wanted()); }
    }
    // While the game wants 30 Hz, alternate logic and draw-only passes; a catch-up pass (backlog > 1) is always a logic
    // pass; under a hold, or when the game itself wants 60 Hz, every pass is a logic pass (stock).
    int kind;
    if (hold || rate == 0)     { game_exec = 1; kind = K_STOCK; }
    else if (game_backlog > 1) { game_exec = 1; kind = K_CATCHUP; }
    else { u8 e = game_exec == 1 ? 0 : 1; game_exec = e; kind = e ? K_LOGIC : K_DRAW; }
#ifdef X2_OPT
    if (fast) { game_exec = 1; kind = K_STOCK; }
#endif
    g.kind = kind;
    g.cnt[kind]++;
#ifdef X2_CAM
    cam_pre(kind);
#endif
#ifdef X2_ACT
    act_pre(kind);
#endif
#ifdef X2_LIMB
    lim_pre(kind);
#endif
#ifdef X2_FIX
    fix_pre(kind);
#endif
#ifdef X2_BLINK
    blk_pre(kind);
#endif
#ifdef X2_FAMX
    famx_pre();
#endif
#ifdef X2_STAMP
    stamp_pre(kind);
#endif

    if (g.last) {
        u64 dt = now - g.last;
        u32 d = dt > 0xffffffffu ? 0xffffffffu : (u32)dt;
        g.dt_sum += d; g.dt_n++;
        if (d < g.dt_min) g.dt_min = d;
        if (d > g.dt_max) g.dt_max = d;
        g.hist[d < 13333 ? 0 : d < 20000 ? 1 : d < 26667 ? 2 : d < 40000 ? 3 : d < 60000 ? 4 : 5]++;
    }
    g.last = now;
    change_lines(rate);
#ifdef X2_OPT
    opt_tick();
#endif
    if (now - g.report_t >= 1000000) report(now);
#ifdef X2_RC
    rc_tick();
    rc_dpre(kind);
#endif
}

void pace_post(void) {
    if (gp_magic != MAGIC) return;
#ifdef X2_RC
    rc_dpost();
#endif
#ifdef X2_FIX
    fix_post();
#endif
#ifdef X2_CAM
    cam_post();
#endif
#ifdef X2_ACT
    act_post();
#endif
#ifdef X2_LIMB
    chr_post();
#endif
#ifdef X2_UI
    ui_post();
#endif
#ifdef X2_BLINK
    blk_post();
#endif
}
#pragma GCC visibility pop

// ---- entry stub, patched in by tools/x2/build_x2.py: the backlog runner's `call Sg_MainLoop` (0x33adec) calls here.
#ifndef X2_HOSTTEST
__asm__(
    ".section .text.entry,\"ax\",@progbits\n"
    ".globl pace_entry\n"
    "pace_entry:\n"
#ifdef X2_OPT
    "  jmp pace_run\n"                      // x2opt.c: extra passes of the battle speed, then the normal pass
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
    ".text\n");
#endif

// test6, group X2_BLINK: things that were drawn on every second frame only. Ports of PC MAG-008-PASS, TASK-001, HD-001.
// Evidence for every address: analysis/x2/PLAN_X2.md.
#pragma clang section text=".cave2"
#include "x2famlist.h"                   // fam_bits: module numbers of the two passed families (tools/x2/x2mods.py)

int  task_create(const void* fn, int a1, int a2, int life);      // 0x382490, task group 0x60
void hd_models_first(void);              // 0x1163d0: clears the HD renderer's pass-order flag (hd+0x1c890)
CFG u8 cfg_nopass = 0;                   // "effect blink lists off"
#ifdef X2_HOLD
CFG u8 cfg_nohold2;                                  // x2hold.c
#endif
CFG u8 cfg_nodrawfix = 0;                // "script draw blink fix off": TASK-001 and HD-001
enum { TASK_MAX = 32, CHAIN_US = 500000 };

struct blk {
    s32 mod; u8 pass, own, nochain;                  // module loaded now: its number (-1 none), passed, passed by itself
    u64 chain_until;
    struct { const void* fn; s32 a1, a2; } task[TASK_MAX]; u32 n_task, overflow;
    u32 hd_cur, hd_prev;
    u32 n_pass, n_replay, n_fail, n_hd;              // per second
#ifdef X2_HOLD
    u64 xt[TASK_MAX * 3]; u32 n_xt, n_xdone, n_xreplay;       // struct xtask
#endif
#ifdef X2_OPU
    u8 listed, chain_listed;                         // module from the number list, or chained from one (PC "list profile")
#endif
};
#define BK (*g.blk)

// ---- MAG-008-PASS: modules that draw parts of their effect right after their update need the dispatch on every pass.
// They step only while the exec flag is set. One module is loaded at a time (loader slot 0xecd9c4), so following the
// game's current module once per pass sees every load and unload.
static int in_pass_list(s32 id) {
    switch (id) { case 885: case 937: case 906: case 212: case 330: case 386: case 283: return 1; default: return 0; }
}
static void mod_follow(void) {
    s32 id = magic_id();
    if (id == BK.mod) return;
    if (BK.mod >= 0 && BK.pass) BK.chain_until = BK.own && !BK.nochain ? g.last + CHAIN_US : 0;
    int listed = id >= 0 && in_pass_list(id), own = listed || (id >= 0 && id < 1024 && fam_bits[id >> 3] >> (id & 7) & 1);
    int chained = id >= 0 && !own && g.last < BK.chain_until;
#ifdef X2_OPU
    if (BK.mod >= 0 && BK.pass) BK.chain_listed = BK.listed;
    BK.listed = (u8)(listed || (chained && BK.chain_listed));
#endif
    BK.mod = id; BK.own = (u8)own; BK.pass = (u8)(own || chained); BK.nochain = id == 386 || id == 283;
    if (BK.pass) logf("effect %d: dispatch runs on every pass while loaded (%s)", id, listed ? "listed" : own ? "family" : "chained");
}
#ifdef X2_OPU
static int blk_list_active(void) { return gp_magic == MAGIC && g.blk && !cfg_nopass && BK.pass && BK.listed; }
#endif
static int blk_pass(void) {                          // asked by mag_dispatch_hook on draw-only passes
    if (!g.blk || cfg_nopass || !BK.pass) return 0;
    BK.n_pass++;
    return 1;
}

// ---- TASK-001: draw tasks that a battle script queues for one pass are queued again on the next draw-only pass
int task_hook(const void* fn, int a1, int a2, int life) {
    if (gp_magic == MAGIC && g.blk && g.kind == K_LOGIC && life == 1 && !cfg_nofix && !cfg_nodrawfix) {
        if (BK.n_task < TASK_MAX) { BK.task[BK.n_task].fn = fn; BK.task[BK.n_task].a1 = a1; BK.task[BK.n_task++].a2 = a2; }
        else BK.overflow++;
    }
    return task_create(fn, a1, a2, life);
}
// ---- HD-001: effects ask for "models first" from their logic step only; keep the order on the draw-only pass
void hd_order_hook(void) {
    if (gp_magic == MAGIC && g.blk) BK.hd_cur++;
    hd_models_first();
}

#ifdef X2_HOLD
// ---- TASK (test15): the other commands of the effect scripts that queue a one-pass draw task (0x80 screen colour in four layers, 0xab, 0x45,
// 0x4d, 0x10e, one of 0x3b1dd0) and two map draws queued by the tick (0x51d2f0, 0x51d070). Their code is held on draw-only passes, so
// the picture was missing on every second frame. A script stream that does run again there queues it itself: then not twice.
typedef int task_fn(const void*, int, int, int);
int task_create0(const void*, int, int, int); int task_create1(const void*, int, int, int); int task_create2(const void*, int, int, int);
struct xtask { task_fn* mk; const void* fn; s32 a1, a2; };
#define XT ((struct xtask*)BK.xt)
static __attribute__((noinline, minsize)) int xtask(task_fn* mk, const void* fn, int a1, int a2, int life) {
    if (gp_magic == MAGIC && g.blk && life == 1 && !cfg_nofix && !cfg_nohold2) {
        if (g.kind == K_LOGIC) {
            if (BK.n_xt < TASK_MAX) { XT[BK.n_xt].mk = mk; XT[BK.n_xt].fn = fn; XT[BK.n_xt].a1 = a1; XT[BK.n_xt++].a2 = a2; }
            else BK.overflow++;
        } else if (g.kind == K_DRAW)
            for (u32 i = 0; i < BK.n_xdone; i++) if (XT[i].mk == mk && XT[i].fn == fn && XT[i].a1 == a1 && XT[i].a2 == a2) return 0;
    }
    return mk(fn, a1, a2, life);
}
int xtask0(const void* fn, int a1, int a2, int life) { return xtask(task_create0, fn, a1, a2, life); }
int xtask1(const void* fn, int a1, int a2, int life) { return xtask(task_create1, fn, a1, a2, life); }
int xtask2(const void* fn, int a1, int a2, int life) { return xtask(task_create2, fn, a1, a2, life); }
int xtask3(const void* fn, int a1, int a2, int life) { return xtask(task_create, fn, a1, a2, life); }
static __attribute__((noinline, minsize)) void xtask_pre(int kind) {
    BK.n_xdone = 0;
    if (kind == K_DRAW && !cfg_nofix && !cfg_nohold2) {
        for (u32 i = 0; i < BK.n_xt; i++) if (XT[i].mk(XT[i].fn, XT[i].a1, XT[i].a2, 1) < 0) BK.n_fail++; else BK.n_xreplay++;
        BK.n_xdone = BK.n_xt;
    }
    BK.n_xt = 0;
}
#endif
static void blk_pre(int kind) {
    if (!g.blk) return;
    mod_follow();
#ifdef X2_HOLD
    xtask_pre(kind);
#endif
    if (kind == K_DRAW && !cfg_nofix && !cfg_nodrawfix)
        for (u32 i = 0; i < BK.n_task; i++) {
            if (task_create(BK.task[i].fn, BK.task[i].a1, BK.task[i].a2, 1) < 0) BK.n_fail++; else BK.n_replay++;
        }
    BK.n_task = 0;
    BK.hd_prev = BK.hd_cur; BK.hd_cur = 0;
}
static void blk_post(void) {
    if (!g.blk || g.kind != K_DRAW || cfg_nofix || cfg_nodrawfix) return;
    if (!BK.hd_cur && BK.hd_prev) { hd_models_first(); BK.n_hd++; }      // before the frame render (0x107110)
}

COLD_BEGIN
static void blk_init(void) {
    struct blk* b = (struct blk*)malloc(sizeof *b);
    if (!b) { logf("blink fixes: NO MEMORY, off"); return; }
    memset(b, 0, sizeof *b);
    b->mod = -1;
    int s = svc_patch(0xebc, (const void*)hd_models_first, (const void*)hd_order_hook);
    g.blk = b;
    logf("blink fixes: effect lists %s, script draws and pass order %s (service slot %d)", cfg_nopass ? "off" : "on",
         cfg_nofix || cfg_nodrawfix ? "off" : "on", s);
}
static void blk_report(void) {
    if (!g.blk) return;
#ifdef X2_HOLD
    if (BK.n_xreplay) logf("1s one-pass draws again: %u", BK.n_xreplay);
    BK.n_xreplay = 0;
#endif
    if (BK.n_pass || BK.n_replay || BK.n_fail || BK.n_hd || BK.overflow)
        logf("1s blink: effect %d dispatch on draw-only passes %u | script draws again %u failed %u lost %u | pass order kept %u",
             BK.mod, BK.n_pass, BK.n_replay, BK.n_fail, BK.overflow, BK.n_hd);
    BK.n_pass = BK.n_replay = BK.n_fail = BK.n_hd = BK.overflow = 0;
}
COLD_END
#undef BK
#pragma clang section text=""

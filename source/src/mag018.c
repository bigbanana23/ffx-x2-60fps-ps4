// MAG-018 (2026-12-20): family-E magic modules' stale exec-pause cache (needs --magmods).
//
// Included in ffx60.c only when built with `tools/build.py --mag018` (defines FFX60_MAG018).
// Family-E modules (130 of the 580 FFX magic PRX, table src/mag018_tab.h from tools/an_fame.py) store (exec == 0)
// from their draw into the game's particle pause flag (through a pointer variable) and, in the cached form, into a
// module global their update reads. With the summon fix (MAG-008, update skipped on draw-only passes) the update
// always runs right after a draw-only draw, reads "paused" and never advances: Ixion's summon (magic_0070) soft-locks
// with the camera on the water (seen 2026-12-20, as PC). So MAG-008 is suspended while a family-E module is loaded
// (m18_keep): its update runs on both passes. Left alone, the cache a logic pass's draw leaves (0) let the update
// advance on the NEXT draw-only pass, and the draw-only draw's 1 paused it on the logic pass: the module ran half a
// frame out of step with the world, and Ixion's sphere (scene graph placed by effect units in the update) jumped
// ~240 px every frame (A-B-A flicker 345 frames, stock 0; 2026-12-20). Phase fix (default): at the start of a logic
// pass a cache (and pause flag) at 1 is set to 0, at the start of a draw-only pass the cache is set to 1, so the
// update advances on logic passes only, as at stock. Ixion: 0 flicker, 764 ticks (stock 767). PC-style reset with
// the dispatch skipped (old test option) lost the lightning on draw-only frames: dropped.
// Option "family-E phase fix off" = the old out-of-step pacing. Modules are registered at their start call (magmods.c: magic id -> table entry, base = start fn - start offset,
// checked by 8 code bytes) and forgotten at MagicFile Unload. Off with "speed fixes off" or "family-E pause fix off".
// Log `mag018: module N family E at 0x..`, `1s mag018: summon fix suspended N | cache resets N flag resets N`.
#pragma clang section text=".cave2" rodata=".cave2.ro"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom18 = 0;    // "family-E pause fix off" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_m18phoff = 0; // "family-E phase fix off" option

struct __attribute__((packed)) m18_ent { u16 id; u32 start : 24, cache : 24, ptr : 24, chk : 24; };   // packed: cave 2 is full
#include "mag018_tab.h"
// STAMP (2026-12-22): these modules count a frame stamp byte up once per draw and their scene walks skip objects whose
// own byte +0x32 equals it (done this pass). New objects start at +0x32 = 0xff, so one made in the pass whose stamp is
// 0xff misses its first step. At stock that is pass 255 of a cast (after the end of Holy); with two passes per tick it
// comes twice as early if logic passes have odd stamps: Holy (146) made a trail there, polled its unset handle on the
// next tick and crashed (module+0x86d4, about 1 cast in 3 at 60 fps, 0 of 9 at stock, always 6.2-6.6 s in). The value 0xff is skipped: a stamp at
// 0xfe is set to 0xff before the pass, so the module's own count makes it 0.
#include "mag018_stamp.h"
#define M18_N (int)(sizeof m18_tab / sizeof m18_tab[0])
static const u8 m18_chk[8] = {0x85, 0xc0, 0x0f, 0x94, 0xc0, 0x0f, 0xb6, 0xc0};

static int m18_ok(const u8* p) { for (int i = 0; i < 8; i++) if (p[i] != m18_chk[i]) return 0; return 1; }

// magmods.c mm_start, game thread, right after the module's start call
static void m18_add(s32 id, u8* fn) {
    int k;
    for (k = 0; k < M18_N && m18_tab[k].id != id; k++) {}
    if (k == M18_N || !fn) return;
    u8* b = fn - m18_tab[k].start;
    if (((u64)b & 0x3fff) || !m18_ok(b + m18_tab[k].chk)) return;
    for (int i = 0; i < 4; i++) if (g.m18_base[i] == b) { g.m18_ent[i] = (s16)k; return; }
    int s = g.m18_next++ & 3;
    g.m18_base[s] = b; g.m18_ent[s] = (s16)k; g.m18_log = (s16)(k + 1);
    g.m18_st[s] = 0;
    for (u32 i = 0; i < sizeof m18_stamp / sizeof m18_stamp[0]; i++)
        if (m18_stamp[i].id == id) g.m18_st[s] = b + m18_stamp[i].at;
}

// MagicFile Unload 0x5a4460 (its 3 callers jump/call here): the module goes away inside, so forget every tracked
// module first (MagicFile holds one module at a time; reading an unloaded module's code faults, seen 2026-12-20).
int mf_unload(void);
int m18_unload(void) {
    for (int i = 0; i < 4; i++) g.m18_base[i] = 0;
#ifdef FFX60_MAG031
    g.m31_base = 0;
#endif
#ifdef FFX60_MAG027
    g.m27_base = 0; g.m27_nsaved = 0;            // flags hidden this pass belong to the module going away
#endif
    return mf_unload();
}

static void m18_pre(int kind) {
    if (g.m18_log) {
        int k = g.m18_log - 1; g.m18_log = 0;
        u8* b = 0;
        for (int i = 0; i < 4; i++) if (g.m18_base[i] && g.m18_ent[i] == k) b = g.m18_base[i];
        logf("mag018: module %d family E%s at %p", m18_tab[k].id, m18_tab[k].cache ? "" : " (direct)", b);
    }
    if (cfg_m18phoff || cfg_nofix || cfg_nom18) return;
    for (int i = 0; i < 4; i++) {
        u8* b = g.m18_base[i];
        if (!b) continue;
        const struct m18_ent* e = &m18_tab[g.m18_ent[i]];
        if (!m18_ok(b + e->chk)) { g.m18_base[i] = 0; continue; }
        if (g.m18_st[i] && *g.m18_st[i] == 0xfe) {
            *g.m18_st[i] = 0xff;
            logf("mag018: module %d stamp 0xff skipped (%s pass)", e->id, kind == K_DRAW ? "draw-only" : "logic");
        }
        s32* pf = *(s32**)(b + e->ptr);
        if (kind == K_DRAW) {                   // phase mode: the draw-only pass's update sees "paused"
            if (e->cache) { s32* c = (s32*)(b + e->cache); if (*c != 1) { *c = 1; g.n_m18c++; } }
            continue;
        }
        if (e->cache) {
            s32* c = (s32*)(b + e->cache);
            if (*c != 1) continue;
            *c = 0; g.n_m18c++;
        }
        if (pf && *pf == 1) { *pf = 0; g.n_m18p++; }
    }
}

// mag_dispatch_hook (ffx60.c): while a family-E module is loaded the summon fix (MAG-008) is suspended: their update
// submits what they draw, so skipping it on draw-only passes lost the lightning there (A-B flicker, 2026-12-20).
// Pacing comes from the cache (phase fix in m18_pre).
static int m18_keep(void) {
    if (cfg_nofix || cfg_nom18) return 0;
    for (int i = 0; i < 4; i++) if (g.m18_base[i]) { g.n_m18k++; return 1; }
    return 0;
}

static void m18_report(void) {
    if (g.n_m18c || g.n_m18p || g.n_m18k)
        logf("1s mag018: summon fix suspended %u | cache resets %u flag resets %u", g.n_m18k, g.n_m18c, g.n_m18p);
    g.n_m18c = g.n_m18p = g.n_m18k = 0;
}

#pragma clang section text="" rodata=""

#ifdef FFX60_CAMDBG
// debug (Ixion): family-E cache and pause flag as each pass starts (left by the previous pass's draw)
static void m18_dbg(int kind) {
    static const char kc[] = "SLDC";
    if (g.cam && g.cam->dk[0] >= 40) return;
    for (int i = 0; i < 4; i++) {
        u8* b = g.m18_base[i];
        if (!b) continue;
        const struct m18_ent* e = &m18_tab[g.m18_ent[i]];
        s32* pf = *(s32**)(b + e->ptr);
        if (g.cam) g.cam->dk[0]++;
        logf("m18 %c id %d cache %d flag %d", kc[kind & 3], e->id, e->cache ? *(s32*)(b + e->cache) : -1, pf ? *pf : -1);
    }
}
#endif

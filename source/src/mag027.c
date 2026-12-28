// MAG-027 (2026-12-20): magic-module event timelines (48 PS4 PRX, table src/mag027_tab.h from tools/an_evt.py;
// e.g. Kimahri's Doom magic_0188, magic_0539). The module's draw walks an event list (PS4 magic_0539 +0x7ff0): an
// event starts (callback +8 of its 0x28-byte record) when the list clock equals its start tick, and the clock only
// advances when the exec count (service +0x7e8) is non-zero. On a draw-only pass the clock has already moved to the
// next tick, so an event due there started in that draw and again on the next logic draw (PC: magic_0539's start
// fixed up a cached block twice and crashed; PS4 Doom ran 268 logic ticks vs 254 stock, 2026-12-20).
// On draw-only passes, events whose start tick equals the clock are hidden for the whole pass (flag cleared at
// pace_pre, put back at pace_post), so they start once, on the logic pass; running events step as before.
// Modules are registered at their start call (magmods.c, base = start fn - start offset) and forgotten at MagicFile
// Unload (mag018.c). Each list is checked before use: [list+0x110] must point at its event table.
// Counters (2026-12-22, tools/an_evctr.py, an_evhold.py -> src/mag027_hold.h): in 16 modules the events step ramps and frame
// counters of their own on every call without asking the exec count (351, move 6082: 302 logic ticks instead of 338);
// those words are put back after a draw-only pass.
// Needs --mag018 --magmods. Off with "speed fixes off" or "event timeline fix off".
// Log `mag027: module N event lists at 0x..`, `1s mag027: event starts held N`.
#pragma clang section text=".cave2" rodata=".cave2.ro"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom27 = 0;    // "event timeline fix off" option

struct __attribute__((packed)) m27_list { u32 list; u32 table : 24; };
struct m27_ent { u16 id, start; u8 first, n; };
#include "mag027_tab.h"
#include "mag027_hold.h"
#define M27_N (int)(sizeof m27_tab / sizeof m27_tab[0])
enum { M27_SAVE = 64, M27_BUF = 1000 * 0xd0 };
struct m27_sv { s32* flag[M27_SAVE]; s32 val[M27_SAVE]; u8* ob[2]; u32 on[2]; u8 buf[M27_BUF]; };
// 2026-12-23 (Blitzball blitzoff, 505): five modules draw nothing while the exec count is 0, so the effect was missing on
// draw-only passes. Service +0x7e8 is m27_exec: at that one check (m27_gates) it answers what the last logic pass got.
// Particle arrays of the timeline library step on every draw (m27_objs, 12 modules): put back after a draw-only pass.
int m27_exec_fn(void);                        // 0x33d4f0
int m27_exec(void) {
    int r = m27_exec_fn();
    if (__builtin_return_address(0) != g.m27_gate || !g.m27_base || cfg_nofix || cfg_nom27) return r;
    if (g.kind == K_DRAW) return g.m27_lx;
    return g.m27_lx = (u8)r;
}

static void m27_add(s32 id, u8* fn) {
    int k;
    for (k = 0; k < M27_N && m27_tab[k].id != id; k++) {}
    if (k == M27_N || !fn) return;
    u8* b = fn - m27_tab[k].start;
    if ((u64)b & 0x3fff) return;
    g.m27_base = b; g.m27_ent = (s16)k; g.m27_log = 1; g.m27_gate = 0; g.m27_lx = 0;
    for (int i = 0; i < (int)(sizeof m27_gates / 4); i++) if (m27_gates[i] >> 26 == (u32)k) g.m27_gate = b + (m27_gates[i] & 0x3ffffff);
}

static void m27_pre(int kind) {
    if (g.m27_log) {
        g.m27_log = 0;
        logf("mag027: module %d event lists %d at %p", m27_tab[g.m27_ent].id, m27_tab[g.m27_ent].n, g.m27_base);
    }
    g.m27_nsaved = 0;
    u8* b = g.m27_base;
    if (!b || cfg_nofix || cfg_nom27 || kind != K_DRAW) return;
    if (!g.m27_sv) g.m27_sv = malloc(sizeof(struct m27_sv));
    struct m27_sv* S = (struct m27_sv*)g.m27_sv;
    if (!S) return;
    S->on[0] = S->on[1] = 0;
    const struct m27_ent* e = &m27_tab[g.m27_ent];
    int held = 0;
    for (int l = 0; l < e->n; l++) {
        const struct m27_list* d = &m27_lists[e->first + l];
        u8* list = b + d->list;
        u8* ev = b + d->table;
        if (*(u8**)(list + 0x110) != ev || !*(s32*)(list + 8)) continue;
        if (!held) for (int i = 0; i < (int)(sizeof m27_hold / 4); i++) {      // counters the events step themselves
            if (m27_hold[i] >> 26 != (u32)g.m27_ent) continue;
            held = 1;
            S->flag[g.m27_nsaved] = (s32*)(b + (m27_hold[i] & 0x3ffffff)); S->val[g.m27_nsaved] = *S->flag[g.m27_nsaved]; g.m27_nsaved++;
        }
        if (!S->on[0]) for (u32 i = 0, at = 0, q = 0; i < sizeof m27_objs / 4 && q < 2; i++) {
            if (m27_objs[i] >> 26 != (u32)g.m27_ent) continue;
            u8* o = b + (m27_objs[i] & 0x3ffffff); u32 n = *(u32*)o * 0xd0; u8* p = *(u8**)(o + 8);
            if (!p || *(u32*)o > 1000 || at + n > M27_BUF) continue;
            memcpy(S->buf + at, p, n); S->ob[q] = p; S->on[q++] = n; at += n;
        }
        s32 clock = *(s32*)list, cnt = *(s32*)(list + 4);
        for (int i = 0; i < cnt && i < 32; i++) {
            s32* f = (s32*)(list + 0xc + 8 * i);
            if (!*f || *(s32*)(ev + 0x28 * i) != clock || g.m27_nsaved >= M27_SAVE) continue;
            S->flag[g.m27_nsaved] = f; S->val[g.m27_nsaved++] = *f;
            *f = 0;
        }
    }
    g.n_m27 += g.m27_nsaved;
}

static void m27_post(void) {
    struct m27_sv* S = (struct m27_sv*)g.m27_sv;
    if (S) for (int i = 0; i < g.m27_nsaved; i++) *S->flag[i] = S->val[i];
    if (S && S->on[0]) { memcpy(S->ob[0], S->buf, S->on[0]); memcpy(S->ob[1], S->buf + S->on[0], S->on[1]); S->on[0] = 0; }
    g.m27_nsaved = 0;
}

static void m27_report(void) {
    if (g.n_m27) logf("1s mag027: event starts held %u", g.n_m27);
    g.n_m27 = 0;
}
#pragma clang section text="" rodata=""

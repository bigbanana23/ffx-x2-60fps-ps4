// MAG-KEEP (2026-12-24): draw-walk nodes of 60 more spell files that step on every pass (tools/an_magleft.py finds them, tools/an_keeptab.py
// writes src/magkeep_tab.h). Included in magnodes.c; code and table live in cave 3. Biggest cases: the third projectile layout (record +0x570,
// Wakka's Reels 565 644 691-698 and 446 543-546 555-559: the ball flew at 2x), particle spawners (twice as many particles), particle arrays.
//   mn_sks  never draws: not called on draw-only passes
//   mn_kps  draws and steps: ranges r[] are put back after the call; counters up[] (offsets in r[0], `items` times `stride` apart) are
//           raised by 1 first, so nothing ends or fires; al = slot count of the particle allocator, 0 during the call: no new particles.
//           items 0: r[0] is a frame counter with a one-time event at value `stride`: that pass draws the frame before it.
struct __attribute__((packed)) mn_sk { u16 id; u32 draw : 24, head : 24, fn : 24; };
struct __attribute__((packed)) mn_rng { u32 kind : 8, p : 24; u16 off; u32 len : 24; };     // kind 1 address, 2 pointer at address, 3 the node's record
struct __attribute__((packed)) mn_kp { u16 id; u8 items; u32 draw : 24, head : 24, fn : 24, al : 24; u16 up[3], stride; struct mn_rng r[2]; };
#include "magkeep_tab.h"
#define MN_NSK (int)(sizeof mn_sks / sizeof mn_sks[0])
#define MN_NKP (int)(sizeof mn_kps / sizeof mn_kps[0])

static __attribute__((minsize)) void mn_keep(u8* n) {
    struct mn_swapped* s = mn_slot(n);
    if (!s->slot) return;
    void (*fn)(u8*) = (void (*)(u8*))s->game;
    const struct mn_kp* e = (const struct mn_kp*)s->e;
    u8* p[2]; u32 at = 0;
    struct m30* m = m30_get();
    if (!m) { fn(n); return; }
    for (int i = 0; i < 2; i++) {
        const struct mn_rng* r = &e->r[i];
        p[i] = r->kind == 3 ? *(u8**)(n + 0x28) : r->kind ? s->b + r->p : 0;
        if (r->kind == 2) p[i] = *(u8**)p[i];
        if (!p[i]) continue;
        p[i] += r->off;
        memcpy(m->buf + at, p[i], r->len); at += r->len;
    }
    if (p[0]) {
        if (!e->items && *(u32*)p[0] == e->stride) --*(u32*)p[0];
        for (int i = 0; i < e->items; i++)
            for (int j = 0; j < 3; j++) {
                s32* c = (s32*)(p[0] + e->up[j] + i * e->stride);
                if (e->up[j] != 0xffff && *c > 0) ++*c;
            }
    }
    s32* al = (s32*)(s->b + e->al); s32 slots = *al;
    if (e->al) *al = 0;
    fn(n);
    if (e->al) *al = slots;
    at = 0;
    for (int i = 0; i < 2; i++) if (p[i]) { memcpy(p[i], m->buf + at, e->r[i].len); at += e->r[i].len; }
    g.n_mn[3]++;
}

static __attribute__((noinline, minsize)) void* mn_row(struct mn_swapped* s, u8* draw, u8* head, u8* f) {     // wrapper for node function f, or 0
    for (int i = 0; i < MN_NSK; i++) {
        u8* b = draw - mn_sks[i].draw;
        if (f == b + mn_sks[i].fn && head == b + mn_sks[i].head) return (void*)mn_skip;
    }
    for (int i = 0; i < MN_NKP; i++) {
        u8* b = draw - mn_kps[i].draw;
        if (f == b + mn_kps[i].fn && head == b + mn_kps[i].head) { s->b = b; s->e = &mn_kps[i]; return (void*)mn_keep; }
    }
    return 0;
}

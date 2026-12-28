// Magic module node fixes (MAG-017 Meteor Strike, MAG-022 Hellfire; 2026-12-19).
//
// Included in ffx60.c only when built with `tools/build.py --magnodes` (defines FFX60_MAGNODES).
// PS4 cannot patch magic module code, so this works on module data only. The overlay dispatch 0x27a990 calls each
// battle slot's module object [obj+0x20] (pass 1, call 0x27aa3d -> mn_thunk, r12 = obj). In the common module template
// that is the draw entry: node walk(0) then walk(2) over the module's node list (next +8, state holder [n+0x10],
// state fn [holder+0x20], called with the node); the update entry walks level 1. Level-0/2 nodes therefore step on
// every pass at 60 fps. On draw-only passes, for a recognised module (bytes of its draw entry and of every node fn
// a rule names), the state fns those rules name are swapped for wrappers around the call and put back after it.
// Rules: DRIVER = call the module's record driver only (fn(base+a, [base+b])); SKIP = do nothing; MOVER = the
// thrown-object mover (record [n+0x28]): +0xf0..+0x3e0 saved, velocity +0x3a0 and step callback +0x3b8 cleared,
// called (draws), restored.
//   magic_0305 Meteor Strike (MAG-017, user-verified): draw node +0xbe0 (sound countdowns, move script 0x37a0, driver
//     0x5e10) -> DRIVER; throw mover +0x4140 -> MOVER.
//   magic_0307 Hellfire (MAG-022): rock +0x2ee0 -> SKIP (experiment: the PS4 rock inlines step and draw; option
//     "Hellfire rock skip off"), embers +0x3d50 and targets +0x4db0 -> SKIP (as PC), mover +0xa680 -> MOVER.
//     Needs option 3 (MAG-008, update skipped on draw-only passes) for the whole-spell timing.
// Off with "speed fixes off" or "magic node fixes off". Log `magnodes: module NNNN found ...`, `1s magnodes: ...`.
#pragma clang section text=".cave2" rodata=".cave2.ro"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomn = 0;     // "magic node fixes off" option
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomnrock = 0; // "Hellfire rock skip off" option

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomn016 = 0; // "magic record clock hold off" option

enum { MN_DRIVER = 1, MN_SKIP, MN_MOVER, MN_SKIPROCK, MN_DRAWNODE, MN_434 };
struct mn_rule { u32 fn; u8 kind; u8 sig[16]; };
struct mn_prof {
    u16 id; u32 draw; u8 dsig[16]; u32 head; u32 drv, drv_a, drv_b; u8 nrules; struct mn_rule r[4];
};

static const struct mn_prof mn_profs[] = {
    {305, 0x9f0, {0x55,0x48,0x89,0xe5,0x31,0xff,0xe8,0x05,0x5b,0x00,0x00,0xbf,0x02,0x00,0x00,0x00}, 0x243810,
     0x5e10, 0x2373c8, 0x2373b8, 1, {
        {0xbe0, MN_DRIVER, {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x49,0x89,0xfe,0x8b,0x05,0xa0,0x73,0x23,0x00}}}},
    {307, 0x11a0, {0x55,0x48,0x89,0xe5,0x31,0xff,0xe8,0xa5,0xc2,0x00,0x00,0xbf,0x02,0x00,0x00,0x00}, 0x3c25d0,
     0xcd60, 0x3b5488, 0x3b5590, 4, {
        {0x1250, MN_DRAWNODE, {0x55,0x48,0x89,0xe5,0x48,0x8b,0x35,0x35,0x43,0x3b,0x00,0x48,0x8d,0x3d,0x26,0x42}},
        {0x2ee0, MN_SKIPROCK, {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x81,0xec}},
        {0x3d50, MN_SKIP, {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec}},
        {0x4db0, MN_SKIP, {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xec}}}},
    // MAG-024 thrown-item arc (Grenade; same code in magic_0242, 0651, 0654, 0655, 0657, logged as 0242): the arc node
    // (launch countdown, fly, smoke, impact) is a draw-walk node -> skipped on draw-only passes.
    {242, 0xc5b0, {0x55,0x48,0x89,0xe5,0x31,0xff,0xe8,0x45,0x8a,0xff,0xff,0xbf,0x02,0x00,0x00,0x00}, 0xb3800,
     0x4910, 0x2169f8, 0x2169e8, 3, {
        {0xc5f0, MN_SKIP, {0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x54,0x53,0x48,0x83,0xec,0x10,0x48}},
        {0xc810, MN_DRIVER, {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48,0x89,0xfb,0x48,0x8d,0x3d,0x4f,0xa5,0x20}},
        {0xc870, MN_SKIP, {0x8b,0x47,0x28,0x85,0xc0,0x7e,0x06,0xff,0xc8,0x89,0x47,0x28,0xc3,0x8b,0x3d,0xb5}}}},
    // MAG-024 second layout: magic_0241 = Grenade on PS4 (A/B 2026-12-20: 91 vs 117 logic ticks at stock), same code
    // in 0652, 0653, 0656 (logged as 0241): draw +0x730, walker +0x49b0, head +0x1e8ec0, arc node +0x750.
    // 2026-12-20: its other level-0 node +0x840 (timeline 0x2a20 + record driver 0x42c0(base+0x1df2f0, [base+0x1df2e8])
    // until both report done, then state +0x8a0: 3-tick countdown and the battle signal = module end) also stepped on
    // draw-only passes: the module ended at 91 logic ticks vs 117 stock. -> DRIVER (records drawn, clocks held) and
    // the end state skipped.
    {241, 0x730, {0x55,0x48,0x89,0xe5,0x31,0xff,0xe8,0x75,0x42,0x00,0x00,0xbf,0x02,0x00,0x00,0x00}, 0x1e8ec0,
     0x42c0, 0x1df2f0, 0x1df2e8, 3, {
        {0x750, MN_SKIP, {0x55,0x48,0x89,0xe5,0x53,0x50,0x48,0x89,0xfb,0x8b,0x05,0x35,0xec,0x1d,0x00,0x85}},
        {0x840, MN_DRIVER, {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48,0x89,0xfb,0x48,0x8d,0x3d,0x0f,0xee,0x1d}},
        {0x8a0, MN_SKIP, {0x8b,0x47,0x28,0x85,0xc0,0x7e,0x06,0xff,0xc8,0x89,0x47,0x28,0xc3,0x8b,0x3d,0x85}}}},
};
#define MN_NPROF (int)(sizeof mn_profs / sizeof mn_profs[0])

// "End node" template (2026-12-20, tools/an_endall.py): 130 modules (Grenade 241 above, enemy attacks 176/177, ...)
// share a level-0 node = record driver (+ sound timeline step), done -> 3-tick countdown node -> battle signal.
// On every pass at 60 fps it ends the module up to 20 % early. Same rules as 241: DRIVER + SKIP, from a table.
struct __attribute__((packed)) mn_end { u16 id, draw, fn, end, drv; s16 db; u32 head : 24, a : 24; };
static const struct mn_end mn_ends[] = {
#include "magend_tab.h"
};
#define MN_NEND (int)(sizeof mn_ends / sizeof mn_ends[0])
// MAG-016 + MAG-023 for every other magic module with the common draw entry (tools/an_hold.py): on draw-only passes the
// module's record clocks (list) and its motion / throw script (script: +0x18 done, s16 +0x1c wait, +0x1e command index)
// are held over the whole draw call. The script's wait is parked at a large value, so it returns its current result
// without stepping, then put back (PC hooks the script's entry for the same effect).
struct __attribute__((packed)) mn_hold { u16 id, draw; u32 head : 24, list : 24, script : 24; };
static const struct mn_hold mn_holds[] = {
#include "maghold_tab.h"
};
#define MN_NHOLD (int)(sizeof mn_holds / sizeof mn_holds[0])
static const u8 mn_end_sig[13] = {0x8b,0x47,0x28,0x85,0xc0,0x7e,0x06,0xff,0xc8,0x89,0x47,0x28,0xc3};
static const u8 mn_draw_sig[7] = {0x55,0x48,0x89,0xe5,0x31,0xff,0xe8};

static int mn_eq(const u8* a, const u8* b, int n) { for (int i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }

static const struct mn_prof* mn_cur(void) { return (const struct mn_prof*)g.mn_curp; }

// MAG-016: PPP record clocks held over a draw-only call that runs the record driver. List: head node [list+0x60],
// next [node+8], record [node+0x10]; record +0x120 age callback, +0x128 per-call callback, +0x140 sound timeline,
// +0x148 start delay, +0x14c age, +0x158 flags (0x8000 live). Callbacks and timeline cleared for the call; delay,
// age and those fields restored after it for records still live.
#define MN_RECS 96
struct mn_saved { u8* rec; void* cb_age; void* cb_call; void* se; s32 delay, age; };
static void mn_held(u8* list, void (*fn)(u8*), u8* arg) {
    if (cfg_nomn016) { fn(arg); return; }
    struct mn_saved sv[MN_RECS];
    int n = 0;
    for (u8* nd = *(u8**)(list + 0x60); nd && n < MN_RECS; nd = *(u8**)(nd + 8)) {
        u8* r = *(u8**)(nd + 0x10);
        if (!r) continue;
        struct mn_saved* s = &sv[n++];
        s->rec = r; s->cb_age = *(void**)(r + 0x120); s->cb_call = *(void**)(r + 0x128); s->se = *(void**)(r + 0x140);
        s->delay = *(s32*)(r + 0x148); s->age = *(s32*)(r + 0x14c);
        *(void**)(r + 0x120) = 0; *(void**)(r + 0x128) = 0; *(void**)(r + 0x140) = 0;
    }
    fn(arg);
    for (int i = 0; i < n; i++) {
        u8* r = sv[i].rec;
        if (!(*(u16*)(r + 0x158) & 0x8000)) continue;      // killed in this call: leave it
        *(void**)(r + 0x120) = sv[i].cb_age; *(void**)(r + 0x128) = sv[i].cb_call; *(void**)(r + 0x140) = sv[i].se;
        *(s32*)(r + 0x148) = sv[i].delay; *(s32*)(r + 0x14c) = sv[i].age;
    }
    g.n_mnrec += n;
}

static void mn_drv_call(u8* list) {
    const struct mn_prof* p = mn_cur(); u8* b = g.mn_base;
    ((void (*)(u8*, void*))(b + p->drv))(list, *(void**)(b + p->drv_b));
}

static void mn_driver(u8* n) {
    (void)n;
    const struct mn_prof* p = mn_cur(); u8* b = g.mn_base;
    mn_held(b + p->drv_a, mn_drv_call, b + p->drv_a);
    g.n_mn[0]++;
}

// The module's own draw node, run with the record clocks held (MAG-016).
static void mn_drawnode(u8* n) {
    const struct mn_prof* p = mn_cur(); u8* b = g.mn_base;
    u32 fn = 0;
    for (int i = 0; i < p->nrules; i++) if (p->r[i].kind == MN_DRAWNODE) fn = p->r[i].fn;
    mn_held(b + p->drv_a, (void (*)(u8*))(b + fn), n);
    g.n_mn[3]++;
}

static void mn_skip(u8* n) { (void)n; g.n_mn[1]++; }


static void* mn_wrap(u8 kind) {
    switch (kind) {
    case MN_DRIVER: return (void*)mn_driver;
    case MN_DRAWNODE: return (void*)mn_drawnode;
    case MN_SKIPROCK: if (cfg_nomnrock) return 0; return (void*)mn_skip;
    default: return (void*)mn_skip;
    }
}

// Game fns -> wrappers; each swapped slot and its game fn are remembered so mn_unswap puts back exactly that fn
// (several rules share one wrapper). A slot whose fn the game changed during the call is left alone.
#define MN_SWAPS 64
struct mn_swapped { void** slot; void* game; void* w; u8* b; const void* e; };
static int mn_swap(const struct mn_prof* p, u8* b, struct mn_swapped* sw) {
    int guard = 0, k = 0;
    for (u8* n = *(u8**)(b + p->head); n && guard < 1024 && k < MN_SWAPS; n = *(u8**)(n + 8), guard++) {
        u8* h = *(u8**)(n + 0x10);
        if (!h) continue;
        void** fn = (void**)(h + 0x20);
        for (int i = 0; i < p->nrules; i++) {
            void* w = mn_wrap(p->r[i].kind);
            void* game = b + p->r[i].fn;
            if (!w || *fn != game) continue;
            sw[k].slot = fn; sw[k].game = game; sw[k].w = w; k++;
            *fn = w;
            break;
        }
    }
    return k;
}

static void mn_unswap(struct mn_swapped* sw, int k) {
    for (int i = 0; i < k; i++) if (*sw[i].slot == sw[i].w) *sw[i].slot = sw[i].game;
}

static int mn_match(const struct mn_prof* p, u8* b) {
    if (!mn_eq(b + p->draw, p->dsig, 16)) return 0;
    for (int i = 0; i < p->nrules; i++) if (!mn_eq(b + p->r[i].fn, p->r[i].sig, 16)) return 0;
    return 1;
}

// The walker called by the draw entry loads the list head with a rip-relative mov in its first bytes: it must give the
// table's head (the draw entry is this call's target, so its bytes are readable); that proves the module before any
// other offset is read. End-node rows also check the bytes of both node fns.
static __attribute__((noinline, minsize)) u8* mn_head(u8* draw) {
    if (!mn_eq(draw, mn_draw_sig, 7)) return 0;
    u8* w = draw + 11 + *(s32*)(draw + 7);
    for (int i = 0; i < 92; i++)
        if ((w[i] == 0x48 || w[i] == 0x4c) && w[i + 1] == 0x8b && (w[i + 2] & 0xc7) == 5)
            return w + i + 7 + *(s32*)(w + i + 3);
    return 0;
}
static int mn_head_ok(u8* draw, const u8* want) { return mn_head(draw) == want; }

static int mn_end_ok(const struct mn_end* e, u8* b) {
    return mn_head_ok(b + e->draw, b + e->head) && mn_eq(b + e->fn, mn_draw_sig, 4) && mn_eq(b + e->end, mn_end_sig, 13);
}

struct mn_hc { long (*draw)(int); int pass; long r; u32 lo; int i; };
static void mn_hold_next(u8* c);
// Row c->i and every later row of the same module, nested: list clocks and script wait held, then the draw itself.
static __attribute__((noinline)) void mn_hold_row(struct mn_hc* c) {
    const struct mn_hold* h = &mn_holds[c->i];
    u8* b = (u8*)c->draw - h->draw;
    c->i++;
    volatile s16* w = h->script ? (volatile s16*)(b + h->script + 0x1c) : 0;
    s16 old = w ? *w : 0;
    if (w) { *w = 0x7000; g.n_mn[1]++; }
    if (h->list) mn_held(b + h->list, mn_hold_next, (u8*)c);
    else mn_hold_next((u8*)c);
    if (w && (*w == 0x6fff || *w == 0x7000)) *w = old;      // anything else: the module restarted the script, keep it
}

static void mn_hold_next(u8* p) {
    struct mn_hc* c = (struct mn_hc*)p;
    for (; c->i < MN_NHOLD; c->i++) {
        const struct mn_hold* h = &mn_holds[c->i];
        if (h->draw != c->lo && (h->draw & 0x3fff) != c->lo) continue;
        u8* b = (u8*)c->draw - h->draw;
        if (!mn_head_ok((u8*)c->draw, b + h->head)) continue;
        if (g.mn_base != b || g.mn_id != h->id) { g.mn_base = b; g.mn_id = h->id; g.mn_prof = -1; g.mn_new = 1; }
        mn_hold_row(c);
        return;
    }
    c->r = c->draw(c->pass);
}

static __attribute__((noinline, minsize)) long mn_disp0(int pass, u8* obj) {
    long (*draw)(int) = *(long (**)(int))(obj + 0x20);
    if (cfg_nofix || cfg_nomn || g.kind != K_DRAW) return draw(pass);
    u32 lo = (u32)((u64)draw & 0x3fff);
    int k;
    const struct mn_prof* p = 0;
    struct mn_prof ep;
    u8* b = 0;
    for (k = 0; k < MN_NPROF; k++) {
        if ((mn_profs[k].draw & 0x3fff) != lo) continue;
        b = (u8*)draw - mn_profs[k].draw;
        if ((b == g.mn_base && g.mn_prof == k) || mn_match(&mn_profs[k], b)) { p = &mn_profs[k]; break; }
    }
    for (int i = 0; !p && i < MN_NEND; i++) {
        const struct mn_end* e = &mn_ends[i];
        if ((e->draw & 0x3fff) != lo) continue;
        b = (u8*)draw - e->draw;
        if (!mn_end_ok(e, b)) continue;
        ep.id = e->id; ep.draw = e->draw; ep.head = e->head; ep.drv = e->drv; ep.drv_a = e->a; ep.drv_b = e->a + e->db;
        ep.nrules = 2; ep.r[0].fn = e->fn; ep.r[0].kind = MN_DRIVER; ep.r[1].fn = e->end; ep.r[1].kind = MN_SKIP;
        p = &ep; k = MN_NPROF + i;
    }
    if (!p) {
        if (cfg_nomn016) return draw(pass);
        struct mn_hc c = { draw, pass, 0, lo, 0 };
        mn_hold_next((u8*)&c);
        if (c.r || g.mn_prof == -1) g.n_mndisp++;
        return c.r;
    }
    if (b != g.mn_base || g.mn_prof != k) { g.mn_base = b; g.mn_prof = (s16)k; g.mn_id = p->id; g.mn_new = 1; }
    g.mn_curp = p;
    struct mn_swapped sw[MN_SWAPS];
    int ns = mn_swap(p, b, sw);
    long r = draw(pass);
    mn_unswap(sw, ns);
    g.mn_curp = 0;
    g.n_mndisp++;
    return r;
}

// Extra rules (2026-12-22, found by the enemy-move timing comparison; survey tools/an_nodes.py, an_nodeshape.py, an_objs.py).
// MN_SKIP  a draw-walk node that only counts down, sets up records or places a model (never draws): 380 (605e), 275 (4061),
//          298 (402a), 132-135 (Drain / Osmose orbs).
struct __attribute__((packed)) mn_ex { u16 id, draw; u8 kind; u32 fn : 24, head : 24; };
static const struct mn_ex mn_exs[] = {
    {132, 0x620, MN_SKIP, 0x640, 0x23c090},
    {133, 0xc9a0, MN_SKIP, 0xc9c0, 0xab5d0},
    {134, 0x620, MN_SKIP, 0x640, 0x24f8e0},
    {135, 0xc9a0, MN_SKIP, 0xc9c0, 0xbe9a0},
    {275, 0xba70, MN_SKIP, 0xba90, 0xaadf0},
    {298, 0xa60, MN_SKIP, 0xa80, 0x31e4a0},
    {298, 0xa60, MN_SKIP, 0xce0, 0x31e4a0},
    {380, 0x820, MN_SKIP, 0x980, 0x1f1610},
    {380, 0x820, MN_SKIP, 0xcc0, 0x1f1610},
    {434, 0x980, MN_434, 0x3fa0, 0xf8ff0},
    {434, 0x980, MN_434, 0x5530, 0xf8ff0},
    {434, 0x980, MN_434, 0x5e80, 0xf8ff0},
};
// Modules whose own draw callback counts their timeline frame by frame (no node list): 183 (4005), 185 (4008), 184, 700-703.
// On draw-only passes the counter is put back after the call; ev = values at which the draw fires one-shot events: there it
// draws the next value instead. ring = animated sprites (0x20 bytes, frame clock at +0x14), clocks put back too.
struct __attribute__((packed)) mn_inl { u16 id, draw, inc; u32 ctr : 24, ring : 24; u8 nring; u16 ev[5]; };
static const struct mn_inl mn_inls[] = {
    {183, 0x7d0, 0xeaa, 0xa3980, 0x0, 0, {0xa1, 0xbf, 0x183, 0xffff, 0xffff}},
    {184, 0xf20, 0x1707, 0xb9244, 0x2b9650, 64, {0x83, 0xd3, 0xffff, 0xffff, 0xffff}},
    {185, 0x890, 0x1108, 0x9d244, 0x29d750, 128, {0x0, 0x6f, 0x83, 0xa1, 0xde}},
    {700, 0x4d0, 0x5c9, 0x9d9c4, 0x0, 0, {0xffff, 0xffff, 0xffff, 0xffff, 0xffff}},
    {701, 0x4d0, 0x5c9, 0x9e5c4, 0x0, 0, {0xffff, 0xffff, 0xffff, 0xffff, 0xffff}},
    {702, 0x4d0, 0x5bb, 0x29e6c8, 0x0, 0, {0xffff, 0xffff, 0xffff, 0xffff, 0xffff}},
    {703, 0x4d0, 0x5bb, 0x289348, 0x0, 0, {0xffff, 0xffff, 0xffff, 0xffff, 0xffff}},
};
#define MN_NEX (int)(sizeof mn_exs / sizeof mn_exs[0])
#define MN_NINL (int)(sizeof mn_inls / sizeof mn_inls[0])

static __attribute__((noinline, minsize)) struct mn_swapped* mn_slot(u8* n) {
    void** slot = (void**)(*(u8**)(n + 0x10) + 0x20);
    struct mn_swapped* s = (struct mn_swapped*)g.mn_sw;
    while (s->slot && s->slot != slot) s++;
    return s;
}
static __attribute__((noinline, minsize)) void mn_fly_go(u8* n, void* fn, int trail, int big) {
    u32* r = *(u32**)(n + 0x28);
    if (!r || (trail && (s32)r[big ? 0x388 / 4 : 0x258 / 4] <= 0)) return;
    u32 save[0x3e0 / 4];
    int len = big ? 0x3e0 / 4 : 0x2a8 / 4;
    for (int i = 0; i < len; i++) save[i] = r[i];
    if (!trail) {
        int sp = big ? 0x3c8 / 4 : 0x290 / 4;
        for (int i = big ? 0x3a0 / 4 : 0x270 / 4; i < sp; i++) r[i] = 0;
        r[sp] = 0xbf800000;
    }
    ((void (*)(u8*))fn)(n);
    for (int i = 0; i < len; i++) r[i] = save[i];
    g.n_mn[2]++;
}

// Library nodes that step their own state in the draw walk, the same code in many modules (tools/an_psys.py), known by their
// bytes, no table. On draw-only passes: state put back after the draw, running countdowns raised by 1 first so that none ends.
//   G_FADE  71 modules: colour fade, record [n+0x28]: +0x88 delay, +0x8c first, +0x94 second countdown
//   G_FLARE 25 modules: light sprite, [n+0x28]: +0x118 delay, +0x110 countdown, then +0xf3 halved per call, +0x114
//   G_PART  64 modules: particles, 0x80 bytes each; G_PART2 16 modules: older ones, 0x60 bytes; array and count by rip
//   G_SOUND 36 modules: sound script (waits, starts sounds, volume / pan by position), never draws: skipped
//   G_FLY   14 modules (tools/an_fly.py): homing projectile, steps position, delay and trail, then draws. Record [n+0x28], two
//           layouts (180 284-287 / 18 19 171 260 305 307 380 432 605): velocity +0x270 / +0x3a0, step callback +0x280 / +0x3b8,
//           arrival callback +0x288 / +0x3c0, speed +0x290 / +0x3c8 (arrives when the distance left <= speed), delay +0x298 /
//           +0x3d0. Called with velocity 0, speed -1 and no callbacks, then restored.
//   G_TRAIL its fading trail after the arrival (life +0x258 / +0x388): same, not called when it is over (it would free itself).
//   G_END   the 3-tick end countdown in modules without a magend_tab.h row: skipped
enum { G_FADE = 1, G_FLARE, G_PART, G_PART2, G_FLY, G_TRAIL, G_END };
static const u8 mn_g_fade[13] = {0x48,0x8b,0x77,0x28,0x8b,0x86,0x88,0,0,0,0x85,0xc0,0x7e};
static const u8 mn_g_flare[13] = {0x48,0x8b,0x5f,0x28,0x8b,0x83,0x18,1,0,0,0x85,0xc0,0x7e};
static const u8 mn_g_sound[13] = {0x49,0x8b,0x5e,0x28,0x8b,0x43,0x60,0x83,0xf8,1,0x75,0x4c,0x8b};
static __attribute__((noinline, minsize)) int mn_gkind(const u8* f) {
    if (mn_eq(f, mn_end_sig, 13)) return G_END;
    if (!mn_eq(f, mn_draw_sig, 4)) return 0;
    if (mn_eq(f + 0xb, mn_g_fade, 13)) return G_FADE;
    if (mn_eq(f + 0x29, mn_g_flare, 13)) return G_FLARE;
    if (mn_eq(f + 0x23, mn_g_sound, 13)) return G_END;           // G_SOUND: skipped the same way
    u32 o = *(u32*)(f + 0x24);
    if (*(u32*)(f + 0x1e) == 0x285f8b49 && (o == 0x298 || o == 0x3d0)) return G_FLY;
    o = *(u32*)(f + 0x1f);
    if (*(u32*)(f + 0x19) == 0x285f8b48 && (o == 0x258 || o == 0x388)) return G_TRAIL;
    if (f[0xd] != 0x48 || f[0xe] != 0x81 || f[0xf] != 0xec || f[0x11] != 1) return 0;
    if (f[0x10] == 0x58 && f[0x31] == 0x48 && f[0x32] == 0x8b && f[0x33] == 0x1d && f[0x70] == 0x83 && f[0x71] == 0x3d) return G_PART;
    if (f[0x10] == 0x48 && f[0x30] == 0x48 && f[0x31] == 0x8b && f[0x32] == 0x1d && f[0x5a] == 0x83 && f[0x5b] == 0x3d) return G_PART2;
    return 0;
}
static __attribute__((noinline, minsize)) void mn_kept(u8* n, void* fn, u8* p, u32 len) {   // call with [p, p+len) put back
    struct m30* m = p && len <= M30_BUF ? m30_get() : 0;
    if (m) memcpy(m->buf, p, len);
    ((void (*)(u8*))fn)(n);
    if (m) memcpy(p, m->buf, len);
    g.n_mn[3]++;
}
static __attribute__((minsize)) void mn_gen(u8* n) {
    struct mn_swapped* s = mn_slot(n);
    if (!s->slot) return;
    u8* f = (u8*)s->game; u8* r = *(u8**)(n + 0x28);
    int k = mn_gkind(f);
    if (k >= G_FLY) { mn_fly_go(n, f, k == G_TRAIL, *(u32*)(f + (k == G_TRAIL ? 0x1f : 0x24)) > 0x300); return; }
    if (k >= G_PART) {
        int at = k == G_PART ? 0x31 : 0x30, ct = k == G_PART ? 0x70 : 0x5a;
        u8* arr = *(u8**)(f + at + 7 + *(s32*)(f + at + 3));
        s32 cnt = *(s32*)(f + ct + 7 + *(s32*)(f + ct + 2));
        mn_kept(n, f, arr, cnt > 0 ? (u32)cnt * (k == G_PART ? 0x80 : 0x60) : 0);
        return;
    }
    s32* c;
    if (k == G_FADE) {
        c = (s32*)(r + 0x88);
        if (*c <= 0) c = (s32*)(r + 0x8c);
        if (!*c) c = (s32*)(r + 0x94);
        if (!*c) { ((void (*)(u8*))f)(n); return; }         // over: it frees itself
    } else {
        c = (s32*)(r + 0x118);
        if (*c <= 0) c = (s32*)(r + 0x110);
    }
    s32 old = *c;
    *c = (old > 0 ? old : 0) + 1;
    ((void (*)(u8*))f)(n);
    *c = old;
    g.n_mn[3]++;
}
// 434 (410a): its three draw nodes step the work record [0xed108]: objects 0xe0 apart from +0xf80 (count [0x221d74], first = 1;
// countdowns -0xc, -8, -4 fire the module's events), +0x16e0 and +0x1d60 countdowns, turning and sampling.
static __attribute__((minsize)) void mn_434(u8* n) {
    struct mn_swapped* s = mn_slot(n);
    if (!s->slot) return;
    u8* w = *(u8**)(s->b + 0xed108);
    s32 cnt = *(s32*)(s->b + 0x221d74);
    struct m30* m = w ? m30_get() : 0;
    if (!m) { ((void (*)(u8*))s->game)(n); return; }
    memcpy(m->buf, w + 0xe00, 0xf68);
    for (int i = 1; i < cnt && i < 8; i++)
        for (int j = 1; j < 4; j++) { s32* c = (s32*)(w + 0xf80 + (i - 1) * 0xe0) - j; if (*c > 0) ++*c; }
    ++*(s32*)(w + 0x16e0); ++*(s32*)(w + 0x1d60);        // both stop at 0, never below
    *(float*)(w + 0x1d54) += 0.04f;       // the sword slides by -0.08 per call (0x5e80): half a step here (0x5e80 is its only user)
    // +0xe00 is the sword's matrix, read by the game AFTER the draw walk. Node 0x9a0 puts its position back to the start
    // (+0xe70) before 0x5e80 adds the slide, but does not run on these passes: do it here, else the slide is added twice
    // and the sword's own quads are drawn beside it; and keep the result for the game (12/23)
    if ((u8*)s->game == s->b + 0x5e80) memcpy(w + 0xe30, w + 0xe70, 16);
    ((void (*)(u8*))s->game)(n);
    memcpy(m->buf + 0x30, w + 0xe30, 16);
    memcpy(w + 0xe00, m->buf, 0xf68);
    g.n_mn[3]++;
}

static __attribute__((noinline, minsize)) long mn_inline(const struct mn_inl* e, u8* b, long (*draw)(int), int pass) {
    s32* c = (s32*)(b + e->ctr); s32 old = *c, v = old;
    u32 clk[128];
    if (g.mn_base != b || g.mn_id != e->id) { g.mn_base = b; g.mn_id = e->id; g.mn_prof = -1; g.mn_new = 1; }
    for (int i = 0; i < 5; i++) if (v == e->ev[i]) v++;
    for (int i = 0; i < e->nring; i++) clk[i] = *(u32*)(b + e->ring + i * 0x20 + 0x14);
    *c = v;
    long r = draw(pass);
    if (*c == v || *c == v + 1) *c = old;
    for (int i = 0; i < e->nring; i++) *(u32*)(b + e->ring + i * 0x20 + 0x14) = clk[i];
    g.n_mndisp++; g.n_mn[3]++;
    return r;
}

// Launch / hit timers (2026-12-23, tools/an_timers.py: 80 nodes): draw nodes with no other rule that count a module variable
// down and act at 0 (`dec eax` or `lea ecx,[rax-1]`, then `mov [rip+X],r`; 171 launches, 271 meteors, ...), and 245's
// countdown per target. Before a draw-only dispatch every running one is raised by 1, so the node's own step gives the
// value back and nothing fires; one that was not stepped is put back after it. No slot is changed: other rules keep theirs.
#define MN_TMR 24
struct mn_tm { s32* p[MN_TMR]; s32 v[MN_TMR]; int n; };
static __attribute__((noinline, minsize)) void mn_tm_add(struct mn_tm* t, u8* x) {
    s32* p = (s32*)x;
    if (t->n >= MN_TMR || *p <= 0) return;
    for (int i = 0; i < t->n; i++) if (t->p[i] == p) return;
    t->p[t->n] = p; t->v[t->n++] = ++*p;
}
static __attribute__((noinline, minsize)) void mn_tm_find(struct mn_tm* t, u8* f) {
    if (*(u32*)(f + 0x30) == 0x240c8b41 && f[0x34] == 0x85) {
        s32 c = *(s32*)(f + 0x19 + *(s32*)(f + 0x11));
        for (int i = 0; i < c && i < 8; i++) mn_tm_add(t, f + 0x24 + *(s32*)(f + 0x20) + i * 4);
        return;
    }
    for (int i = 10; i < 0x130; i++) {
        if (*(u16*)(f + i) == 0x0dff) { mn_tm_add(t, f + i + 6 + *(s32*)(f + i + 2)); continue; }     // dec [rip+X]: tail of Wakka's reels
        if (f[i] != 0x89 || (f[i + 1] & 0xf7) != 5) continue;
        for (int j = i - 10; j < i - 1; j++)
            if (*(u16*)(f + j) == 0xc8ff || *(u16*)(f + j) == 0xff48) { mn_tm_add(t, f + i + 6 + *(s32*)(f + i + 2)); break; }
    }
}

#pragma clang section text=".cave3" rodata=".cave3.ro"      // cave 2 is full
#include "magkeep.c"

__attribute__((minsize)) long mn_disp(int pass, u8* obj) {
    long (*draw)(int) = *(long (**)(int))(obj + 0x20);
    if (cfg_nofix || cfg_nomn || g.kind != K_DRAW) return draw(pass);
    u32 lo = (u32)((u64)draw & 0x3fff);
    for (int i = 0; i < MN_NINL; i++) {
        const struct mn_inl* e = &mn_inls[i];
        if ((e->draw & 0x3fffu) != lo || !mn_eq((u8*)draw, mn_draw_sig, 4)) continue;
        u8* b = (u8*)draw - e->draw; const u8* p = b + e->inc;
        int k = p[0] == 0xff && p[1] == 0x05 ? 2 : p[0] == 0xff && p[1] == 0xc0 && p[2] == 0x89 && p[3] == 0x05 ? 4 : 0;
        if (k && p + k + 4 + *(s32*)(p + k) == b + e->ctr) return mn_inline(e, b, draw, pass);
    }
    struct mn_swapped sw[MN_SWAPS + 1];
    struct mn_tm tm;
    tm.n = 0;
    int k = 0, guard = 0;
    u8* head = mn_head((u8*)draw);
    for (u8* n = head ? *(u8**)head : 0; n && guard < 1024 && k < MN_SWAPS; n = *(u8**)(n + 8), guard++) {
        u8* h = *(u8**)(n + 0x10);
        u8* f = h ? *(u8**)(h + 0x20) : 0;
        if (!f || f == (u8*)mn_gen || f == (u8*)mn_434 || f == (u8*)mn_skip || f == (u8*)mn_keep) continue;
        void* w = 0;
        for (int i = 0; i < MN_NEX; i++) {
            const struct mn_ex* e = &mn_exs[i];
            u8* b = (u8*)draw - e->draw;
            if ((e->draw & 0x3fffu) != lo || head != b + e->head || f != b + e->fn) continue;
            w = e->kind == MN_434 ? (void*)mn_434 : (void*)mn_skip;
            sw[k].b = b;
        }
        if (!w && (w = mn_row(&sw[k], (u8*)draw, head, f)) == (void*)mn_keep) mn_tm_find(&tm, f);
        if (!w) { int q = mn_gkind(f); if (q) w = q == G_END ? (void*)mn_skip : (void*)mn_gen; }
        if (!w) { mn_tm_find(&tm, f); continue; }
        sw[k].slot = (void**)(h + 0x20); sw[k].game = f; sw[k].w = w; k++;
        *(void**)(h + 0x20) = w;
    }
    sw[k].slot = 0;
    g.mn_sw = sw;
    long r = mn_disp0(pass, obj);
    for (int i = 0; i < tm.n; i++) if (*tm.p[i] == tm.v[i]) --*tm.p[i];
    g.n_mn[2] += tm.n;
    mn_unswap(sw, k);
    g.mn_sw = 0;
    return r;
}

static void mn_report(void) {
    if (g.mn_new) {
        g.mn_new = 0;
        logf("magnodes: module %04d found at %p, draw-only node rules on", g.mn_id, g.mn_base);
    }
    if (g.n_mndisp) logf("1s magnodes: module %04d draw-only dispatches %u | driver-only %u skipped %u mover held %u "
                         "draw node held %u records held %u", g.mn_id, g.n_mndisp, g.n_mn[0], g.n_mn[1],
                         g.n_mn[2], g.n_mn[3], g.n_mnrec);
    g.n_mndisp = g.n_mn[0] = g.n_mn[1] = g.n_mn[2] = g.n_mn[3] = g.n_mnrec = 0;
}

#pragma clang section text="" rodata=""

// pass-1 dispatch call `call [r12+0x20]` (0x27aa3d) -> mn_thunk: hand the object (r12) to mn_disp
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl mn_thunk\n"
    "mn_thunk:\n"
    "  mov %r12, %rsi\n"
    "  jmp mn_disp\n"
    ".text\n");

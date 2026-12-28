// Feature NODES (test13), X2-NODES: 79 spell files with the effect-node engine of FFX (src/magnodes.c is the FFX fix).
//
// Their draw walk (node levels 0 and 2) also moves things on: record clocks, move script, end countdown, fades, projectiles,
// particle arrays, timers. The draw walk runs on every pass, so at 60 fps all that ran twice as fast.
// On a draw-only pass everything a table row names is written down, held for the call, and put back after it:
//   record list   delay +0x1e8 and age +0x1ec put back, age / per-call callbacks (+0x1c0, +0x1c8) and sound timeline (+0x1e0) off
//   ND_SCR        move script: wait +0x1c parked at a large value, so it answers without a step
//   ND_SKIP       node that never draws (end countdown, one-time set-up, particle source): not called
//   ND_FADE/FLARE running countdown of the node's record raised by 1, the node's own step gives it back: nothing ends or fires
//   ND_FLY/TRAIL  projectile and its trail: drawn with speed 0 and without callbacks, record put back
//   ND_UP         countdown in the module: raised by 1, put back        ND_VAL  4 bytes of the module put back
//   ND_ARR        particle array (pointer, count, element size) put back
//   ND_TL         timeline (file 270): state byte parked at 4 = "no step, no callback, not finished"
// 10 files the game can load have steps no rule covers yet: they run at the stock rate while loaded (row.stock, HOLD_FX).
// The table also has 29 files without the engine (head and list 0): scrolls, countdowns, and small pad screens at the stock rate.
// Tables: tools/x2/x2nodes.py. Node: next +8, state holder +0x10 (function +0x20), record +0x28; the walker is the same in all 79.
// X2-TLINE (tools/x2/x2tline.py): 91 files run an event timeline from the draw. Its clock asks for the pass, but the "every pass" callback of
// each entry does not: motions, counters and sounds at exact counts came twice. Callbacks that draw nothing are left out on a draw-only pass:
//   ND_ZERO       active word of a timeline entry 0 for the call    ND_SLOT  second kind, 16 slots of 0x40: a start delay for slots with function b
// Callbacks that draw run, with what they must not see or keep:
//   ND_CNT        count a is b, a value they start something at: shown one lower (size 1) or higher (255)     ND_SCNT  the same for the slots of function b
//   ND_SEQ        motion sequence: sees an actor whose motion still runs (byte +0x816 not 0: any code will do) and a length that is never reached
//   ND_DRVA / B   the timeline itself: entries start and end on ticks only. A draw-only pass did it half a tick early, before the step that loads what
//                 the start needs (759 760 740 in their airship scenes: null pointer, crash)
// 14 files run the timeline from a draw task, not from the dispatch: the holds go around the task runner too (tasks_hook, call at 0x33a92d).
// What is left (callbacks that move things on in ways no rule covers) runs at the stock rate.
#pragma clang section text=".cave2" rodata=".cave2.ro"
enum { ND_SCR = 1, ND_SKIP, ND_FADE, ND_FLARE, ND_FLYS, ND_FLYB, ND_TRAILS, ND_TRAILB, ND_UP, ND_VAL, ND_ARR, ND_TL, ND_ZERO, ND_SLOT, ND_CNT, ND_SCNT, ND_SEQ, ND_DRVA, ND_DRVB };
#include "x2nodes_tab.h"                 // nd_rows[] {id, stock, start, head, list}, nd_rules[] {id, kind, size, a, b}, sorted by id
enum { ND_BUF = 0x40000, ND_LOGS = 1536, ND_ROWS = sizeof nd_rows / sizeof nd_rows[0], ND_RULES = sizeof nd_rules / sizeof nd_rules[0] };
CFG u8 cfg_nonodes = 0;                  // "effect engine fix off"

struct nd_log { u8* at; u8* rec; u32 off, len; };     // rec: only put back while this list record is still live
struct nd {
    s32 id; int row, r0, r1, nlog; u32 used; u8* fn; u8* base; s32 lang;      // lang: distance of the variables in this language's file
    u32 n_pass, n_rec, n_node, n_full;
    struct nd_log log[ND_LOGS];
    u8 buf[ND_BUF];
};

static void nd_noop(u8* n) { (void)n; }
static void nodes_dispatch(int pass);

static __attribute__((noinline, minsize)) struct nd* nd_find(void) {      // state with the row of the file loaded now, or 0
    struct nd* d = g.nd;
    if (!mag_live()) { if (d) d->id = -1; return 0; }
    if (!d) {
        d = g.nd = (struct nd*)malloc(sizeof *d);
        if (!d) return 0;
        memset(d, 0, sizeof *d - ND_BUF); d->id = -1;
    }
    s32 id = magic_id();
    if (id != d->id || mm_got != d->fn) {
        d->id = id; d->fn = mm_got; d->row = -1; d->r0 = d->r1 = 0;
        for (int i = 0; i < ND_ROWS; i++) {
            if (nd_rows[i].id != id) continue;
            u8* b = d->fn - nd_rows[i].start;
            int ok = !((u64)b & 0x3fff) && *(const u32*)d->fn == 0xff85c031;       // xor eax, eax; test edi, edi
            if (ok) { d->row = i; d->base = b; d->lang = mag_lang(id, b); }
            logf("nodes: effect %d at %p%s", id, b, !ok ? " NOT RECOGNISED, left alone" : nd_rows[i].stock ? " stock pacing" : "");
        }
        if (d->row >= 0) {
            while (d->r0 < ND_RULES && nd_rules[d->r0].id != id) d->r0++;
            for (d->r1 = d->r0; d->r1 < ND_RULES && nd_rules[d->r1].id == id;) d->r1++;
        }
    }
    return d->row >= 0 ? d : 0;
}

// asked by holds(): a file with steps no rule covers is loaded
static __attribute__((noinline, minsize)) int nodes_stock(void) {
    if (cfg_nofix || cfg_nonodes) return 0;
    struct nd* d = nd_find();
    return d && nd_rows[d->row].stock;
}

static __attribute__((noinline, minsize)) int nd_save(struct nd* d, u8* at, u32 len, u8* rec) {
    u32 room = (len + 7) & ~7u;
    if (d->nlog >= ND_LOGS || room > ND_BUF - d->used) { d->n_full++; return 0; }
    struct nd_log* l = &d->log[d->nlog++];
    l->at = at; l->rec = rec; l->off = d->used; l->len = len;
    memcpy(d->buf + d->used, at, len); d->used += room;
    return 1;
}

static __attribute__((noinline, minsize)) void nd_node(struct nd* d, u8* n, u8* h, int kind) {
    u8* r = *(u8**)(n + 0x28);
    d->n_node++;
    if (kind == ND_SKIP) {
        if (nd_save(d, h + 0x20, 8, 0)) *(void**)(h + 0x20) = (void*)nd_noop;
        return;
    }
    if (!r) return;
    if (kind == ND_FADE || kind == ND_FLARE) {
        s32* c = (s32*)(r + (kind == ND_FADE ? 0x88 : 0x118));
        if (kind == ND_FLARE) { if (*c <= 0) c = (s32*)(r + 0x110); }
        else {
            if (*c <= 0) c = (s32*)(r + 0x8c);
            if (!*c) c = (s32*)(r + 0x94);
            if (!*c) return;                             // over: it frees itself
        }
        if (nd_save(d, (u8*)c, 4, 0)) *c = (*c > 0 ? *c : 0) + 1;
        return;
    }
    // The big one starts with a whole list record (0x200 bytes with its particle program), stepped by the record driver in the same call:
    // never put that part back (its program may take its first step now; 305 crashed in the particle step, 12/25 16:39).
    int big = kind == ND_FLYB || kind == ND_TRAILB; u32 own = big ? 0x200 : 0, len = (big ? 0x480 : 0x2a8) - own;
    if (kind == ND_TRAILS || kind == ND_TRAILB) {
        if (*(s32*)(r + (big ? 0x428 : 0x258)) > 0) nd_save(d, r + own, len, 0);  // at 0 it frees itself
        return;
    }
    if (!nd_save(d, r + own, len, 0)) return;
    u32 v = big ? 0x440 : 0x270, sp = big ? 0x468 : 0x290;                        // speed vector, two callbacks, speed
    if (big) { memset(r + v, 0, 0x10); memset(r + 0x458, 0, 0x10); }              // (+0x450 = sprite list, needed for the draw)
    else memset(r + v, 0, 0x20);
    *(u32*)(r + sp) = 0xbf800000;                                                 // -1: never "arrived"
}

static __attribute__((noinline, minsize)) void nd_hold(struct nd* d) {
    u8* b = d->base; int row = d->row;
    d->nlog = 0; d->used = 0; d->n_pass++;
    int guard = 0;
    for (u8* l = nd_rows[row].list ? *(u8**)(b + nd_rows[row].list + 0x78) : 0; l && guard < 256; l = *(u8**)(l + 8), guard++) {
        u8* r = *(u8**)(l + 0x10);
        if (!r || !(*(u16*)(r + 0x1f8) & 0x8000)) continue;
        if (!nd_save(d, r + 0x1c0, 0x10, r) || !nd_save(d, r + 0x1e0, 0x10, r)) continue;
        memset(r + 0x1c0, 0, 0x10); *(void**)(r + 0x1e0) = 0;
        d->n_rec++;
    }
    for (int i = d->r0; i < d->r1; i++) {
        int k = nd_rules[i].kind; u8* a = b + nd_rules[i].a + d->lang;
        if (k == ND_SCR) {
            if (nd_save(d, a + 0x1c, 2, 0)) *(s16*)(a + 0x1c) = 0x7000;
        } else if (k == ND_UP) {
            if (*(s32*)a > 0 && nd_save(d, a, 4, 0)) ++*(s32*)a;
        } else if (k == ND_VAL) nd_save(d, a, 4, 0);
        else if (k == ND_ZERO) { if (*(s32*)a && nd_save(d, a, 4, 0)) *(s32*)a = 0; }
        else if (k == ND_SLOT) {
            for (int j = 0; j < 16; j++, a += 0x40)
                if (*(s32*)a && !*(s32*)(a + 8) && *(u8**)(a + 0x30) == b + nd_rules[i].b && nd_save(d, a + 8, 4, 0)) *(s32*)(a + 8) = 1;
        }
        else if (k == ND_CNT) { if (*(s32*)a == (s32)nd_rules[i].b && nd_save(d, a, 4, 0)) *(s32*)a -= (s8)nd_rules[i].size; }
        else if (k == ND_SCNT) {
            for (int j = 0; j < 16; j++, a += 0x40)
                if (*(s32*)a && *(u8**)(a + 0x30) == b + nd_rules[i].b && *(s32*)(a + 0xc) == nd_rules[i].size && nd_save(d, a + 0xc, 4, 0))
                    *(s32*)(a + 0xc) += nd_rules[i].size ? -1 : 1;
        }
        else if (k == ND_SEQ) {
            u32 n = *(u32*)(a + 0x498);                       // section now playing; its pass counter (+0x58, 0x48 apart) is put back too
            if (*(s32*)a && n < 15 && nd_save(d, a + 0x58 + n * 0x48, 4, 0) && nd_save(d, a + 8, 4, 0) && nd_save(d, a + 0x4a0, 4, 0)) {
                *(u32*)(a + 8) = (u32)(u64)&nodes_dispatch - 0x816; *(s32*)(a + 0x4a0) = (s32)0x80000000;
            }
        }
        else if (k == ND_DRVA) {
            s32 tick = *(s32*)a, n = *(s32*)(a + 4); u8* e = *(u8**)(a + 0xd90);
            if (!e || !*(s32*)(a + 8) || n > 16) continue;
            for (u8* r = a + 0x10; n > 0; n--, r += 0xd8, e += 0x28) {
                if (!*(s32*)r) continue;
                if (!*(s32*)(r + 8)) {                    // due, but not started: passed over
                    if (*(s32*)(e + 8) != -1 && *(s32*)(e + 8) <= tick && nd_save(d, r, 4, 0)) *(s32*)r = 0;
                } else if (*(s32*)(e + 0xc) != -2 && *(s32*)(e + 0xc) <= tick && nd_save(d, e + 0xc, 4, 0)) *(s32*)(e + 0xc) = -2;    // over: "no end"
            }
        }
        else if (k == ND_DRVB) {
            for (int j = 0; j < 16; j++, a += 0x40)
                if (*(s32*)a && !*(s32*)(a + 4) && !*(s32*)(a + 8) && nd_save(d, a + 8, 4, 0)) *(s32*)(a + 8) = 1;
        }
        else if (k == ND_TL) { if (nd_save(d, a, 1, 0)) *a = 4; }
        else if (k == ND_ARR) {
            u8* p = *(u8**)a; s32 cnt = *(s32*)(b + nd_rules[i].b);
            if (p && cnt > 0 && cnt <= 2048) nd_save(d, p, (u32)cnt * nd_rules[i].size, 0);
        }
    }
    guard = 0;
    for (u8* n = nd_rows[row].head ? *(u8**)(b + nd_rows[row].head) : 0; n && guard < 1024; n = *(u8**)(n + 8), guard++) {
        u8* h = *(u8**)(n + 0x10); u8* f = h ? *(u8**)(h + 0x20) : 0;
        if (!f) continue;
        for (int i = d->r0; i < d->r1; i++) {
            int k = nd_rules[i].kind;
            if (k < ND_SKIP || k > ND_TRAILB || f != b + nd_rules[i].a) continue;
            nd_node(d, n, h, k);
            break;
        }
    }
}

static __attribute__((noinline, minsize)) void nd_back(struct nd* d) {
    for (int i = d->nlog - 1; i >= 0; i--) {
        struct nd_log* l = &d->log[i]; u8* o = d->buf + l->off;
        if (l->rec && !(*(u16*)(l->rec + 0x1f8) & 0x8000)) continue;              // record ended in this call: leave it
        if (l->len == 1 && *l->at != 4) continue;                                 // timeline started again: keep it
        if (l->len == 2) { s16 w = *(s16*)l->at; if (w != 0x7000 && w != 0x6fff) continue; }      // script started again: keep it
        if (l->len == 8 && *(void**)l->at != (void*)nd_noop) continue;            // node reused
        memcpy(l->at, o, l->len);
    }
    d->nlog = 0;
}

void run_tasks(void);                                                             // 0x381e70: all draw tasks
static void nd_run(int pass) { if (pass < 0) run_tasks(); else mag_dispatch(pass); }
static __attribute__((noinline, minsize)) void nodes_dispatch(int pass) {         // the effect dispatch that draws, from mag_draw_hook
    struct nd* d = gp_magic == MAGIC && g.kind == K_DRAW && !cfg_nofix && !cfg_nonodes ? nd_find() : 0;
    if (!d || nd_rows[d->row].stock) { nd_run(pass); return; }
    u8* fn = d->fn;
    nd_hold(d);
    nd_run(pass);
    if (mag_live() && mm_got == fn && magic_id() == d->id) nd_back(d);
    else { d->nlog = 0; d->id = -1; }                                             // file went away in the call
}

static void nodes_report(void) {
    struct nd* d = g.nd;
    if (d && d->n_pass) logf("1s nodes: passes held %u, records %u, nodes %u, no room %u", d->n_pass, d->n_rec, d->n_node, d->n_full);
    if (d) d->n_pass = d->n_rec = d->n_node = d->n_full = 0;
}
#pragma clang section text="" rodata=""

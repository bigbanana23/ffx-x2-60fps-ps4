// Feature KEEP (test12), X2-SHAKE: 94 spell files run screen fades, a camera shake and a brightness ramp from their draw step.
//
// All three keep their state in one control block (fade: on, delay, record of 0x20; shake: on, delay, record; ramp: on, delay,
// from / to, length, counter = 0x84 bytes, no pointers). The draw step moves them on in every pass, so at 60 fps they ran twice
// as fast. On a draw-only pass the file still draws (one step ahead), then the block is put back: the next logic pass takes the
// same step again. Pass order on screen: n (logic), n+1 (draw-only), n+1 (logic), n+2 .. = never backwards.
// Table: tools/x2/x2keep.py. Module base as in x2stamp.c.
#pragma clang section text=".cave2" rodata=".cave2.ro"
#include "x2keep_tab.h"
enum { KEEP_LEN = 0x84 };
#ifdef X2_NODES
#define MAG_GO nodes_dispatch           // x2nodes.c
#else
#define MAG_GO mag_dispatch
#endif
CFG u8 cfg_nokeep = 0;                   // "effect fade / shake fix off"

static __attribute__((noinline, minsize)) u8* keep_find(void) {       // block of the spell file loaded now, or 0
    s32 id = magic_id();
    if (!mag_live()) { g.kp_id = -1; g.kp_at = 0; return 0; }
    if (id != g.kp_id || mm_got != g.kp_fn) {
        g.kp_id = id; g.kp_fn = mm_got; g.kp_at = 0;
        for (u32 i = 0; i < sizeof keep_tab / sizeof keep_tab[0]; i++) {
            if (keep_tab[i].id != id) continue;
            u8* b = g.kp_fn - keep_tab[i].start;
            int ok = !((u64)b & 0x3fff) && *(const u32*)g.kp_fn == 0xff85c031;      // xor eax, eax; test edi, edi
            if (ok) g.kp_at = b + keep_tab[i].at + mag_lang(id, b);
            logf("keep: effect %d at %p%s", id, b, ok ? "" : " NOT RECOGNISED, left alone");
        }
    }
    return g.kp_at;
}

// Sg_MainLoop 0x33a8dd: the effect dispatch that draws (pass 1), every pass
__attribute__((minsize)) void mag_draw_hook(int pass) {
    u8* p = gp_magic == MAGIC && g.kind == K_DRAW && !cfg_nofix && !cfg_nokeep ? keep_find() : 0;
    if (!p) { MAG_GO(pass); return; }
    u64 sv[(KEEP_LEN + 7) / 8];
    s32 on = *(s32*)p | *(s32*)(p + 0x48) | *(s32*)(p + 0x6c);
    memcpy(sv, p, KEEP_LEN);
    MAG_GO(pass);
    if (!mag_live() || magic_id() != g.kp_id || mm_got != g.kp_fn) { g.kp_id = -1; return; }     // file went away in the call
    if (on) { memcpy(p, sv, KEEP_LEN); g.n_keep++; }
}

#ifdef X2_NODES
void tasks_hook(void) { mag_draw_hook(-1); }         // Sg_MainLoop 0x33a92d: the draw tasks, with the same holds
#endif

static void keep_report(void) {
    if (g.n_keep) logf("1s keep: fade / shake / ramp steps held %u", g.n_keep);
    g.n_keep = 0;
}
#pragma clang section text="" rodata=""

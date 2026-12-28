// test9, group X2_FAMX: "family X" effects (nodes walked from the draw, inside the game) and the leftover particle pause.
// Ports of PC X2-MAG-020, 026, 031. The same code fixed the Bad Breath soft-lock and the Mortar records in the FFX patch.
// Modules reach it through service slot PC +0x6fc = 0x5113c0, which walks the node list with 0x513e10 (the hooked call):
// per node 0x513b80 (state handler, then draw callback +0xd8 unless flag 4), then nodes with flag 4 are freed.
// Next node = handle +8. Evidence: analysis/x2/PLAN_X2.md.
#pragma clang section text=".cave2"

void famx_walk(u8* head);                            // 0x513e10
#ifndef X2_PPP
#error FAMX needs PPP
#endif
void famx_record_draw(u8* node);                     // 0x512310, draw callback of effect records (0x600 bytes)
void ppp_stop_status(s32 v);                         // 0x533c00, a script sets the particle pause flag
CFG u8 cfg_nofamx = 0;                               // "effect node fix off"
enum { REC_SIZE = 0x600, REC_LO = 0x0c, PROG_AT = 0x2b0, PROG_END = 0x440 };

struct famx { s32 mod; u32 script_set, n_walk, n_rec, n_clear; };
#define FX (*g.famx)
static int famx_on(void) { return gp_magic == MAGIC && g.famx && g.kind == K_DRAW && !cfg_nofix && !cfg_nofamx; }

// MAG-026: a record steps its motion, sprite and model in its own draw. All of it is put back, except the particle program
// (held by the pause, x2ppp.c) and its flags at +0x2b0. Links and handler stack (+4..) are not changed by a draw.
__attribute__((noinline)) static void rec_draw(u8* n) {
    u8 save[REC_SIZE];
    memcpy(save, n, REC_SIZE);
    famx_record_draw(n);
    memcpy(n + REC_LO, save + REC_LO, PROG_AT - REC_LO);
    memcpy(n + PROG_END, save + PROG_END, REC_SIZE - PROG_END);
    FX.n_rec++;
}
// MAG-020: draw-only passes call the draw callbacks and nothing else: no state handler (waits, spawns, the "walk
// complete" signal), no freeing.
void famx_walk_hook(u8* head) {
    if (!famx_on()) { famx_walk(head); return; }
    int guard = 0;
    for (u8* n = head; n && guard < 4096; n = game_dec(*(u32*)(n + 8)), guard++) {
        void (*cb)(u8*) = *(void (**)(u8*))(n + 0xd8);
        if (!cb || *(u32*)n & 4) continue;
        if (cb == famx_record_draw) rec_draw(n); else cb(n);
    }
    FX.n_walk++;
}

// MAG-031: modules 424 and 840 set the pause flag from the exec flag in their draw. If their last draw before the unload is a
// draw-only one the flag stays set, every later particle effect waits for ever and the battle with it.
void ppp_stop_hook(s32 v) {
    if (gp_magic == MAGIC && g.famx) FX.script_set = 1;
    ppp_stop_status(v);
}
static void famx_pre(void) {
    if (!g.famx) return;
    s32 id = magic_id(), was = FX.mod;
    FX.mod = id;
    if (was >= 0 && id != was && ppp_pause && !FX.script_set && !cfg_nofix && !cfg_nofamx) {     // not set by a script this pass
        if (++FX.n_clear <= 20) logf("effect %d left the particle pause at %d: cleared", was, ppp_pause);
        ppp_pause = 0;
    }
    FX.script_set = 0;
}

COLD_BEGIN
static void famx_init(void) {
    struct famx* f = (struct famx*)malloc(sizeof *f);
    if (!f) { logf("effect nodes: NO MEMORY, off"); return; }
    memset(f, 0, sizeof *f);
    f->mod = -1;
    g.famx = f;
    logf("effect nodes: %s", cfg_nofix || cfg_nofamx ? "off" : "on");
}
static void famx_report(void) {
    if (!g.famx) return;
    if (FX.n_walk || FX.n_rec) logf("1s nodes: draw-only walks %u records held %u", FX.n_walk, FX.n_rec);
    FX.n_walk = FX.n_rec = 0;
}
COLD_END
#undef FX
#pragma clang section text=""

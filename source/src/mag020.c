// MAG-020 (2026-12-19): family-X effect node walk draws only on draw-only passes (Bad Breath soft-lock).
//
// Included in ffx60.c only when built with `tools/build.py --mag020` (defines FFX60_MAG020).
// Some magic modules (Kimahri's Bad Breath, magic_0416, and ~40 others on PC) run their effect from the draw through
// the service table +0xda8 = 0x45fde0 (PC +0x6d4 = FUN_00925440): it walks the effect nodes (0x4628e0, PC
// FUN_00930300), then the "walk complete" check 0x4629d0 and the battle signal 0x27ae70. The walk calls 0x462650 per
// node: the state handler stack ([node+0x10+8*[node+0xd0]], repeated while flags bit 1 is set), then the draw
// callback [node+0xd8] unless flags bit 2; then frees nodes with flags bit 2 (0x4627e0). Next node = handle id
// [node+8] (0x17d8c0). At 60 fps the state handlers ran twice per tick and Bad Breath never ended.
// On draw-only passes the call at 0x45fe63 now only calls each live node's draw callback (PC row MAG-020).
// Off with "speed fixes off" or "family-X node fix off".
#pragma clang section text=".cave2"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom20 = 0;    // "family-X node fix off" option

void m20_walk_fn(u8* head);                          // 0x4628e0
#ifdef FFX60_PCROWS
int m26_draw(u8* n, void (*cb)(u8*));                // pcrows.c
#endif
void* game_dec(u32 id);                              // 0x17d8c0: handle id -> object

void m20_walk(u8* head) {
    if (cfg_nofix || cfg_nom20 || g.kind != K_DRAW) { m20_walk_fn(head); if (head) g.n_m20run++; return; }
    int guard = 0;
    for (u8* n = head; n && guard < 4096; n = (u8*)game_dec(*(u32*)(n + 8)), guard++) {
        void (*cb)(u8*) = *(void (**)(u8*))(n + 0xd8);
#ifdef FFX60_PCROWS
        if (n != head && cb && !(*(u32*)n & 4) && m26_draw(n, cb)) continue;
#endif
        if (cb && !(*(u32*)n & 4)) cb(n);
    }
    g.n_m20draw++;
}

static void m20_report(void) {
    if (g.n_m20draw || g.n_m20run) logf("1s mag020: family-X node walks draw-only %u full %u", g.n_m20draw, g.n_m20run);
    g.n_m20draw = g.n_m20run = 0;
}

#pragma clang section text=""

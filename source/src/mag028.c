// 5c, MAG-028 (prepared 2026-12-18, not yet tested on hardware; needs --particles): particle pause flag leftovers.
//
// Included in ffx60.c only when built with `tools/build.py --mag028` (defines FFX60_MAG028).
// Magic modules write the particle pause flag 0x189ea1c8 = (exec == 0) from their draw. At stock exec is never 0, so
// each logic pass starts with the flag at the value the game's setter asked for; with our draw-only passes a module's
// draw leaves it at 1, and if the module then unloads every particle program stays frozen (PC: Death then Life, the
// battle waits forever for magic_0114's end signal).
// The game's setter 0x1ec5f0 (`lea rax,[flag]; mov [rax],edi; ret`, PC FUN_0072a750) now jumps to m28_set, which
// remembers the wanted value. At the start of each non-draw pass, a flag at 1 while the game wanted 0 is reset to 0
// if a magic module (PRX caller of Ppp_ProgramStep, seen by particles.c) ran recently. Off with "speed fixes off" or
// "pause flag fix off".
#pragma clang section text=".cave2"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom28 = 0;    // "pause flag fix off" option

extern volatile s32 game_del_list;           // 0xe6f2f0: count, then up to 5 object ids

void m28_set(int v) { g.m28_wanted = v; game_ppp_pause = v; }

static void m28_pre(int kind) {
    if (g.m28_prx) { g.m28_prx = 0; g.m28_dirty = 120; }    // particles.c: a PRX stepped a program this pass
    if (cfg_nofix || cfg_nom28 || kind == K_DRAW) return;
    // Bug of the original game (crash rip 0x118838 / 0x1188a8, also at 30 fps, 2026-12-23): events 630..637 put objects on
    // a delete list that only the end of an event 622..629 empties; left over from the previous battle it frees them
    // again. State 4 = a battle is about to start (always from "no battle", before its event): nothing on it is valid.
    if (game_btl_state == 4) game_del_list = 0;
    s32 v = game_ppp_pause;
    if (v == g.m28_wanted) { if (v == 0 && g.m28_dirty) g.m28_dirty--; return; }
    if (!g.m28_dirty || g.m28_wanted != 0 || v != 1) return;
    game_ppp_pause = 0;
    if (++g.n_m28 <= 20 || g.n_m28 % 100 == 0) logf("mag028: pause flag left at 1 by a magic module, reset (%u)", g.n_m28);
}

#pragma clang section text=""

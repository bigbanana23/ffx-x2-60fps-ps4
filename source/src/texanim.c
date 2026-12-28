// 5b, TEXANIM-001 (prepared 2026-12-17, not yet tested on hardware): character texture animation (UV scroll /
// flipbook, e.g. water textures on actors) steps only on logic passes.
//
// Included at the end of ffx60.c only when built with `tools/build.py --texanim` (defines FFX60_TEXANIM).
// The skeleton job (0x32cab0, worker threads) calls the stepper 0x253f30(id = a+0x7a8, a+8, a+0x910) at 0x32cbe7
// on every pass, so it runs 2x at 60 fps (PC FUN_0077c8d0 from Ch_SkeletonJob 0x83362F). On draw-only passes the
// call is skipped. g.kind is set by pace_pre on the game thread before the job is dispatched.
// Off together with the other speed fixes ("speed fixes off" option).
#pragma clang section text=".cave2"

void texanim_step(int id, void* b, void* c);         // 0x253f30: per-type dispatch, table 0x18a0f840 (stride 0x38)

__attribute__((section(".cfg"), used)) const volatile u8 cfg_notexanim = 0; // "texture animation fix off" option

void texanim_hook(int id, void* b, void* c) {
    if (!cfg_nofix && !cfg_notexanim && g.kind == K_DRAW) { __atomic_add_fetch(&g.n_texskip, 1, __ATOMIC_RELAXED); return; }
    __atomic_add_fetch(&g.n_texrun, 1, __ATOMIC_RELAXED);
    texanim_step(id, b, c);
}

#pragma clang section text=""

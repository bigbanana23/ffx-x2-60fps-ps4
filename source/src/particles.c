// 5b, MAG-006 + MAG-029 (prepared 2026-12-17, not yet tested on hardware): particle programs step once per tick.
//
// Included at the end of ffx60.c only when built with `tools/build.py --particles` (defines FFX60_PARTICLES).
// Ppp_ProgramStep (0x1fa630, PC 0x712250) advances a particle program's clock (prog+8 += prog+0x10, prev at +0xc)
// and runs its ops; it is called on every pass, so magic / battle particles run 2x at 60 fps. The engine has a
// pause flag (0x189ea1c8, PC DAT_0230fd34): set, the program still draws but its clock, age and ops do not advance.
//
// The entry of 0x1fa630 jumps here (5-byte jmp over `push rbp; mov rbp,rsp; push r15`; ppp_tramp replays those
// and continues at 0x1fa636), so every caller is caught, including the magic PRX modules (they reach it through
// a relocated function table at 0xa5e030+0x818, not by a direct call). On draw-only passes:
//  - PRX callers (return address outside the game ELF): stepped with the pause flag set (MAG-006);
//  - the effect-unit particle call 0x2f4519 (PC FUN_008008b0, "RUN particle data": battle orbs, Wakka's ball,
//    enemy breath): paused the same way (MAG-029);
//  - other ELF callers (0x23fb23, 0x24038b, 0x2404b2 OPU / BG list, 0x461ef8, 0x6030d0): stock. Pausing the OPU
//    and BG list callers crashed on PC;
//  - a program that has never advanced (clock and prev 0) steps unpaused: a paused first step draws with unset
//    state (PC crash, MAG-006-FRESH).
// The flag is saved and restored around the call, so values set by magic modules / event scripts survive.
// The spawn loop inside the step (0x1fa683, not gated by the flag) is left alone, as on PC (MAG-006-SPAWN=0).
// Off together with the other speed fixes ("speed fixes off" option).
#pragma clang section text=".cave2"

extern volatile s32 game_ppp_pause;                  // 0x189ea1c8
extern char exe_lo[], exe_hi[];                      // game ELF image: BASE .. BASE + 0x9e4000
#ifdef FFX60_PCROWS
extern char ppp_ret_famx[];
#endif
extern char ppp_ret_unit[];                          // 0x2f451e: return address of the effect-unit call (MAG-029)
extern char ppp_ret_sphere[];                        // 0x603192: Sphere Grid particle step return (UI-SPH-002)
#ifdef FFX60_UI
extern const volatile u8 cfg_noui;                   // src/ui.c (included later)
#endif
int ppp_tramp(void* prog, u32 flags);                // original Ppp_ProgramStep (prologue replayed, see below)

__attribute__((section(".cfg"), used)) const volatile u8 cfg_noppp = 0;    // "particle fix off" option

#ifdef FFX60_FIELDFX
void fx_newborn(u8* prog, u64* save, int back);      // fieldfx.c
#endif

__attribute__((minsize)) int ppp_hook(void* prog, u32 flags) {
#ifdef FFX60_MAGMODS
    { char* r = (char*)__builtin_return_address(0); if (r < exe_lo || r >= exe_hi) g.mm_act = 1; }   // src/magmods.c
#endif
#ifdef FFX60_MAG028
    { char* r = (char*)__builtin_return_address(0); if (r < exe_lo || r >= exe_hi) g.m28_prx = 1; }   // src/mag028.c
#endif
    if (cfg_nofix || cfg_noppp || g.kind != K_DRAW) return ppp_tramp(prog, flags);
    char* ret = (char*)__builtin_return_address(0);
    int unit = ret == ppp_ret_unit;
#ifdef FFX60_UI
    if (ret == ppp_ret_sphere && !cfg_noui) unit = 1;  // UI-SPH-002: Sphere Grid particles (0x60318d) paused too
#endif
#ifdef FFX60_PCROWS
    if (ret == ppp_ret_famx) unit = 1;               // MAG-026: family-X record particle programs (0x461ef8)
#endif
    if (!unit && ret >= exe_lo && ret < exe_hi) {
        __atomic_add_fetch(&g.n_ppexe, 1, __ATOMIC_RELAXED);
        return ppp_tramp(prog, flags);
    }
    const s32* p = (const s32*)prog;
    if (p[2] == 0 && p[3] == 0) {                    // +8 clock, +0xc previous clock: never advanced
        __atomic_add_fetch(&g.n_ppfresh, 1, __ATOMIC_RELAXED);
        return ppp_tramp(prog, flags);
    }
    __atomic_add_fetch(unit ? &g.n_ppunit : &g.n_ppprx, 1, __ATOMIC_RELAXED);
    s32 saved = game_ppp_pause;
#ifdef FFX60_FIELDFX
    u64 nb[32];
    if (!saved) fx_newborn((u8*)prog, nb, 0);        // FX-NEWBORN, see fieldfx.c
#endif
    game_ppp_pause = 1;
    int r = ppp_tramp(prog, flags);
    game_ppp_pause = saved;
#ifdef FFX60_FIELDFX
    if (!saved) fx_newborn((u8*)prog, nb, 1);
#endif
    return r;
}

__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl ppp_tramp\n"
    "ppp_tramp:\n"
    "  push %rbp\n"                                  // the 6 bytes the entry jmp replaced (55 48 89 e5 41 57)
    "  mov %rsp, %rbp\n"
    "  push %r15\n"
    "  jmp ppp_step_cont\n"                          // 0x1fa636: push r14 ...
    ".text\n");

#pragma clang section text=""

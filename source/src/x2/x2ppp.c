// test7, group X2_PPP: particle programs advance once per tick and are drawn on every pass. Ports of PC MAG-006 (with
// FRESH), FX-010 (SPAWN, KEYADD, LOOPDEFER), FX-010-DRAWOPS, FX-012, MAG-036 and MENU-003.
//
// The engine has a particle pause flag (0x1467850): while it is set, a step draws the particles but does not advance
// clock, age or ops. On draw-only passes the steps run with the flag set. Ppp_ProgramStep (0x5445a0) has three callers
// in the game file (all hooked) and one service slot, PC +0xb00, that the magic modules copy at start (806 of 825,
// tools/x2/x2mods.py who b00), so its entry stays stock. The compiler inlined the particle restart, the spawn loop and the
// sub-particle step that PC hooks as calls: small stubs at the end of this file, spawn times masked in C instead.
// Evidence for every address: analysis/x2/PLAN_X2.md.
#pragma clang section text=".cave2"

extern volatile s32 ppp_pause;                       // 0x1467850
int  ppp_step(void* prog, u32 flags);                // 0x5445a0, nonzero = the program ended
int  ppp_field_step(void* prog, u32 flags);          // 0x5456c0, map particles
void ppp_override(void* prog);                       // 0x3c9360: the step's first call, may clear the pause flag
u8*  game_dec(u32 handle);                           // 0x18e750: 32-bit handle -> pointer
#ifdef X2_FAMX
CFG u8 cfg_nofamx;                                   // x2famx.c
#endif
CFG u8 cfg_noppp = 0;                                // "particle fix off"
CFG u8 cfg_norestart = 0;                            // "particle restart hold off" (LOOPDEFER)
enum { P_CLOCK = 8, P_PREV = 0xc, P_NSPAWN = 0x18, P_LIST = 0x38, P_SPAWN = 0x50, SP_SIZE = 0x18, SP_TIME = 0x10,
       RQ_MAX = 1024, RQ_AGE = 16, MASK_MAX = 128 };

struct ppp {
    s32 in_paused;                                   // inside one of our paused steps
    void* tracked;                                   // program whose step collects restarts now
#ifdef X2_LATE
    struct { u8* prog; u8* part; u64 pass; s32 age; u32 desc; } rq[RQ_MAX]; u32 n_rq, n_late;      // same size: desc is in the padding
#else
    struct { u8* prog; u8* part; u64 pass; s32 age; } rq[RQ_MAX]; u32 n_rq;
#endif
    u32 n_paused, n_unit, n_fresh, n_field, n_ffresh, n_masked, n_defer, n_apply, n_drop, n_full, n_ov;     // per second
#ifdef X2_NEWB
    struct { u8* a; u8* z; u32 n; } nb[128];         // per group: newborns taken out (first, last, number)
    struct { s32* at; s32 time; } sm[128];           // spawn times masked in a battle step
    u32 rng[2]; int rng_taken; u32 n_newb, n_bmask, n_rng;
#endif
};
#ifdef X2_LATE
CFG u8 cfg_nolate = 0;                               // "late particle restart fix off"
enum { RQ_KEEP = 384 };                              // more entries than this: old ones of other programs go first
#endif
#define PP (*g.ppp)
static s32 pi(const void* p, u32 o) { return *(const volatile s32*)((const u8*)p + o); }
static int ppp_off(void) { return gp_magic != MAGIC || !g.ppp || cfg_nofix || cfg_noppp; }

// ---- LOOPDEFER: a looping particle that reached its end is put back to its birth state at the end of a step. The stock
// game never draws that state, a paused step would. The restart waits for the start of the program's next real step.
int ppp_restart_ask(u8* part) {                      // from the stubs: 1 = held back
    if (gp_magic != MAGIC || !g.ppp || !PP.tracked) return 0;
    if (PP.n_rq >= RQ_MAX) { PP.n_full++; return 0; }
    // Wait one step before the end age: at the end age the six ops 0x5873a0 0x588490 0x589510 0x58a870 0x58b820 0x58c8e0
    // step the age back themselves during the paused step. The same thing crashed FFX (bsil0500, src/fieldfx.c fx_defer).
    *(s32*)(part + 0x18) -= 0x1000;                  // the step at 0x544ef3 / 0x545c73 has just added 0x1000
#ifdef X2_LATE
    PP.rq[PP.n_rq].desc = *(u32*)(part + 0x10);
#endif
    PP.rq[PP.n_rq].prog = (u8*)PP.tracked; PP.rq[PP.n_rq].part = part; PP.rq[PP.n_rq].age = pi(part, 0x18); PP.rq[PP.n_rq++].pass = g.passes;
    PP.n_defer++;
    return 1;
}
static void part_restart(u8* part) {                 // the inlined loop at 0x544fd6: birth age, op state, birth callbacks
    u8* d = *(u8**)*(u8**)(part + 0x10);
    *(s32*)(part + 0x18) = pi(d, 0x18);
    s32* state = (s32*)(part + pi(d, 0x20) + 0x20);
    int n = *(s16*)(d + 0x26);
    for (int i = 0; i < n; i++) {
        u8* e = d + 0x28 + i * 0x10; u8* op = game_dec(*(u32*)e);
        state[i] = pi(e, 8);
        void (*birth)(void*, void*) = op ? *(void (**)(void*, void*))(op + 0x40) : 0;
        if (birth) birth(part, e);
    }
}
static int in_list(const u8* prog, const u8* part) {
    const u8* p = *(u8* const*)(prog + P_LIST);
    for (int k = 0; p && k < 8192; k++, p = *(u8* const*)p) if (p == part) return 1;
    return 0;
}
#ifdef X2_LATE
// ---- LATE (test16, 2026-12-25) = FX-LATE of FFX (src/fieldfx.c; user report: yellow flashes on water when the camera moved). The game
// does not step programs that are off the screen. Their held restarts were dropped after RQ_AGE passes; back on the screen such
// a particle ran its last tick a second time (colours wrap: wrong colour for one tick) before its end was found again. Now an
// entry waits for its program, however long, and is applied only if the particle is still in the program's list, has the same
// description and age and stands one step before its loop end (description +0x1c). Old entries of other programs are only
// dropped to make room; those of a program that is gone fail the checks when its memory is used by a new one.
static void rq_flush(void* prog, int drop) {
    u32 w = 0, n = PP.n_rq;
    for (u32 i = 0; i < n; i++) {
        u64 old = g.passes - PP.rq[i].pass;
        if (PP.rq[i].prog != prog) { if (old < RQ_AGE || (!cfg_nolate && w + n - i <= RQ_KEEP)) PP.rq[w++] = PP.rq[i]; else PP.n_drop++; continue; }
        u8* q = PP.rq[i].part;
        if (!drop && in_list((u8*)prog, q) && pi(q, 0x18) == PP.rq[i].age && *(u32*)(q + 0x10) == PP.rq[i].desc
            && pi(q, 0x18) + 0x1000 >= pi(**(u8***)(q + 0x10), 0x1c)) {
            part_restart(q); PP.n_apply++; PP.n_late += old >= RQ_AGE;
        } else PP.n_drop++;
    }
    PP.n_rq = w;
}
#else
static void rq_flush(void* prog, int drop) {         // entries of programs that no longer step are dropped after RQ_AGE passes:
    u32 w = 0, n = PP.n_rq;                          // such a particle is past its end and restarts by itself later
    for (u32 i = 0; i < n; i++) {
        if (PP.rq[i].prog != prog) { if (g.passes - PP.rq[i].pass < RQ_AGE) PP.rq[w++] = PP.rq[i]; else PP.n_drop++; continue; }
        if (!drop && in_list((u8*)prog, PP.rq[i].part) && pi(PP.rq[i].part, 0x18) == PP.rq[i].age) {   // age: slot not reused
            part_restart(PP.rq[i].part); PP.n_apply++;
        } else PP.n_drop++;
    }
    PP.n_rq = w;
}
#endif

typedef int step_fn(void*, u32);
static int run_step(step_fn* step, void* prog, u32 flags) {          // a step with the pause state as it is
    int paced = g.kind != K_STOCK && !cfg_norestart, paused = ppp_pause != 0;
    if (PP.n_rq && (!paced || !paused)) rq_flush(prog, 0);
    void* outer = PP.tracked;
    PP.tracked = paced ? prog : 0;
    int r = step(prog, flags);
    PP.tracked = outer;
    if (r && PP.n_rq) rq_flush(prog, 1);
    return r;
}
#ifdef X2_NEWB
// ---- NEWB (test14), X2-RNG + newborns = FX-NEWBORN of FFX (src/fieldfx.c; found there by a map whose sand was 3x too thick).
// All effects share one simple random generator (23 bit LFSR 0xb34080, started flag 0xc10994). Emitters ask it "spawn now?", so
// their luck depends on what was drawn from it just before. On draw-only passes (1) draw ops took numbers: state put back after the
// pass; (2) particles born in the last logic step (age 0) did their one-time random set-up there and were drawn in raw birth state:
// taken out of their group for the held step. Birth 0x533ff0 puts a new one right behind the group's first, or, once the
// first was freed, new ones can lead the group. Left alone (would blink): looping groups (a restart sets the age back) and groups that
// live < 8 ticks. (3) The battle step started groups that are due on draw-only passes too: times masked, as in the map step.
CFG u8 cfg_nonewb = 0;                               // "new particle fix off"
extern u32 game_fx_rng, game_fx_rng_on;              // 0xb34080, 0xc10994
enum { GR_FIRST = 8, GR_COUNT = 0x14, NB_MAX = 128 };
static __attribute__((noinline, minsize)) void newborn_out(u8* prog) {
    u8* e = *(u8**)(prog + P_SPAWN); s32 n = pi(prog, P_NSPAWN);
    for (s32 k = 0; k < NB_MAX; k++) PP.nb[k].n = 0;
    for (s32 k = 0; e && k < NB_MAX && k < n; k++, e += SP_SIZE) {
        u8* f = *(u8**)(e + GR_FIRST); u16* cnt = (u16*)(e + GR_COUNT); const s32* d = *(const s32**)e;
        if (!f || !*cnt || !d || d[5] < 0x8000 || d[7] <= d[5]) continue;
        int lead = !pi(f, 0x18);                     // the first one is new itself
        u8* p = lead ? f : *(u8**)f; u8* z = 0; u32 c = 0, max = lead ? *cnt : *cnt - 1u;
        for (; p && c < max && !pi(p, 0x18); c++) { z = p; p = *(u8**)p; }
        if (!c) continue;
        PP.nb[k].a = lead ? f : *(u8**)f; PP.nb[k].z = lead ? 0 : z; PP.nb[k].n = c; PP.n_newb += c;
        *cnt = (u16)(*cnt - c);
        if (!lead) *(u8**)f = p;                     // first -> behind the new ones
        else if (*cnt) *(u8**)(e + GR_FIRST) = p;    // group starts at its first old one
    }
}
static __attribute__((noinline, minsize)) void newborn_back(u8* prog) {
    u8* e = *(u8**)(prog + P_SPAWN); s32 n = pi(prog, P_NSPAWN);
    for (s32 k = 0; k < NB_MAX && k < n && e; k++, e += SP_SIZE) {
        u32 c = PP.nb[k].n;
        if (!c) continue;
        if (PP.nb[k].z) { u8* f = *(u8**)(e + GR_FIRST); *(u8**)PP.nb[k].z = *(u8**)f; *(u8**)f = PP.nb[k].a; }
        else *(u8**)(e + GR_FIRST) = PP.nb[k].a;
        *(u16*)(e + GR_COUNT) = (u16)(*(u16*)(e + GR_COUNT) + c);
    }
}
static __attribute__((noinline, minsize)) s32 battle_mask(u8* prog) {
    u8* sp = *(u8**)(prog + P_SPAWN); s32 n = pi(prog, P_NSPAWN), clock = pi(prog, P_CLOCK), k = 0;
    for (s32 i = 0; sp && i < n && k < NB_MAX; i++) {
        s32* t = (s32*)(sp + i * SP_SIZE + SP_TIME);
        if (*t <= clock) { PP.sm[k].at = t; PP.sm[k++].time = *t; *t = 0x7fffffff; }
    }
    PP.n_bmask += (u32)k;
    return k;
}
__attribute__((noinline, minsize)) void newb_pre(int kind) {         // start / end of a pass (x2fix.c)
    if (!g.ppp) return;
    PP.rng_taken = kind == K_DRAW && !ppp_off() && !cfg_nonewb;
    if (PP.rng_taken) { PP.rng[0] = game_fx_rng; PP.rng[1] = game_fx_rng_on; }
}
__attribute__((noinline, minsize)) void newb_post(void) {
    if (!g.ppp || !PP.rng_taken) return;
    PP.rng_taken = 0;
    if (game_fx_rng == PP.rng[0] && game_fx_rng_on == PP.rng[1]) return;
    game_fx_rng = PP.rng[0]; game_fx_rng_on = PP.rng[1]; PP.n_rng++;
}
#endif

static int paused_step(step_fn* step, void* prog, u32 flags) {
    s32 keep = ppp_pause;                            // modules and event scripts write the flag too
#ifdef X2_NEWB
    int nb = !keep && !cfg_nonewb;                   // the game's own pause shows them on every pass: leave that alone
    s32 k = nb && step == ppp_step ? battle_mask((u8*)prog) : 0;
    if (nb) newborn_out((u8*)prog);
#endif
    ppp_pause = 1; PP.in_paused++;
    int r = step(prog, flags);
    PP.in_paused--; ppp_pause = keep;
#ifdef X2_NEWB
    if (nb) newborn_back((u8*)prog);
    while (k > 0) { k--; *PP.sm[k].at = PP.sm[k].time; }
#endif
    return r;
}
static int fresh(const void* prog) { return pi(prog, P_CLOCK) == 0 && pi(prog, P_PREV) == 0; }   // never advanced: step it

static int program_step(void* prog, u32 flags, u32* count) {
    if (ppp_off() || PP.in_paused) return ppp_step(prog, flags);
    if (g.kind != K_DRAW) return run_step(ppp_step, prog, flags);
    if (fresh(prog)) { PP.n_fresh++; return run_step(ppp_step, prog, flags); }
    ++*count;
    return paused_step(ppp_step, prog, flags);
}
int ppp_module_hook(void* prog, u32 flags) { return program_step(prog, flags, &PP.n_paused); }          // service slot (MAG-006)
int ppp_unit_hook(void* prog, u32 flags) { return program_step(prog, flags, &PP.n_unit); }              // MAG-036, MENU-003
int ppp_stock_hook(void* prog, u32 flags) {                          // family-X records (MAG-026)
#ifdef X2_FAMX
    if (!cfg_nofamx) return program_step(prog, flags, &PP.n_unit);
#endif
    if (ppp_off() || PP.in_paused) return ppp_step(prog, flags);
    return run_step(ppp_step, prog, flags);
}
void ppp_override_hook(void* prog) {
    if (gp_magic == MAGIC && g.ppp && PP.in_paused) { PP.n_ov++; return; }
    ppp_override(prog);
}
// FX-010: map particles. Spawning ignores the pause flag, so the start times that are due are masked during the paused step.
int ppp_field_hook(void* prog, u32 flags) {
    if (ppp_off() || PP.in_paused) return ppp_field_step(prog, flags);
    if (g.kind != K_DRAW) return run_step(ppp_field_step, prog, flags);
    if (fresh(prog)) { PP.n_ffresh++; return run_step(ppp_field_step, prog, flags); }
    u8* sp = *(u8**)((u8*)prog + P_SPAWN); s32 n = pi(prog, P_NSPAWN), clock = pi(prog, P_CLOCK), k = 0;
    struct { s32* at; s32 time; } mask[MASK_MAX];
    for (s32 i = 0; sp && i < n && k < MASK_MAX; i++) {
        s32* t = (s32*)(sp + i * SP_SIZE + SP_TIME);
        if (*t <= clock) { mask[k].at = t; mask[k++].time = *t; *t = 0x7fffffff; }
    }
    int r = paused_step(ppp_field_step, prog, flags);
    for (s32 i = 0; i < k; i++) *mask[i].at = mask[i].time;
    PP.n_field++; PP.n_masked += (u32)k;
    return r;
}

COLD_BEGIN
static void ppp_init(void) {
    struct ppp* p = (struct ppp*)malloc(sizeof *p);
    if (!p) { logf("particles: NO MEMORY, off"); return; }
    memset(p, 0, sizeof *p);
    g.ppp = p;
    int s = svc_patch(0xb00, (const void*)ppp_step, (const void*)ppp_module_hook);
    logf("particles: %s (service slot %d, restart hold %s)", cfg_nofix || cfg_noppp ? "off" : "on", s, cfg_norestart ? "off" : "on");
}
static void ppp_report(void) {
    if (!g.ppp) return;
    if (PP.n_paused || PP.n_unit || PP.n_fresh || PP.n_field || PP.n_ffresh)
        logf("1s particles: held module %u unit/menu %u map %u | first steps %u/%u spawns masked %u override %u | restarts held %u "
             "applied %u dropped %u full %u queue %u", PP.n_paused, PP.n_unit, PP.n_field, PP.n_fresh, PP.n_ffresh, PP.n_masked, PP.n_ov,
             PP.n_defer, PP.n_apply, PP.n_drop, PP.n_full, PP.n_rq);
#ifdef X2_LATE
    if (PP.n_late) logf("1s late restarts applied: %u", PP.n_late);
    PP.n_late = 0;
#endif
#ifdef X2_NEWB
    if (PP.n_newb || PP.n_rng || PP.n_bmask) logf("1s new particles: held back %u, battle spawns masked %u, random state put back %u", PP.n_newb, PP.n_bmask, PP.n_rng);
    PP.n_newb = PP.n_bmask = PP.n_rng = 0;
#endif
    PP.n_paused = PP.n_unit = PP.n_fresh = PP.n_field = PP.n_ffresh = PP.n_masked = PP.n_ov = PP.n_defer = PP.n_apply = PP.n_drop = PP.n_full = 0;
}
COLD_END
#undef PP
#pragma clang section text=""

#ifndef X2_HOSTTEST
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    // restart of a looping particle (r14 = particle, r15 = its description), at 0x544fd6 and 0x545d40. Replaces
    // mov eax,[r15+0x18]; mov [r14+0x18],eax. Held back: on to the next particle.
    ".macro RESTART name, skip\n"
    "\\name:\n"
    "  sub $8, %rsp\n  mov %r14, %rdi\n  call ppp_restart_ask\n  add $8, %rsp\n"
    "  test %eax, %eax\n  je 1f\n  add $8, %rsp\n  jmp \\skip\n"
    "1: mov 0x18(%r15), %eax\n  mov %eax, 0x18(%r14)\n  ret\n"
    ".endm\n"
    ".globl ppp_restart1\n.globl ppp_restart2\n"
    "RESTART ppp_restart1, rst_next1\n"
    "RESTART ppp_restart2, rst_next2\n"
    // KEYADD, pppKeLnsLp 0x550c71: mov eax,[r14]; cmp eax,[rbx+0x18]; (jne). Paused: never equal.
    ".globl ppp_keyadd\nppp_keyadd:\n"
    "  cmpl $0, ppp_pause(%rip)\n  jne 1f\n  mov (%r14), %eax\n  cmp 0x18(%rbx), %eax\n1: ret\n"
    // DRAWOPS: pppDrawShapeCamera / DisPos draw while paused, their sub-particles do not step (jle end at the loop head)
    ".globl ppp_sub1\nppp_sub1:\n  jle 1f\n  cmpl $0, ppp_pause(%rip)\n  jne 1f\n  jmp dsc_loop\n1: jmp dsc_end\n"
    ".globl ppp_sub2\nppp_sub2:\n  jle 1f\n  cmpl $0, ppp_pause(%rip)\n  jne 1f\n  jmp dsd_loop\n1: jmp dsd_end\n"
    // DisPos gate: past the spawn code to the draw, with the spill that the skipped code makes
    ".globl ppp_gate2\nppp_gate2:\n  mov %r15, -0x278(%rbp)\n  jmp dsd_draw\n"
    // TAIL3, pppKeShpTail3: its step on skipped renders (0x55a437) only when not paused
    ".globl ppp_tail3\nppp_tail3:\n  cmpl $0, ppp_pause(%rip)\n  jne 1f\n  mov 8(%rbx), %eax\n  mov -0x180(%rbp), %rcx\n"
    "  add %eax, 0x2b0(%r12,%rcx)\n1: jmp t3_end\n"
    ".text\n");
#endif

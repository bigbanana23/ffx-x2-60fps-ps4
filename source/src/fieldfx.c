// 5b, FX-010 (prepared 2026-12-17, not yet tested on hardware): field / map particle programs (rain, lightning,
// field lights, pyreflies, battle-entry shatter) step once per tick.
//
// Included at the end of ffx60.c only when built with `tools/build.py --fieldfx` (defines FFX60_FIELDFX).
// The field particle step 0x1fa7a0 (PC FUN_007122f0, "pppFpLoop step"; only caller 0x1eb37d) runs on every pass,
// so field particles run 2x at 60 fps. Its call is redirected to fx_hook. On draw-only passes:
//  - the step runs with the particle pause flag 0x189ea1c8 set (saved / restored), like MAG-006 does for PRX
//    programs; a program that never advanced (+8 clock and +0xc previous both 0) steps unpaused (PC: a paused
//    first step draws unset state);
//  - its spawn loop (0x1fa810..0x1fa87a, calls 0x1ec8b0; not gated by the pause flag) is skipped (FX-010-SPAWN):
//    `mov eax,[r15+0x18]; test eax,eax` at 0x1fa810 jumps to fx_spawn, which goes to 0x1fa87c (after the loop)
//    while fx_skip is set.
// FX-010-DRAWOPS (static patches, active whenever the pause flag is set, also for MAG-006 and the game's own pause):
//  - two camera-facing shape ops 0x214950 / 0x215b60 (PC pppDrawShapeCamera 0x747540 / ...DisPos 0x748790) skip
//    spawn + draw + integrate while paused, so paused frames drew nothing (flicker). On PS4 the three parts are
//    inlined: spawn 0x214cb2..0x214f2e, draw 0x214f2e..0x215818, integrate 0x215818..0x2159a0 (op 2: 0x215eb5,
//    0x21614c, 0x216a69..0x216bf0). The pause gate jne (0x214c91 / 0x215e91) now goes to fx_g1 / fx_g2, which do
//    what the game's own "no spawn" path (+0x1d byte set) does and jump to the draw; the integrate entry jumps to
//    fx_i1 / fx_i2, which leave to the op's end while paused.
//  - pyrefly op 0x234b40 (PC 0x750620): its outer pause gate jne 0x234b9f is NOPed (build.py RAW), so it draws
//    while paused; its +0x290 counter add keeps its own pause checks (0x234bcf, 0x235b47).
// Not ported (PC sub-switches): LOOPDEFER, FREEDEFER, KEYADD (Besaid ruins light shafts), EXTRAP / INTERP.
// "field particle fix off" option: no pause / spawn skip (the draw-op patches stay; they only act while paused).
#pragma clang section text=".cave2"
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)   // the caves are full

extern volatile s32 game_ppp_pause;                   // 0x189ea1c8 (also declared in particles.c)
int fx_step(void* prog, u32 flags);                   // 0x1fa7a0
#ifdef FFX60_PCROWS
void fx_free_now(u8* prog, u8* part);                 // pcrows.c
#endif
extern volatile u8 fx_skip;                           // g + 0x3f8: 1 during a draw-only field particle step

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nofx = 0;     // "field particle fix off" option

// ---- FX-010-LOOPDEFER (test 12). At the end of a logic step the step restarts looping particles that reached their
// loop end (inlined at 0x1fad19, PC FUN_00712d20 called from 0x71723D): age +0xc = loop start def+0x18, every op's
// data word reset to its first key and its reset callback (op object +0x40) run = birth state. Stock draws nothing
// before the next tick's ops have run on it; with FX-010 the paused frame in between drew raw birth state (PC:
// pyrefly river blinks). The stub fx_rs asks fx_defer: during a paced logic step the restart is queued, and the
// queue is replayed (fx_restart, same code in C) at the start of that program's next logic step, before its ops.
// A queued entry is replayed only if the particle still has the same id word (+8) and age; dropped if the program
// ends (step returns non-zero) or the queue is full (then the restart runs at once, stock).
// ---- draw-op log (test 12, diagnostic): on paused steps each program's particle defs are walked once per
// (program, first def) and every op function not seen before is logged ("fieldfx op: ..."), so the ops of an
// effect that flickers (save sphere) can be matched offline against the functions that skip drawing while paused.
void* game_dec(u32 id);                               // 0x17d8c0: handle id -> object
extern void* volatile game_ppp_cur;                   // 0x189ea2d0: program being stepped (ops read it)
extern volatile u32 game_frame_ctr;                   // 0x18c2d170: +1 every pass (queue stamps)
enum { FXQ_N = 256, FXOP_N = 256, FXSEEN_N = 64 };
struct fxq { void* prog; u8* part; u32 id; s32 age; u32 stamp; u32 free; };   // free: FREEDEFER (pcrows.c)
struct fxdiag { u64 seen[FXSEEN_N]; u32 seen_i; u32 nfn; u64 fn[FXOP_N]; };

static void fx_restart(u8* part) {
    u8* d = (u8*)game_dec(*(u32*)game_dec(*(u32*)(part + 8)));
    *(s32*)(part + 0xc) = *(s32*)(d + 0x18);
    int n = *(s16*)(d + 0x26);
    u32* data = (u32*)(part + *(s32*)(d + 0x20));
    for (int i = 0; i < n; i++) {
        u8* op = d + 0x28 + 0x10 * i;
        u8* o = (u8*)game_dec(*(u32*)op);
        data[i] = *(u32*)(op + 8);
        if (o) {
            void (*cb)(u8*, u8*) = *(void (**)(u8*, u8*))(o + 0x40);
            if (cb) cb(part, op);
        }
    }
}

int fx_defer(u8* part) {                              // from fx_rs: 1 = queued (skip the inlined restart)
    struct fxq* q = (struct fxq*)g.fx_q;
    if (!g.fx_deferring || !q || g.fx_qn >= FXQ_N) return 0;   // full: restart at once (stock)
    // Wait at the last age the ops know: at the end age itself the six ops with sub-particles / trails (0x214950 0x215b60
    // 0x216f60 0x218870 0x219a60 0x21ad90) set the age back one step on the draw-only pass, so the replay below never
    // matched: never restarted, and bsil0500 crashed 5..25 s after entering (2026-12-23). Same in pcrows.c fx_defer_free.
    *(s32*)(part + 0xc) -= 0x1000;
    q[g.fx_qn++] = (struct fxq){ g.fx_cur, part, *(u32*)(part + 8), *(s32*)(part + 0xc), game_frame_ctr, 0 };
    g.n_fxdefer++;
    return 1;
}

// Is part still in the program's particle chain (head id prog+0x38, next id part+0, as the step's tail walks it)?
static int fx_in_prog(u8* prog, u8* part) {
    u8* p = (u8*)game_dec(*(u32*)(prog + 0x38));
    for (int k = 0; p && k < 4096; k++) {
        if (p == part) return 1;
        p = (u8*)game_dec(*(u32*)p);
    }
    return 0;
}

// Test 12 crashed at a room transition: the old room's programs were torn down with restarts still queued, and the
// new room's programs (same slots) replayed them on freed particles. Since then the particle must still be in the
// program's chain (PC part_in_prog) before its id / age are compared.
// FX-LATE (2026-12-25, user report: yellow flashes on the water of the Submerged Ruins): the game does not step programs
// that are off the screen, and an entry older than 4 passes used to be dropped. When such a program came back its ops ran
// the last tick a second time (colours wrapped: blue gone) before the end was found again. Now an entry waits for its
// program, however long, and is replayed only if the particle still stands one step before its end (def +0x1c loop end,
// +0x14 life for a free). Old entries of other programs (left rooms) are dropped only when the queue gets full.
enum { FXQ_AGE = 4, FXQ_ROOM = 64 };
static void fx_flush(void* prog, int drop) {
    struct fxq* q = (struct fxq*)g.fx_q;
    u32 w = 0, now = game_frame_ctr;
    for (u32 i = 0; i < g.fx_qn; i++) {
        struct fxq e = q[i];
        if (e.prog != prog && (now - e.stamp <= FXQ_AGE || w + g.fx_qn - i <= FXQ_N - FXQ_ROOM)) { q[w++] = e; continue; }
        if (e.prog == prog && !drop && fx_in_prog((u8*)prog, e.part) &&
            *(u32*)(e.part + 8) == e.id && *(s32*)(e.part + 0xc) == e.age &&
            e.age + 0x1000 >= ((s32*)game_dec(*(u32*)game_dec(e.id)))[e.free ? 5 : 7]) {
#ifdef FFX60_PCROWS
            if (e.free) { fx_free_now((u8*)prog, e.part); continue; }
#endif
            fx_restart(e.part); g.n_fxapplied++;
        }
        else g.n_fxdropped++;
    }
    g.fx_qn = w;
}

#ifdef FFX60_FXDIAG            // draw-op log: left out since 2026-12-23 (no room in the caves)
static void fx_note_fn(struct fxdiag* D, u64 fn, int slot, void* prog, u32 defid) {
    if (!fn) return;
    for (u32 i = 0; i < D->nfn; i++) if (D->fn[i] == fn) return;
    if (D->nfn < FXOP_N) D->fn[D->nfn++] = fn;
    logf("fieldfx op: fn 0x%x slot +0x%x (prog %x def %x)", (u32)(fn - 0x400000), slot, (u32)(u64)prog, defid);
}

static void fx_walk(void* prog) {
    struct fxdiag* D = (struct fxdiag*)g.fx_diag;
    u8* P = (u8*)prog;
    u8* groups = *(u8**)(P + 0x50);
    int ng = *(s32*)(P + 0x18);
    if (!D || !groups || ng <= 0) return;
    u64 key = (u64)prog ^ ((u64)*(u32*)groups << 40);
    for (int i = 0; i < FXSEEN_N; i++) if (D->seen[i] == key) return;
    D->seen[D->seen_i++ % FXSEEN_N] = key;
    for (int k = 0; k < ng && k < 32; k++) {
        u32 defid = *(u32*)(groups + 0x10 * k);
        u8* d = (u8*)game_dec(defid);
        if (!d) continue;
        int n = *(s16*)(d + 0x26);
        for (int i = 0; i < n && i < 64; i++) {
            u8* o = (u8*)game_dec(*(u32*)(d + 0x28 + 0x10 * i));
            if (!o) continue;
            fx_note_fn(D, *(u64*)(o + 0x08), 0x08, prog, defid);
            fx_note_fn(D, *(u64*)(o + 0x10), 0x10, prog, defid);
            fx_note_fn(D, *(u64*)(o + 0x18), 0x18, prog, defid);
        }
    }
}

#else
#define fx_walk(p) ((void)(p))
#endif

// FX-NEWBORN (2026-12-24). A particle spawned during a logic step gets its first ops at the next one (stock never shows it
// before). The draw-only pass in between drew it in raw birth state, and draw ops with a one-time setup (0x21bf80: random
// flips) did it there, so the random numbers came in another order: with this 23 bit LFSR the emitters then hit far more or
// less often (bika0300 sand: 15 particles instead of 5). Newborns (age 0) sit right behind the first particle of their group
// (0x1eca27 inserts there): take them out of the chain (group entry: +4 first particle id, +0xc u16 count) for the paused step.
// back 0 = take out (field step; battle: particles.c), 1 = put back.  Left alone, they would blink: groups that loop (def: +0x14 life,
// +0x18 loop start, +0x1c loop end <= life; 0x70000000 = no loop), a restart sets the age to 0; and groups living < 8 ticks, where the
// newest one is a large part or all of the picture (djyt0200 lamp: one tick, lit on every second frame only, 2026-12-24).
void fx_newborn(u8* prog, u64* save, int back) {
    u8* e = *(u8**)(prog + 0x50);
    int n = *(s32*)(prog + 0x18);
    if (!e || n > 32) return;
    for (; n > 0; n--, e += 0x10, save++) {
        u16* cnt = (u16*)(e + 0xc);
        u32* f = *cnt | back ? (u32*)game_dec(*(u32*)(e + 4)) : 0;       // first particle: +0 next id, +0xc age
        if (f && !back) {
            s32* d = (s32*)game_dec(*(u32*)e);
            if (!d || d[5] < 0x8000 || d[7] <= d[5]) f = 0;
        }
        if (!f) { if (!back) *save = 0; continue; }
        if (back) { if (*save) { *f = (u32)*save; *cnt = (u16)(*save >> 32); } continue; }
        *save = *f | (u64)*cnt << 32;
        if (!f[3]) { *cnt = 0; continue; }               // all of them are new
        while (*cnt > 1) {
            u32* p = (u32*)game_dec(*f);
            if (!p || p[3]) break;
            *f = *p; --*cnt;
        }
    }
}

int fx_hook(void* prog, u32 flags) {
    if (!g.fx_q) {
        g.fx_q = malloc(FXQ_N * sizeof(struct fxq));
#ifdef FFX60_FXDIAG
        g.fx_diag = malloc(sizeof(struct fxdiag));
        if (g.fx_diag) memset(g.fx_diag, 0, sizeof(struct fxdiag));
#endif
    }
    if (cfg_nofix || cfg_nofx || g.kind != K_DRAW) {
        __atomic_add_fetch(&g.n_fxlogic, 1, __ATOMIC_RELAXED);
        g.fx_n++;
        if (g.fx_qn) { game_ppp_cur = prog; fx_flush(prog, 0); }   // the step sets the same global on entry
        g.fx_deferring = !cfg_nofix && !cfg_nofx && (g.kind == K_LOGIC || g.kind == K_CATCHUP);
        g.fx_cur = prog;
        int r = fx_step(prog, flags);
        g.fx_deferring = 0;
        if (r && g.fx_qn) fx_flush(prog, 1);
        return r;
    }
    int r;
    fx_skip = 1;
    const s32* p = (const s32*)prog;
    if (p[2] == 0 && p[3] == 0) {
        __atomic_add_fetch(&g.n_fxfresh, 1, __ATOMIC_RELAXED);
        r = fx_step(prog, flags);
    } else {
        __atomic_add_fetch(&g.n_fxpaused, 1, __ATOMIC_RELAXED);
        fx_walk(prog);
        s32 saved = game_ppp_pause;
        u64 nb[32];
        if (!saved) fx_newborn((u8*)prog, nb, 0);        // the game's own pause shows them on every pass: leave that alone
        game_ppp_pause = 1;
        r = fx_step(prog, flags);
        game_ppp_pause = saved;
        if (!saved) fx_newborn((u8*)prog, nb, 1);
    }
    fx_skip = 0;
    return r;
}

__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl fx_spawn, fx_g1, fx_g2, fx_i1, fx_i2, fx_rs\n"
    "fx_rs:\n"                                       // from 0x1fad19 (7 bytes: mov [rbp-0x30],r14; mov eax,[rbx+0x18])
    "  mov %r14, -0x30(%rbp)\n"
    "  push %rax\n  push %rcx\n  push %rdx\n  push %rsi\n  push %rdi\n"
    "  push %r8\n  push %r9\n  push %r10\n  push %r11\n"
    "  lea -8(%rsp), %rsp\n"                         // body rsp is 16-aligned; 9 pushes + 8 keep the call aligned
    "  mov %r15, %rdi\n"                             // the particle
    "  call fx_defer\n"
    "  lea 8(%rsp), %rsp\n"
    "  test %eax, %eax\n"
    "  pop %r11\n  pop %r10\n  pop %r9\n  pop %r8\n"
    "  pop %rdi\n  pop %rsi\n  pop %rdx\n  pop %rcx\n  pop %rax\n"
    "  jne fx_rs_skip\n"                             // 0x1fad87: queued, continue with the next particle
    "  mov 0x18(%rbx), %eax\n"
    "  jmp fx_rs_back\n"                             // 0x1fad20: mov [r15+0xc],eax (stock restart)
    "fx_spawn:\n"                                    // from 0x1fa810 (6 bytes: mov eax,[r15+0x18]; test eax,eax)
    "  cmpb $0, fx_skip(%rip)\n"
    "  jne fx_spawn_done\n"                          // 0x1fa87c: after the spawn loop
    "  mov 0x18(%r15), %eax\n"
    "  test %eax, %eax\n"
    "  jmp fx_spawn_back\n"                          // 0x1fa816: jle 0x1faca1 (uses these flags)
    "fx_g1:\n"                                       // op 1 pause gate (0x214c91): the +0x1d-set path, then draw
    "  mov %r14, -0x278(%rbp)\n"
    "  jmp fx_op1_draw\n"                            // 0x214f2e
    "fx_g2:\n"                                       // op 2 pause gate (0x215e91)
    "  mov %r15, -0x278(%rbp)\n"
    "  mov %r12, %r14\n"
    "  jmp fx_op2_draw\n"                            // 0x21614c
    "fx_i1:\n"                                       // op 1 integrate entry 0x215818 (7 bytes)
    "  cmpl $0, game_ppp_pause(%rip)\n"
    "  jne fx_op1_end\n"                             // 0x2159a0
    "  mov %r14, -0x278(%rbp)\n"
    "  jmp fx_op1_integ\n"                           // 0x21581f
    "fx_i2:\n"                                       // op 2 integrate entry 0x216a69 (7 bytes)
    "  cmpl $0, game_ppp_pause(%rip)\n"
    "  jne fx_op2_end\n"                             // 0x216bf0
    "  mov %r14, -0x280(%rbp)\n"
    "  jmp fx_op2_integ\n"                           // 0x216a70
    ".text\n");

#pragma clang attribute pop
#pragma clang section text=""

// test8, group X2_OPU: battle effect scripts run once per tick. Port of PC X2-MAG-025 (modes, LOOP1F, FOLLOWGUARD) on the
// stub layout of the FFX runtime (src/mag025.c, tested on hardware), plus its rule that a held loop stays inside its loop.
//
// The walker (0x3be810; ctx, pass) steps every effect unit: up to 4 script streams, each counting a WAIT down or running
// opcode handlers until one yields, then the unit's movement. On draw-only passes a walk is "held":
//   mode 1  no stream step                              the game's pass 0 (runs only while test6 passes the dispatch)
//   mode 2  WAITs keep their count, WAIT-0 streams run   walks of listed effects (test6's list profile), pass 0 and 1
//   mode 3  as 2, but a WAIT-0 stream runs only if it repeats (its last logic walk yielded where it started: a per-frame
//           draw loop) and stops at the first op outside that loop       the game's pass 1, other effects' pass 1
// Movement is skipped in every mode; ops 0x1f (loop counter) and 0x7f (battle signal) never run held. LOOP1F: a held
// pass-1 walk follows a 0x1f loop back without counting, once per walk.
// scr: +0x210 yield, +0x212 pause, +0x216 stream, +0x21a op word, +0x220 unit; unit: +4s stream PC, +0x10+s WAIT, +0xb4
// loop counters. Evidence: analysis/x2/PLAN_X2.md.
#pragma clang section text=".cave2"

void opu_walk(u32 ctx, u32 pass);                    // 0x3be810
u8*  opu_find(u8* ctx, u8* unit, s32 id);            // 0x3bfb00, pure lookup
CFG u8 cfg_noopu = 0;                                // "effect script fix off"
enum { REP_N = 4096, REP_PROBE = 64 };

struct rep { u8* rec; u32 mask, pc[4], lo[4], hi[4]; };      // per unit: streams that repeat, where, and the loop's extent
struct walk { u8 mode, pass0, src; u8* l_unit; u8* l_at; u32 l_n; };
struct opu {
    struct walk w;                                   // held walk running now (mode 0 = none)
    u8 cur_valid, cur_s, cur_wait; u8* cur_rec; u32 cur_pc, cur_lo, cur_hi;      // stream entered on a logic walk
    struct rep* run; u8 run_s;                       // held walk: the repeating stream running now
    u32 n_held[2], n_run, n_block, n_deny, n_left, n_loop, n_stuck, n_fskip, fskips;
    struct rep rep[REP_N];
};
#define OP (*g.opu)

static struct rep* rep_slot(u8* rec, int add) {
    u32 h = (u32)((u64)rec >> 5) & (REP_N - 1), h0 = h;
    for (int i = 0; i < REP_PROBE; i++, h = (h + 1) & (REP_N - 1)) {
        if (OP.rep[h].rec == rec) return &OP.rep[h];
        if (!OP.rep[h].rec) { if (!add) return 0; h0 = h; break; }
    }
    if (!add) return 0;
    OP.rep[h0].rec = rec; OP.rep[h0].mask = 0;
    return &OP.rep[h0];
}

static void held_walk(int mode, int src, u32 ctx, u32 pass) {        // walks nest (a handler can start one)
    if (gp_magic != MAGIC || !g.opu) { opu_walk(ctx, pass); return; }
    struct walk keep = OP.w;
    if (g.kind != K_DRAW || cfg_nofix || cfg_noopu) mode = 0;
    OP.w.mode = (u8)mode; OP.w.pass0 = (u8)pass == 0; OP.w.src = (u8)src; OP.w.l_unit = OP.w.l_at = 0; OP.w.l_n = 0;
    if (mode) OP.n_held[src]++;
    opu_walk(ctx, pass);
    OP.w = keep;
}
void opu_game0(u32 ctx, u32 pass) { held_walk(1, 0, ctx, pass); }
void opu_game1(u32 ctx, u32 pass) { held_walk(3, 0, ctx, pass); }
void opu_module(u32 ctx, u32 pass) {                 // service slot PC +0xb14
    int list = blk_list_active(), p = (u8)pass;
    held_walk(p > 1 ? 0 : list ? 2 : p == 1 ? 3 : 0, 1, ctx, pass);
}

// ---- asked by the stubs in the walker
int opu_skip_all(void) { return gp_magic == MAGIC && g.opu && OP.w.mode == 1; }
int opu_held(void) { return gp_magic == MAGIC && g.opu && OP.w.mode != 0; }
int opu_entry(u8* scr, u8* rec) {                    // a stream is about to run or count: 1 = skip it
    if (gp_magic != MAGIC || !g.opu) return 0;
    int st = *(s16*)(scr + 0x216) & 3;
    u8 wait = rec[0x10 + st]; u32 pc = *(u32*)(rec + 4 * st);
    OP.cur_valid = 0; OP.run = 0;
    if (!OP.w.mode) {
        OP.cur_rec = rec; OP.cur_s = (u8)st; OP.cur_pc = pc; OP.cur_wait = wait; OP.cur_lo = ~0u; OP.cur_hi = 0; OP.cur_valid = 1;
        return 0;
    }
    if (wait || OP.w.mode != 3) return 0;
    struct rep* r = rep_slot(rec, 0);
    if (r && (r->mask >> st & 1) && r->pc[st] == pc) { OP.n_run++; OP.run = r; OP.run_s = (u8)st; return 0; }
    OP.n_block++;
    return 1;
}
void opu_next(u8* scr, u8* rec) {                    // a stream of a logic walk has finished: did it repeat?
    if (gp_magic != MAGIC || !g.opu || !OP.cur_valid) return;
    OP.cur_valid = 0;
    int st = *(s16*)(scr + 0x216) & 3;
    if (OP.cur_rec != rec || OP.cur_s != st) return;
    int again = OP.cur_wait == 0 && *(u32*)(rec + 4 * st) == OP.cur_pc;
    struct rep* r = rep_slot(rec, again);
    if (!r) return;
    if (!again) { r->mask &= ~(1u << st); return; }
    if (!(r->mask >> st & 1) || r->pc[st] != OP.cur_pc) { r->lo[st] = ~0u; r->hi[st] = 0; }
    r->mask |= 1u << st; r->pc[st] = OP.cur_pc;
    if (OP.cur_lo < r->lo[st]) r->lo[st] = OP.cur_lo;
    if (OP.cur_hi > r->hi[st]) r->hi[st] = OP.cur_hi;
}
u64 opu_handler(u8* scr, u8* pc) {                   // 0 = run the op, 1 = yield at it, else = go on at this address
    if (gp_magic != MAGIC || !g.opu) return 0;
    u32 at = (u32)(u64)pc, word = *(u16*)(scr + 0x21a), op = word & 0x1ff;
    if (!OP.w.mode) {
        if (OP.cur_valid) { if (at < OP.cur_lo) OP.cur_lo = at; if (at > OP.cur_hi) OP.cur_hi = at; }
        return 0;
    }
    if (OP.run && (at < OP.run->lo[OP.run_s] || at > OP.run->hi[OP.run_s])) { OP.n_left++; return 1; }
    if (op != 0x1f && op != 0x7f) return 0;
    if (op == 0x1f && !(OP.w.src && OP.w.pass0)) {   // never on a module's update walk: a spawn loop would spawn more
        u8* unit = *(u8**)(scr + 0x220);
        if (unit && (u8)(unit[0xb4 + (word & 0x200 ? 0 : word >> 12)] - 1) != 0) {
            if ((unit == OP.w.l_unit && pc == OP.w.l_at) || OP.w.l_n >= 64) OP.n_stuck++;     // a loop without a yield
            else { OP.w.l_unit = unit; OP.w.l_at = pc; OP.w.l_n++; OP.n_loop++; return (u64)(pc + *(s16*)(pc + 2)); }
        }
    }
    OP.n_deny++;
    return 1;
}
int opu_follow(u32 type, u8* scr) {                  // FOLLOWGUARD, every walk: type 10 (0x3cce20) reads [target+0xc0] unchecked
    if (type != 10) return 0;
    u8* unit = *(u8**)(scr + 0x220);
    if (!unit) return 0;
    u8* t = opu_find(scr + 0x310, unit, *(s16*)(unit + 0xa0));
    if (t && *(void**)(t + 0xc0)) return 0;
    if (gp_magic == MAGIC && g.opu) {
        OP.n_fskip++;
        if (++OP.fskips <= 20) logf("effect scripts: follow skipped (#%u): target id %d has no data, kind %d mode %d src %d", OP.fskips,
                                    *(s16*)(unit + 0xa0), g.kind, OP.w.mode, OP.w.src);
    }
    return 1;
}

COLD_BEGIN
static void opu_init(void) {
    struct opu* o = (struct opu*)malloc(sizeof *o);
    if (!o) { logf("effect scripts: NO MEMORY, off"); return; }
    memset(o, 0, sizeof *o);
    g.opu = o;
    int s = svc_patch(0xb14, (const void*)opu_walk, (const void*)opu_module);
    logf("effect scripts: %s (service slot %d)", cfg_nofix || cfg_noopu ? "off" : "on", s);
}
static void opu_report(void) {
    if (!g.opu) return;
    if (OP.n_held[0] || OP.n_held[1] || OP.n_fskip)
        logf("1s scripts: held walks game %u module %u | repeating streams ran %u, others held %u, left loop %u | ops held %u loops followed %u "
             "stuck %u | follow skips %u", OP.n_held[0], OP.n_held[1], OP.n_run, OP.n_block, OP.n_left, OP.n_deny, OP.n_loop, OP.n_stuck, OP.n_fskip);
    OP.n_held[0] = OP.n_held[1] = OP.n_run = OP.n_block = OP.n_left = OP.n_deny = OP.n_loop = OP.n_stuck = OP.n_fskip = 0;
}
COLD_END
#undef OP
#pragma clang section text=""

#ifndef X2_HOSTTEST
// Jumps inside the walker. rbx = scr, r12 = unit record, r14 = context, r15 = script PC; rsp is 16-aligned there.
#define OPU_SAVE "  push %rax\n  push %rcx\n  push %rdx\n  push %rsi\n  push %rdi\n  push %r8\n  push %r9\n  push %r10\n  push %r11\n  lea -8(%rsp), %rsp\n"
#define OPU_REST "  lea 8(%rsp), %rsp\n  pop %r11\n  pop %r10\n  pop %r9\n  pop %r8\n  pop %rdi\n  pop %rsi\n  pop %rdx\n  pop %rcx\n  pop %rax\n"  // keeps flags
#define OPU_HANDLER OPU_SAVE "  mov %rbx, %rdi\n  mov %r15, %rsi\n  call opu_handler\n  test %rax, %rax\n  jne opu_no\n" OPU_REST
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl opu_h, opu_s, opu_d, opu_h1, opu_h2, opu_n, opu_g, opu_f\n"
    "opu_h:\n"                                       // 0x3bec6d, top of the stream loop: mov r14,r13; mov edi,[r12+rax*4]
    "  mov %r13, %r14\n" OPU_SAVE "  call opu_skip_all\n  test %eax, %eax\n" OPU_REST
    "  jne opu_after\n  mov (%r12,%rax,4), %edi\n  jmp opu_h_back\n"
    "opu_s:\n"                                       // 0x3becc8, stream entry: movsx rcx, word [rbx+0x216]
    OPU_SAVE "  mov %rbx, %rdi\n  mov %r12, %rsi\n  call opu_entry\n  test %eax, %eax\n" OPU_REST
    "  jne opu_skip\n  movswq 0x216(%rbx), %rcx\n  jmp opu_s_back\n"
    "opu_d:\n"                                       // 0x3bed59, WAIT countdown: lea rcx,[rcx+r12+0x10]
    OPU_SAVE "  call opu_held\n  test %eax, %eax\n" OPU_REST
    "  jne opu_skip\n  lea 0x10(%rcx,%r12), %rcx\n  jmp opu_d_back\n"
    "opu_h1:\n"                                      // 0x3becfc, handler of the game: mov [rbx+0x230],r15
    OPU_HANDLER "  mov %r15, 0x230(%rbx)\n  jmp opu_h1_back\n"
    "opu_h2:\n"                                      // 0x3bed20, handler of the module: mov rdx,[r14+0x80]
    OPU_HANDLER "  mov 0x80(%r14), %rdx\n  jmp opu_h2_back\n"
    "opu_no:\n"                                      // held op: rax = 1 (yield here) or the address to go on at
    "  add $80, %rsp\n  cmp $1, %rax\n  jne 1f\n  mov %r15, %rax\n  movb $1, 0x210(%rbx)\n1: jmp opu_after_op\n"
    "opu_n:\n"                                       // 0x3bedf0, next stream: movzx eax, word [rbx+0x216]
    OPU_SAVE "  mov %rbx, %rdi\n  mov %r12, %rsi\n  call opu_next\n" OPU_REST
    "  movzwl 0x216(%rbx), %eax\n  jmp opu_n_back\n"
    "opu_g:\n"                                       // 0x3bee37, movement gate: cmp word [rbx+0x212],0 (jne = no movement)
    OPU_SAVE "  call opu_held\n  test %eax, %eax\n" OPU_REST
    "  jne 1f\n  cmpw $0, 0x212(%rbx)\n1: jmp opu_g_back\n"
    "opu_f:\n"                                       // 0x3bef9e, follow call: lea rax,[table] (rcx = type)
    OPU_SAVE "  mov %ecx, %edi\n  mov %rbx, %rsi\n  call opu_follow\n  test %eax, %eax\n" OPU_REST
    "  jne opu_next_unit\n  lea opu_ftab(%rip), %rax\n  jmp opu_f_back\n"
    ".text\n");
#endif

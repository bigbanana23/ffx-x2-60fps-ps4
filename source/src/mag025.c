// 5b, MAG-025 (prepared 2026-12-17): battle effect units (OPU command scripts) step once per tick.
//
// Included at the end of ffx60.c only when built with `tools/build.py --mag025` (defines FFX60_MAG025).
// The OPU walker 0x305fb0 (PC OpuMain_UnitBytecodeWalk 0x80CC00; args: edi = context index, esi = pass) is called
// by the EXE (pass 1 from 0x2f425d in the effect frame 0x2f41e0, PC FUN_00800670) on every pass and by magic PRX
// modules through service slot 0xa5e868 (PC +0xB30) from their draw. So WAIT countdowns, script handlers (battle
// signals, motion requests) and unit motion ran 2x at 60 fps. On draw-only passes those walks are "held" (PC mode 3):
//  - every WAIT countdown keeps its value (WAIT > 0 path 0x30639f -> next stream 0x3063a8);
//  - a stream at WAIT 0 runs only if its last logic walk ran handlers and yielded at the PC it started from (per-frame
//    draw/poll loops; PC: the battle-entry shatter blinked without them); others are skipped (next stream 0x306440);
//  - handlers in the deny list never run (0x1F loop counter, 0x7F battle signal, 0x32 / 0x5D unit spawns, 0x8F
//    afterimage append): the stream yields at that op (PC kept, WAIT 0) and the next logic walk runs it;
//  - position integration reads "paused" (gate 0x3064db, the walker's own +0x212 test), without setting +0x212.
// FOLLOWGUARD (every walk): the follow call 0x306717 (table 0xa429b0, 12 types) with type 10 = attach handler
// 0x307ef0 reads [find(scr+0x310, obj, obj+0xa0) + 0xc0] without a NULL check (PC: Impulse crashed there on a
// render-only DLL walk); that one call is skipped when the pointer is NULL.
// Not ported: modes 1/2, PASS0 / MAG-032 replay window, the allow list above 60 fps, OPDIAG.
// Stream record (rec = [scr+0x348] + 0x120 * unit, also scr+0x220): +0 u32 x4 stream PCs (handle ids), +0x10 u8 x4
// WAIT, +0x1f latch bits. scr: +0x210 yield flag (r12 points at it), +0x212 pause, +0x216 stream index, +0x21a op
// word (bit 8 = PRX table), +0x21d sweep 2.
// "effect script fix off" option (cfg_nom25) or "speed fixes off": walks untouched (the guard stays).
#pragma clang section text=".cave2" rodata=".cave2.ro"

void game_opu_walk(u32 ctx, u32 pass);                // 0x305fb0
u8* game_opu_find(u8* ctx, u8* obj, s32 id);          // 0x306e50 (pure lookup)
void* game_res_find(u8* file, u32 type, s32 id);      // 0x2f2fa0 (type 4: pure lookup)

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom25 = 0;    // "effect script fix off" option

enum { M25_REP = 4096 };
// pc: where the stream repeats (records are reused by new units). lo/hi: addresses (low 32 bits) of the first and last op
// of the loop on logic walks. A held walk stops a stream at the first op outside: a wait loop that ended there ran the
// setup of the next part before the spawn op (deferred) of another unit, which then wiped it: NULL trail buffer, crash
// in the Yu Yevon death scene (module 582, 24.0 s in, through the MAG-032 replay).
struct m25rep { u8* rec; u32 mask; u32 pc[4], lo[4], hi[4]; };
struct m25 {
    u8 hold, src;                        // held walk running now (1); its source (0 EXE, 1 PRX)
    u8 cur_valid, cur_s, cur_wait;       // stream entered on a logic walk (repeat detection)
    u8* cur_rec; u32 cur_pc, cur_lo, cur_hi;
    struct m25rep* run; u8 run_s;        // held walk: the repeating stream running now
    u32 n_held[2], n_run, n_blocked, n_denied, n_left, n_fskip, n_sskip;   // per-second counters
    u32 n_fskip_total, n_sskip_total, n_tskip;
    u8* sp_op; u32 sp_n;                 // SPAWNGUARD: op waiting for its resource, walks waited
    struct m25rep rep[M25_REP];          // per unit record: stream bits that repeat (WAIT 0, yield at the same PC)
};
static const u8 m25_deny_ops[] = { 0x1f, 0x7f, 0x32, 0x5d, 0x8f };

static struct m25* m25_get(void) {
    if (!g.m25) {
        g.m25 = malloc(sizeof(struct m25));
        if (g.m25) memset(g.m25, 0, sizeof(struct m25));
    }
    return (struct m25*)g.m25;
}

static struct m25rep* m25_slot(struct m25* M, u8* rec, int add) {
    u32 h = (u32)((u64)rec >> 5) & (M25_REP - 1);
    for (int i = 0; i < M25_REP; i++, h = (h + 1) & (M25_REP - 1)) {
        if (M->rep[h].rec == rec) return &M->rep[h];
        if (!M->rep[h].rec) {
            if (!add) return 0;
            M->rep[h].rec = rec;
            M->rep[h].mask = 0;
            return &M->rep[h];
        }
    }
    return 0;
}

static void m25_walk(u32 ctx, u32 pass, int src) {
    struct m25* M = m25_get();
    if (!M || cfg_nofix || cfg_nom25 || g.kind != K_DRAW || M->hold) { game_opu_walk(ctx, pass); return; }
    M->n_held[src]++;
    M->hold = 1; M->src = (u8)src;
    game_opu_walk(ctx, pass);
    M->hold = 0;
}
void m25_exe(u32 ctx, u32 pass) { m25_walk(ctx, pass, 0); }    // from 0x2f425d (pass 1)
#ifdef FFX60_MAG032
// A replayed update walk is only wanted for what it sets outside the units (camera, screen warp). The walker's pass
// picks the unit list it walks (list [ctx + 0x18 + 8 * pass]); the update walks pass 0, other module callbacks may
// walk pass 2 (m32_drawwalk). The unit
// context (one block, init 0x300460: 0x190-byte header, then 4 unit index lists of u16 x count = the lists at +0x18/
// +0x20/+0x28/+0x30, then the records +0x38 of 0x120; u16 +0x5c count) is put back after each replayed walk and deletes
// (0x306b00) are refused, so no script steps twice. Yu Yevon death scene (module 582), found 2026-12-20: a pass-2 walk
// from the module's slot-14 callback ran plain on every draw-only pass once the replay had set the current object, so
// list-2 units counted their WAITs twice per tick; unit 13 (a trail owner) ended ~160 ticks early and its grandchild's trail op (target id -2) fell back to record
// 0 (ring NULL): the crash TRAILGUARD caught.
extern u8* volatile game_opu_ctx[];                   // 0x1312ca0
enum { M32_RECS = 1024 };
__attribute__((noinline)) static void m32_walk(u32 ctx, u32 pass) {
    u8* c = game_opu_ctx[ctx & 0xffff];
    u32 n = c ? *(u16*)(c + 0x5c) : 0;
    u8* recs = c ? *(u8**)(c + 0x38) : 0;
    u32 sz = 0x190 + n * (8 + 0x120);
    if (!g.m32_buf) g.m32_buf = malloc(0x190 + M32_RECS * (8 + 0x120));
    u8* b = (u8*)g.m32_buf;
    if (!b || !n || n > M32_RECS || recs != c + 0x190 + n * 8) {    // no snapshot: no replay
        if (!g.m32_bad) { g.m32_bad = 1; logf("mag032: no unit snapshot (%u records, recs %p ctx %p), replay skipped", n, recs, c); }
        return;
    }
    memcpy(b, c, sz);
    g.m32_nodel = 1;
    m25_walk(ctx, pass, 1);
    g.m32_nodel = 0;
    memcpy(c, b, sz);
}
int m32_nodel(void) { return g.m32_nodel; }
// Draw-only pass with the overlay dispatch skipped and the replay on: a module's other update callbacks see the
// "current object" the replayed update left and walk too (magic_0582 function-table slot 14 = 0xce0 walks pass 2 on
// every pass). In stock those walks run once per tick: here they are held and put back like the replay's own.
extern const volatile u8 cfg_nom32;
static int m32_drawwalk(void) {
    return g.kind == K_DRAW && cfg_mag008 && !cfg_nofix && !cfg_nom32 && !cfg_nom25
#ifdef FFX60_MAG018
        && !m18_keep()
#endif
        ;
}
#endif
void m25_prx(u32 ctx, u32 pass) {                               // service slot 0xa5e868 (PRX draws)
    if ((u8)pass == 1) m25_walk(ctx, pass, 1);
#ifdef FFX60_MAG032
    else if (g.m32_hold || m32_drawwalk()) m32_walk(ctx, pass);   // family-B update replay (src/mag032.c)
#endif
    else game_opu_walk(ctx, pass);
}

int m25_entry(u8* scr, u8* rec) {                     // 1 = skip this stream (held walk, WAIT 0, not a repeater)
    struct m25* M = (struct m25*)g.m25;
    if (!M) return 0;
    int st = *(s16*)(scr + 0x216) & 3;
    u8 wait = rec[0x10 + st];
    M->cur_valid = 0; M->run = 0;
    if (!M->hold) {
        M->cur_rec = rec; M->cur_s = (u8)st; M->cur_pc = *(u32*)(rec + 4 * st); M->cur_wait = wait; M->cur_valid = 1;
        M->cur_lo = ~0u; M->cur_hi = 0;
        return 0;
    }
    if (wait) return 0;                               // counting streams: m25_wait keeps them
    struct m25rep* r = m25_slot(M, rec, 0);
    if (r && (r->mask >> st & 1) && r->pc[st] == *(u32*)(rec + 4 * st)) { M->n_run++; M->run = r; M->run_s = (u8)st; return 0; }
    M->n_blocked++;
    if (scr[0x21d]) rec[0x1f] |= (u8)(1 << st);       // sweep 2 cleared the latch bit before this point (0x3062d8)
    return 1;
}

void m25_next(u8* scr, u8* rec) {                     // end of a stream (0x306440)
    struct m25* M = (struct m25*)g.m25;
    if (!M || !M->cur_valid) return;
    M->cur_valid = 0;
    int st = *(s16*)(scr + 0x216) & 3;
    if (M->cur_rec != rec || M->cur_s != st) return;
    int repeat = M->cur_wait == 0 && *(u32*)(rec + 4 * st) == M->cur_pc;
    struct m25rep* r = m25_slot(M, rec, repeat);
    if (!r) return;
    if (repeat) {
        if (!(r->mask >> st & 1) || r->pc[st] != M->cur_pc) { r->lo[st] = ~0u; r->hi[st] = 0; }
        r->mask |= 1u << st; r->pc[st] = M->cur_pc;
        if (M->cur_lo < r->lo[st]) r->lo[st] = M->cur_lo;
        if (M->cur_hi > r->hi[st]) r->hi[st] = M->cur_hi;
    }
    else r->mask &= ~(1u << st);
}

int m25_wait(void) {                                  // 1 = keep the WAIT count (held walk)
    struct m25* M = (struct m25*)g.m25;
    return M && M->hold;
}

// SPAWNGUARD (every walk): op 0x89 sub-op 0x2000 (handler 0x2f9d30) spawns an effect unit from resource op+2 of the
// unit's effect file: 0x30d220 returns NULL for id -1 or an empty slot (handle 0, base 0), and 0x614f80 reads
// [NULL+4] (Valefor Energy Blast crashed there with MAG-025 on). The guard does the same lookup first; on NULL the op
// waits (yield, PC kept) up to SP_WAIT walks in case the resource arrives late, then is skipped (12 bytes).
// The sub-op is a unit spawn like 0x32 / 0x5D, so held walks also defer it.
enum { SP_WAIT = 60 };
static void* m25_spawn_res(u8* scr, u8* op) {
    s16 id = *(s16*)(op + 2);
    u8* obj = *(u8**)(scr + 0x220);
    if (id == -1 || !obj) return 0;
    u8* file = *(u8**)(scr + 0x310 + 0xa0 + 8 * (u32)obj[0x1e]);
    return file ? game_res_find(file, 4, id) : 0;
}
int m25_deny(u8* scr, u8* op) {                       // 0 run, 1 yield here, 2 skip the op
    struct m25* M = (struct m25*)g.m25;
    u32 code = *(u16*)(scr + 0x21a);
    int spawn89 = (code & 0x1ff) == 0x89 && (code & 0xf000) == 0x2000;
    if (spawn89 && M && !m25_spawn_res(scr, op)) {
        if (M->sp_op != op) { M->sp_op = op; M->sp_n = 0; }
        int skip = ++M->sp_n > SP_WAIT;
        if (M->sp_n == 1 || skip) {
            M->n_sskip += skip;
            if (++M->n_sskip_total <= 20)
                logf("mag025: spawn %s (#%u): op 0x89 resource %d of model %d NULL, kind %d hold %d src %s, stream %d",
                     skip ? "skipped" : "waits", M->n_sskip_total, *(s16*)(op + 2),
                     (*(u8**)(scr + 0x220))[0x1e], g.kind, M->hold, M->src ? "prx" : "exe", *(s16*)(scr + 0x216));
        }
        if (skip) { M->sp_op = 0; return 2; }
        return 1;
    }
    if (spawn89 && M && M->sp_op == op) {
        if (M->n_sskip_total <= 20) logf("mag025: spawn resource %d arrived after %u walks", *(s16*)(op + 2), M->sp_n);
        M->sp_op = 0;
    }
    if (!M) return 0;
    u32 at = (u32)(u64)op;
    if (!M->hold) {
        if (M->cur_valid) { if (at < M->cur_lo) M->cur_lo = at; if (at > M->cur_hi) M->cur_hi = at; }
        return 0;
    }
    if (M->run && (at < M->run->lo[M->run_s] || at > M->run->hi[M->run_s])) { M->n_left++; return 1; }
    if (spawn89) { M->n_denied++; return 1; }
    u32 o = code & 0x1ff;
    for (u32 i = 0; i < sizeof m25_deny_ops; i++)
        if (o == m25_deny_ops[i]) { M->n_denied++; return 1; }
    return 0;
}

// Trail op 0x61ddb0, called by PRX op tables through service slot 0xa5e928 (+0x1720), pointed here by build.py. Sub-op
// 0x2000 appends a point to another unit's ring [target+0xc0] on every call (it tests the pause word +0x212 itself) and
// reads that pointer unchecked: held walks skip it (4 bytes), the stream goes on and draws.
u8* m25_trail_fn(u8* scr, u8* op);                    // 0x61ddb0
u8* m25_trail(u8* scr, u8* op) {
    struct m25* M = (struct m25*)g.m25;
    if (M && (*(u16*)(scr + 0x21a) & 0xf000) == 0x2000) {
        if (M->hold) { M->n_denied++; return op + 4; }
        u8* obj = *(u8**)(scr + 0x220);               // TRAILGUARD: as FOLLOWGUARD, for the target's ring pointer
        u8* t = game_opu_find(scr + 0x310, obj, *(s16*)(op + 2));
        if (!t || !*(void**)(t + 0xc0)) {
            if (++M->n_tskip <= 20)
                logf("mag025: trail skipped (#%u): target id %d %p ring NULL, recs %p unit %d stream %d pc %#x kind %d ticks %u", M->n_tskip,
                     *(s16*)(op + 2), t, *(u8**)(scr + 0x348), *(s16*)(scr + 0x214), *(s16*)(scr + 0x216), (u32)(u64)op, g.kind, game_frame_ctr);
            return op + 4;
        }
    }
    return m25_trail_fn(scr, op);
}

int m25_gate(void) { return m25_wait(); }             // 1 = integration reads "paused"

int m25_follow(u32 type, u8* scr) {                   // 1 = skip the follow call (FOLLOWGUARD)
    if (type != 10) return 0;                         // 0xa429b0[10] = 0x307ef0, the attach handler
    u8* obj = *(u8**)(scr + 0x220);
    if (!obj) return 0;
    u8* t = game_opu_find(scr + 0x310, obj, *(s16*)(obj + 0xa0));
    if (t && *(void**)(t + 0xc0)) return 0;
    struct m25* M = (struct m25*)g.m25;
    if (M) {
        M->n_fskip++;
        if (++M->n_fskip_total <= 20)
            logf("mag025: follow skipped (#%u): target +0xc0 NULL, kind %d hold %d src %s, target id %d",
                 M->n_fskip_total, g.kind, M->hold, M->src ? "prx" : "exe", *(s16*)(obj + 0xa0));
    }
    return 1;
}

static void m25_report(void) {
    struct m25* M = (struct m25*)g.m25;
    if (!M) return;
    if (M->n_held[0] || M->n_held[1] || M->n_fskip || M->n_sskip)
        logf("1s mag025: held walks exe %u prx %u | wait-0 streams ran %u held %u | handlers denied %u loops left %u | follow skips %u"
             " | spawn skips %u", M->n_held[0], M->n_held[1], M->n_run, M->n_blocked, M->n_denied, M->n_left, M->n_fskip, M->n_sskip);
    M->n_held[0] = M->n_held[1] = M->n_run = M->n_blocked = M->n_denied = M->n_left = M->n_fskip = M->n_sskip = 0;
}

// Stubs: patched 5-byte jmps inside the walker; each saves the caller-saved registers (the walker body keeps rsp
// 16-aligned: 9 pushes + 8), asks the C side, then replays the overwritten instructions and jumps back.
#define M25_SAVE "  push %rax\n  push %rcx\n  push %rdx\n  push %rsi\n  push %rdi\n" \
                 "  push %r8\n  push %r9\n  push %r10\n  push %r11\n  lea -8(%rsp), %rsp\n"
#define M25_REST "  lea 8(%rsp), %rsp\n  pop %r11\n  pop %r10\n  pop %r9\n  pop %r8\n" \
                 "  pop %rdi\n  pop %rsi\n  pop %rdx\n  pop %rcx\n  pop %rax\n"
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".globl m32_del, m25_s, m25_d, m25_h1, m25_h2, m25_n, m25_g, m25_f\n"
    "m25_s:\n"                                       // 0x3062ee stream entry (movsx rdx,cx; mov rsi,[rbp-0x30])
    M25_SAVE
    "  mov %r13, %rdi\n  mov -0x30(%rbp), %rsi\n  call m25_entry\n  test %eax, %eax\n"
    M25_REST
    "  jne 1f\n"
    "  movswq %cx, %rdx\n  mov -0x30(%rbp), %rsi\n  jmp m25_s_back\n"   // 0x3062f6
    "1:\n  mov %rax, %rbx\n  jmp m25_next_site\n"   // as the WAIT path: rbx = decoded stream, next stream
    "m25_d:\n"                                       // 0x30639f WAIT > 0 (lea rdx,[rdx+rsi+0x10]; dec cl; ...)
    M25_SAVE
    "  call m25_wait\n  test %eax, %eax\n"
    M25_REST
    "  jne m25_d_skip\n"                             // 0x3063a8: mov rbx,rax; jmp next stream (count kept)
    "  lea 0x10(%rdx,%rsi), %rdx\n  jmp m25_d_back\n"   // 0x3063a4
    "m25_h1:\n"                                      // 0x306346 EXE handler table (lea rax,[0xa421b0])
    M25_SAVE
    "  mov %r13, %rdi\n  mov %rbx, %rsi\n  call m25_deny\n  cmp $1, %eax\n"   // lea/pop keep the flags
    M25_REST
    "  ja 4f\n  je 2f\n"
    "  lea m25_optab(%rip), %rax\n  jmp m25_h1_back\n"   // 0x30634d
    "4:\n  lea 0xc(%rbx), %rax\n  jmp m25_h_after\n"   // skip: next op, no yield
    "m25_h2:\n"                                      // 0x306370 PRX handler table (mov rdx,[r15+0x80])
    M25_SAVE
    "  mov %r13, %rdi\n  mov %rbx, %rsi\n  call m25_deny\n  test %eax, %eax\n"
    M25_REST
    "  jne 2f\n"
    "  mov 0x80(%r15), %rdx\n  jmp m25_h2_back\n"   // 0x306377
    "2:\n"                                           // denied: yield at this op (PC kept, WAIT += 1 - 1)
    "  mov %rbx, %rax\n  movb $1, 0x210(%r13)\n  jmp m25_h_after\n"   // 0x30638f: mov rbx,rax; yield test
    "m25_n:\n"                                       // 0x306440 next stream (movzx eax,word [r13+0x216])
    M25_SAVE
    "  mov %r13, %rdi\n  mov -0x30(%rbp), %rsi\n  call m25_next\n"
    M25_REST
    "  movzwl 0x216(%r13), %eax\n  jmp m25_n_back\n"   // 0x306448
    "m32_del:\n"                                     // 0x306b00 unit delete (6 bytes: push rbp; mov rbp,rsp; push r15)
    "  push %rdi\n  push %rsi\n  sub $8, %rsp\n  call m32_nodel\n  add $8, %rsp\n  pop %rsi\n  pop %rdi\n"
    "  test %eax, %eax\n  jne 1f\n"
    "  push %rbp\n  mov %rsp, %rbp\n  push %r15\n  jmp m32_del_back\n"
    "1:\n  ret\n"
    "m25_g:\n"                                       // 0x3064db integration gate (movsx ecx,word [r13+0x212])
    M25_SAVE
    "  call m25_gate\n  test %eax, %eax\n"
    M25_REST
    "  jne 3f\n"
    "  movswl 0x212(%r13), %ecx\n  jmp m25_g_back\n"   // 0x3064e3
    "3:\n  mov $1, %ecx\n  jmp m25_g_back\n"
    "m25_f:\n"                                       // 0x306708 follow call (rcx = type 1..11, rbx, r13)
    M25_SAVE
    "  mov %ecx, %edi\n  mov %r13, %rsi\n  call m25_follow\n  test %eax, %eax\n"
    M25_REST
    "  jne m25_f_back\n"                             // 0x30671a: skip the call
    "  mov %r13, %rdi\n  mov %rbx, %rsi\n  xor %al, %al\n"
    "  lea m25_ftab(%rip), %rdx\n  call *(%rdx,%rcx,8)\n  jmp m25_f_back\n"
    ".text\n");

#pragma clang section text="" rodata=""

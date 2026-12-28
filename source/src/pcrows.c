// Last PC rows ported to PS4 (2026-12-20): W2S-001, MAG-026, FX-010 FREEDEFER and KEYADD.
//
// Included in ffx60.c only when built with `tools/build.py --pcrows` (defines FFX60_PCROWS; needs fieldfx, particles,
// mag020). Lives in the main cave (cave 2 is full).
//  - W2S-001: 2D HUD animation sets (battle HUD, Auron's arrow prompt, Lulu's Fury circle) run through 0x6270a0(slot,
//    set offset, parent) (PC Ui2dAnim_RunTrackSet 0xA7B460), which steps the keyframes and draws in one call. On
//    draw-only passes the set's parent word and track records (count, 0x14 bytes each) are put back after the call.
//    Call sites 0x627487, 0x62750e. Resource table 0x1c52eb0[slot].
//  - MAG-026: family-X effect records (0x560 bytes, draw callback 0x460d30; Vorban's Mortar) step motion and animation
//    inside their draw. mag020's draw-only walk calls m26_draw: the record is restored after the draw except its
//    particle block +0x2b0..+0x3a0, whose Ppp_ProgramStep call (0x461ef8) is paused by particles.c.
//  - FX-010-FREEDEFER: the field particle step frees particles at the end of their life (0x1fada7) after emitter ops
//    of the same step made their successors, which are not drawable until the next step: effects vanished for one frame
//    per loop (PC: Zanarkand Dome orbs). The free is queued like a loop restart (fieldfx.c) and done at the start of
//    the program's next logic step.
//  - FX-010-KEYADD: draw op 0x22c4c0 (PC 0x75AF80) adds two rates on its key frame without a pause check; paused
//    passes added them twice (PC: Besaid ruins light shafts alternate). Skipped while the pause flag is set.
// Off with "speed fixes off" or "late PC fixes off". Log `1s pcrows:`.

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nopcr = 0;    // "late PC fixes off" option

u32 w2s_run(int slot, u32 off, int parent);          // 0x6270a0
extern u8* volatile game_ui2d_res[8];                // 0x1c52eb0
enum { W2S_MAX = 2048 };

__attribute__((noinline)) static u32 w2s_held(int slot, u32 off, int parent, u8* res, u32* pw, u32 len) {
    u8 save[W2S_MAX];
    u32 w = *pw;
    u8* hdr = res + (w & 0x3fffffff);
    memcpy(save, hdr, len);
    u32 r = w2s_run(slot, off, parent);
    memcpy(hdr, save, len);
    *pw = w;
    g.n_w2s++;
    return r;
}

u32 w2s_hook(int slot, u32 off, int parent) {
    if (cfg_nofix || cfg_nopcr || g.kind != K_DRAW || !off || !parent || (u32)slot > 7) return w2s_run(slot, off, parent);
    u8* res = game_ui2d_res[slot];
    if (!res) return w2s_run(slot, off, parent);
    u32* pw = (u32*)(res + off + 4);
    if ((s32)*pw >= 0) return w2s_run(slot, off, parent);          // not running: the game returns at once
    s32 n = *(s32*)(res + (*pw & 0x3fffffff));
    if (n < 0) n = 0;
    if (n > (W2S_MAX - 4) / 0x14) return w2s_run(slot, off, parent);
    return w2s_held(slot, off, parent, res, pw, 4 + (u32)n * 0x14);
}

// MAG-026, from mag020.c (draw-only passes): 1 = drawn and restored here.
extern char famx_record_draw[];                      // 0x460d30
__attribute__((noinline)) int m26_draw(u8* n, void (*cb)(u8*)) {
    if (cfg_nopcr || (char*)cb != famx_record_draw) return 0;
    u8 save[0x560];
    memcpy(save, n, 0x560);
    cb(n);
    memcpy(n + 0x0c, save + 0x0c, 0x2b0 - 0x0c);
    memcpy(n + 0x3a0, save + 0x3a0, 0x560 - 0x3a0);
    g.n_m26++;
    return 1;
}

// FX-010-FREEDEFER
u32  game_enc(void* p);                              // 0x17d920: object -> handle id
void fx_part_free(u8* part);                         // 0x1ecb00
__attribute__((noinline)) int fx_defer_free(u8* part) {            // from pcr_fd: 1 = queued (particle stays linked)
    struct fxq* q = (struct fxq*)g.fx_q;
    if (cfg_nopcr || !g.fx_deferring || !q || g.fx_qn >= FXQ_N) return 0;
    *(s32*)(part + 0xc) -= 0x1000;                   // as in fx_defer: the ops never see the end age
    q[g.fx_qn++] = (struct fxq){ g.fx_cur, part, *(u32*)(part + 8), *(s32*)(part + 0xc), game_frame_ctr, 1 };
    g.n_fxfree++;
    return 1;
}

__attribute__((noinline)) void fx_free_now(u8* prog, u8* part) {   // from fx_flush: part is in prog's chain
    u32* link = (u32*)(prog + 0x38);
    u8* p = (u8*)game_dec(*link);
    for (int k = 0; p && k < 4096; k++) {
        if (p == part) { *link = game_enc(game_dec(*(u32*)p)); fx_part_free(part); return; }
        link = (u32*)p;
        p = (u8*)game_dec(*link);
    }
}

static void pcr_report(void) {
    if (g.n_w2s || g.n_m26 || g.n_fxfree)
        logf("1s pcrows: 2D sets held %u | family-X records held %u | particle frees deferred %u", g.n_w2s, g.n_m26, g.n_fxfree);
    g.n_w2s = g.n_m26 = g.n_fxfree = 0;
}

__asm__(
    ".text\n"
    ".globl pcr_fd, pcr_key\n"
    "pcr_fd:\n"                                      // from 0x1fada7: mov rdi,r14; call 0x17d920 (r15 = particle, r14 = next)
    "  mov %r15, %rdi\n"
    "  call fx_defer_free\n"                         // rbx, r12, r14, r15 are callee-saved; rsp is 16-aligned here
    "  test %eax, %eax\n"
    "  jne pcr_fd_alive\n"                           // 0x1fadbe: the particle lives on
    "  mov %r14, %rdi\n"
    "  call game_enc\n"
    "  jmp pcr_fd_back\n"                            // 0x1fadaf: mov [r12],eax
    "pcr_key:\n"                                     // from 0x22c4f9: mov eax,[r15]; cmp eax,[rbx+0xc]; jne
    "  cmpb $0, cfg_nopcr(%rip)\n"
    "  jne 1f\n"
    "  cmpl $0, game_ppp_pause(%rip)\n"
    "  jne pcr_key_skip\n"                           // 0x22c557: key does not match
    "1:\n"
    "  mov (%r15), %eax\n"
    "  cmp 0xc(%rbx), %eax\n"
    "  jne pcr_key_skip\n"
    "  jmp pcr_key_add\n");                          // 0x22c501

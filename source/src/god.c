// Invincible party (L3+Circle) and video skip (Options twice), as in FFX-2 (src/x2/x2opt.c). Built with --story.
//
// Hits: 0x26f610 writes the prepared result of an action into its targets. A character holds 2 records of 0x2d8 bytes with parts of 0x2c each; for the
// part at rec: +0x7b0 u16 what it changes (1 HP, 2 MP, 4 delay), +0x7b8 / +0x7bc / +0x7c0 amounts (> 0 = damage), +0x7ac new status word (chr +0x612: 1 KO,
// 4 petrify), +0x7ae second status word (chr +0x622: 0x100 = ejected). The part is changed just before it is applied, at the call that fills
// the Overdrive gauge (0x26fb71); that call still gets the real damage, so the gauge fills as usual.
//   Party = ids 0..19 (monsters 20..27). Aeons can still be sent away: their battles count on it. Healing and scripts that set HP work.
// Poison and Regen on a zombie: two calls of the HP function 0x271a80.
// Video skip: the player update asks "still running?" (0x19d852 -> 0x5b16e0); one "no" makes the game stop the video by its normal end path: frame
// number 0xfffe, playing 0, ended 1. Only with a picture on screen, not while paused and not for looping videos. Works with Cheat Shortcuts off.
#pragma clang section text=".cave4" rodata=".cave4.ro"

int  mv_playing(u8* pl);                             // 0x5b16e0
void hp_change(int id, u8* chr, int dmg, int shown, int kind, int flags, int how);     // 0x271a80

static int god_on(void) { return g.magic == MAGIC && g2.x_god && !cfg_noextras && !cm_nokeys(); }

void hit_c(u8* rec, u8* chr, int attacker, int target) {
    if (!god_on() || (u32)target >= 20 || *(s32*)(chr + 0x5dc) <= 0) return;
    int mon = (u32)(attacker & 0xff) - 20u < 8u;
    for (int i = 0; i < 3; i++) {
        s32* v = (s32*)(rec + 0x7b8 + i * 4);
        if ((*(u16*)(rec + 0x7b0) >> i & 1) && *v > 0 && (i == 0 || mon)) { *v = 0; g2.n_godhit++; }
    }
    u16 add = *(u16*)(rec + 0x7ac) & 5 & ~*(u16*)(chr + 0x612);
    u16 ej = mon && target < 8 ? *(u16*)(rec + 0x7ae) & 0x100 & ~*(u16*)(chr + 0x622) : 0;
    if (add | ej) {
        *(u16*)(rec + 0x7ac) &= (u16)~add;
        *(u16*)(rec + 0x7ae) &= (u16)~ej;
        g2.n_godko++;
    }
}

void pois_hook(int id, u8* chr, int dmg, int shown, int kind, int flags, int how) {
    if (god_on() && (u32)id < 20 && dmg > 0) { dmg = shown = 0; g2.n_godhit++; }
    hp_change(id, chr, dmg, shown, kind, flags, how);
}

int mv_hook(u8* pl) {                                // pl = video manager + 0x50
    int r = mv_playing(pl) & 0xff;
    if (!r || g.magic != MAGIC || !g2.t_skip) return r;
    u8* mg = pl - 0x50;
    if (sceKernelGetProcessTime() - g2.t_skip > 1500000) { g2.t_skip = 0; return r; }      // too old: no video was there
    if (!mg[0x618] || mg[0x670] || *(u32*)(pl + 0x110) == 4) return r;                   // no picture yet, looping, paused
    g2.t_skip = 0; g2.n_video++;
    return 0;
}

static const char k_glog[] = "options: invincible %s", k_vlog[] = "options: video skipped", k_hlog[] = "options: hits blocked %u, KO blocked %u";
__attribute__((noinline)) static void god_tick(void) {               // once per pass, game thread
    if (g2.x_god != g2.x_shown_god) { g2.x_shown_god = g2.x_god; logf(k_glog, g2.x_god ? k_on : k_off); }
    if (g2.n_video) { g2.n_video = 0; logf(k_vlog); }
    if (!(g.passes & 63) && (g2.n_godhit | g2.n_godko)) { logf(k_hlog, g2.n_godhit, g2.n_godko); g2.n_godhit = g2.n_godko = 0; }
}

__asm__(
    ".section .cave4,\"ax\",@progbits\n"
    ".globl hit_stub\n"
    "hit_stub:\n"                                    // call at 0x26fb71: r14 + rbx = part, rcx target record, edi attacker, edx target
    "  push %rdi\n  push %rsi\n  push %rdx\n  push %rcx\n  push %r8\n  push %r9\n"
    "  sub $8, %rsp\n"
    "  mov %rcx, %rsi\n"
    "  mov %edx, %ecx\n"
    "  mov %edi, %edx\n"
    "  lea (%r14,%rbx), %rdi\n"
    "  call hit_c\n"
    "  add $8, %rsp\n"
    "  pop %r9\n  pop %r8\n  pop %rcx\n  pop %rdx\n  pop %rsi\n  pop %rdi\n"
    "  jmp od_gauge\n"
    ".text\n");
#pragma clang section text="" rodata=""

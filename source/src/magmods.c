// 5c, magic module locator (prepared 2026-12-18, diagnostics only, not yet tested on hardware).
//
// Included in ffx60.c only when built with `tools/build.py --magmods` (defines FFX60_MAGMODS).
// MagicFile_Start 0x5a47d0 calls the loaded magic_NNNN.prx's start export (NID YBfu6HNldX4) through the PLT stub
// 0x7c8860, rdi = service table 0xa5d208. Its call 0x5a4811 now calls mm_start, which makes the same call and then
// reads the stub's GOT slot 0xa6df38: the resolved start address. The module base is that minus the export's offset
// in the module (tools/an_prx.py: 333 distinct offsets; data segment at base + 0x10000..0x1c000, ~4 MB memsz), which
// is what per-module fixes (MAG-016..031 equivalents) need to find their state. Logged on the game thread:
// `magic module N start fn 0x...`.
#pragma clang section text=".cave2"
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)   // diagnostics: the caves are full

extern void* volatile mm_got;                        // 0xa6df38: GOT slot of the module start stub
extern volatile s32 game_magic_id;                   // 0xa05df0: MagicFile magic id
long mm_stub(void* table);                           // 0x7c8860: PLT stub -> module start

long mm_start(void* table) {
    long r = mm_stub(table);
    g.mm_fn = mm_got;
    g.mm_id = game_magic_id;
    g.mm_new = 1;
#ifdef FFX60_MAG018
    m18_add(g.mm_id, (u8*)g.mm_fn);
#endif
#ifdef FFX60_MAG031
    m31_add(g.mm_id, (u8*)g.mm_fn);
#endif
#ifdef FFX60_MAG027
    m27_add(g.mm_id, (u8*)g.mm_fn);
#endif
    return r;
}

// Spell timing (for 30 Hz vs 60 fps speed checks): from the module start to the last pass on which a PRX stepped a
// particle program, ended after 1.5 s without one (or by the next module start). Logged as
// `magic module N end: particles ms M (logic ticks T, passes P)`; at stock 30 Hz and at 60 fps a spell paced right
// gives the same ms and ticks. `module ms` = start until the MagicFile magic id (0xa05df0) changes (-1 at the end).
static void mm_end(void) {
    if (!g.mm_on) return;
    g.mm_on = 0;
    u32 mms = g.mm_tmod ? (u32)((g.mm_tmod - g.mm_t0) / 1000) : 0;
    if (!g.mm_tlast) {
        logf("magic module %d end: module ms %u (logic ticks %u), no PRX particle steps", g.mm_tid, mms, g.mm_tmticks);
        return;
    }
    logf("magic module %d end: module ms %u (logic ticks %u), particles ms %u (logic ticks %u), passes %u", g.mm_tid,
         mms, g.mm_tmticks, (u32)((g.mm_tlast - g.mm_t0) / 1000), g.mm_tlticks, g.mm_passes);
}

static void mm_report(int kind, u64 now) {
    u8 act = g.mm_act; g.mm_act = 0;
    if (g.mm_new) {
        g.mm_new = 0;
        mm_end();
        logf("magic module %d start fn %p", g.mm_id, g.mm_fn);
        g.mm_on = 1; g.mm_tid = g.mm_id; g.mm_t0 = now; g.mm_tlast = 0; g.mm_tmod = 0;
        g.mm_ticks = g.mm_tlticks = g.mm_tmticks = g.mm_passes = 0;
        return;
    }
    if (!g.mm_on) return;
    g.mm_passes++;
    if (kind != K_DRAW) g.mm_ticks++;
    if (act) { g.mm_tlast = now; g.mm_tlticks = g.mm_ticks; }
    if (!g.mm_tmod && game_magic_id != g.mm_tid) { g.mm_tmod = now; g.mm_tmticks = g.mm_ticks; }
    u64 ref = g.mm_tlast > g.mm_tmod ? g.mm_tlast : g.mm_tmod;
    if (g.mm_tmod && now - ref > 1500000) mm_end();
    else if (now - g.mm_t0 > 60000000) mm_end();       // safety: 60 s
}

#pragma clang attribute pop
#pragma clang section text=""

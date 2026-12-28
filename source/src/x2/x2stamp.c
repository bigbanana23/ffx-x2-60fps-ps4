// Feature STAMP (test11): spell files whose new objects can miss their first step. Port of the STAMP part of src/mag018.c.
//
// 65 spell files (family E) count a frame stamp byte up once per draw; their scene walks skip objects whose own byte +0x32
// equals it ("done this pass"). A new object starts with 0xff there, so one made in the pass whose stamp is 0xff misses its
// first step. Two passes per tick bring that pass twice as early. In FFX this crashed Holy in about 1 cast of 3.
// The value 0xff is skipped: a stamp at 0xfe is set to 0xff before the pass, so the file's own count makes it 0.
// Module base = resolved address of its start export (GOT slot of the stub called at 0x5a5871) minus the export's offset.
#pragma clang section text=".cave2" rodata=".cave2.ro"
#include "x2stamp_tab.h"                 // tools/x2/x2stamp.py
extern u8* volatile mm_got;              // 0xc0b350: address of the loaded spell file's start function
extern volatile s32 game_magic_started;  // 0x1467da8: 0 at load, 1 at start (with the handle = the test of the game itself, 0x5a63c0)
CFG u8 cfg_nostamp = 0;                  // "effect stamp fix off"

// A spell file is loaded and started. (0xb9bf3c is only the stop countdown 0, 1, 2; it is -1 while an effect plays: hardware 12/25.)
// With no file loaded the slot holds an "unresolved" marker, 0xeffffffe00000110: never follow it.
static __attribute__((noinline, minsize)) int mag_live(void) {
    return magic_id() >= 0 && game_magic_started && mm_got && !((u64)mm_got >> 40);
}

// Files 718 and 797 hold text pictures and exist once per language (magic_0718_us.prx ..): same code, but the variables behind the pictures
// sit elsewhere. The tables have the US addresses; the distance comes from one `lea rdi, [timeline object]` of the file (tools/x2/x2lang.py).
static __attribute__((noinline, minsize)) s32 mag_lang(s32 id, const u8* base) {
    return id == 718 ? *(const s32*)(base + 0x32f) - 0xb102d : id == 797 ? *(const s32*)(base + 0x35e) - 0xe9f46 : 0;
}

static __attribute__((noinline, minsize)) void stamp_pre(int kind) {     // stays in cave 2: the main cave is nearly full
    s32 id = magic_id();
    if (!mag_live()) { g.st_id = -1; g.st_at = 0; return; }
    if (id != g.st_id || mm_got != g.st_fn) {
        g.st_id = id; g.st_fn = mm_got; g.st_at = 0;
        for (u32 i = 0; i < sizeof stamp_tab / sizeof stamp_tab[0]; i++) {
            if (stamp_tab[i].id != id) continue;
            u8* b = g.st_fn - stamp_tab[i].start; const u8* c = b + stamp_tab[i].chk;
            static const u8 chk[8] = {0x85, 0xc0, 0x0f, 0x94, 0xc0, 0x0f, 0xb6, 0xc0};
            int ok = !((u64)b & 0x3fff);
            for (int k = 0; ok && k < 8; k++) ok = c[k] == chk[k];
            if (ok) g.st_at = b + stamp_tab[i].at;
            logf("stamp: effect %d at %p%s", id, b, ok ? "" : " NOT RECOGNISED, left alone");
        }
    }
    if (g.st_at && !cfg_nofix && !cfg_nostamp && *g.st_at == 0xfe) {
        *g.st_at = 0xff;
        logf("stamp: effect %d, 0xff skipped (%s pass)", id, kind == K_DRAW ? "draw-only" : "logic / stock");
    }
}
#pragma clang section text="" rodata=""

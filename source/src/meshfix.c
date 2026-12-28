// Crash fix (2026-12-18): particle meshes created with zero textures.
//
// Included in ffx60.c only when built with `tools/build.py --meshfix` (defines FFX60_MESHFIX).
// Crash found with the PS5 syslog (Thunder, magic module 78, ~1 s in, draw-only passes only): the module's draw
// callback (overlay dispatch 0x27a990 mode 1, `call [r12+0x20]` 0x27aa3d) steps its particle program; a per-particle
// draw op 0x23a480 calls the dynamic mesh builder 0x24b970 (key = particle << 32 | op index 0x189ea2e8). When no mesh
// exists for the key it creates one: 0x24bf60(key, mode) with texture count [0x189fca00] (number of the particle's
// sub-items that 0x247b70 accepted this pass). With count 0, 0x1125b0 allocates new[0] for the texture array
// (desc+0x98) and the build step 0x120fd0 (via 0x111880) reads tex[0]+0x38 anyway: heap garbage -> strstr(garbage,
// "GNM/") in libc -> SIGSEGV. Fix: no mesh is created while the count is <= 0 (the caller then calls 0x112350(key),
// which returns at once for a missing key); the next pass with sub-items creates it normally.
// Off with "mesh fix off". Log: first skip per kind, `1s mesh:` while skips happen.
#pragma clang section text=".cave2"

extern volatile s32 game_mesh_ntex;                 // 0x189fca00: texture count for the next mesh create
int mesh_new(unsigned long key, int mode);           // 0x24bf60: create a particle mesh (returns 1 if it exists)
__attribute__((section(".cfg"), used)) const volatile u8 cfg_nomesh = 0;   // "mesh fix off" option

int mesh_hook(unsigned long key, int mode) {
    s32 n = game_mesh_ntex;
    if (n > 0 || cfg_nomesh) return mesh_new(key, mode);
    int k = g.kind == K_DRAW ? 0 : 1;
    if (!g.n_mesh[k] && !g.mesh_seen[k]) {
        g.mesh_seen[k] = 1;
        logf("mesh: create with %d textures skipped (key %#lx mode %#x, %s pass)", n, key, mode,
             k ? "logic/stock" : "draw-only");
    }
    g.n_mesh[k]++;
    return 0;
}

static void mesh_report(void) {
    if (!g.n_mesh[0] && !g.n_mesh[1]) return;
    logf("1s mesh: zero-texture creates skipped draw %u logic %u", g.n_mesh[0], g.n_mesh[1]);
    g.n_mesh[0] = g.n_mesh[1] = 0;
}

#pragma clang section text=""

// Crash fix X2-CRASH1 (feature MESH, test10): particle meshes created with zero parts. Port of src/meshfix.c (FFX, 2026-12-18).
//
// Found on hardware 2026-12-25 with test1 (effect 78) and test9rc (effect 749), same backtrace both times: the draw op
// pppKeTh 0x55fd80 -> mesh builder 0x5a50a0 (key = particle << 32 | op index 0x1467c80). Without a mesh for the key it
// creates one, 0x5a55b0(key, mode), with the part count [0x18741b60] = number of sub-items drawn this pass. The count is
// 0 when the op is drawn before its first sub-item exists; the part list is then empty and the build step 0x1214e0
// (from 0x10d4c0) reads a texture name out of it: strstr(garbage, "GNM/") -> SIGSEGV.
// Fix: no create while the count is <= 0. The callers then free the key (0x10d100), harmless for a missing key; the next
// pass that has sub-items creates the mesh normally. A mesh that exists already takes another path (stock skips 0 there).
#pragma clang section text=".cave2"

extern volatile s32 mesh_nparts;                     // 0x18741b60: part count for the next mesh create
int mesh_new(u64 key, int mode);                     // 0x5a55b0: create a particle mesh (1 = it exists)
CFG u8 cfg_nomesh = 0;                               // "mesh fix off"

int mesh_hook(u64 key, int mode) {
    s32 n = mesh_nparts;
    if (n > 0 || gp_magic != MAGIC || cfg_nomesh) return mesh_new(key, mode);
    int k = g.kind == K_DRAW ? 0 : 1;
    if (!g.mesh_total[k]++)
        logf("mesh: create with %d parts skipped (key %#llx, effect %d, %s pass)", n, key, magic_id(), k ? "logic / stock" : "draw-only");
    g.n_mesh[k]++;
    return 0;
}

static void mesh_report(void) {
    if (!g.n_mesh[0] && !g.n_mesh[1]) return;
    logf("1s mesh: zero-part creates skipped: draw-only %u logic %u", g.n_mesh[0], g.n_mesh[1]);
    g.n_mesh[0] = g.n_mesh[1] = 0;
}
#pragma clang section text=""

// Camera at 60 fps: port of PC X2-SMOOTH-001 (FOV, RENDERHOLD, CUTDEG 20, LASTWRITE on; RHCUT and traces left out).
// The view is built once per logic tick. A logic pass draws it half way between ticks k-1 and k, a draw-only pass draws
// tick k. The game's own view is put back (and re-committed) at the start of the next pass.
int  cam_finalize(int vp, int pass);     // Cam_ViewportFinalize 0x351d30 (PC 0x64FC10): 0 = built a view
void cam_commit(float* view, int slot);  // Cam_CommitView 0x10b5a0 (PC 0x449960); returns at once on skip-render
void cam_set_fov(float* v);              // Gfx_SetCameraFov 0x10baf0
void cam_set_aspect(float* v);           // Gfx_SetCameraAspect 0x10bb30
extern float game_view[16];              // 0x1844cb80 (PC 0x01ACCD80)
extern volatile u32 game_cam_lookat;     // fixed look-at camera active (PC 0x01ACCD74)
extern volatile u32 game_cam_map;        // map camera active (PC 0x01ACCE04)
extern volatile u32 game_cam_debug;      // debug camera (PC 0x01ACCE10)
extern u8 game_cam_blocks[];             // 3 x 0x1c0 (PC 0x00E12A40), zoom fields +0x10 / +0x14 / +0x1c
extern u8* volatile game_hd;             // HD renderer object (PC 0x00DCDA04); camera "slot still free" mask at +0x2e0
CFG u8 cfg_nocam = 0;

struct camhist {
    float prev[16], pend[16];                          // tick k-1 / k while a logic pass runs, prev = tick k after it
    float prev_blk[3], pend_blk[3], prev_fov[2], pend_fov[2];
    s32 tag, pend_tag;
    u8 valid, has_pend, prev_fov_ok, pend_fov_ok;
};
struct cam {
    struct camhist h[3];
    float orig[16], out[16];
    float seen_fov[3], seen_aspect[3];
    u8 seen_ok[3], written, committed, first;
    s32 vp;                                            // viewport being finalized now, -1 = none
    u32 interp, cut, rotcut, fov, fovcut, skip, held;  // per second
#ifdef X2_HOLD
#ifdef X2_TRACECAM
    u32 trn;
#endif
    struct { float v[2], prev[2]; u8 last, prev_ok; } map;    // X2-MAPCAM (x2hold.c): [0] FOV, [1] aspect as the map camera set them
#endif
};

#ifdef X2_TRACECAM
// debug: who writes the view, field of view and aspect, in which order (room 59, 90 lines)
extern u8 game_saveblk[];
#pragma clang section text=".cave2" rodata=".cave2.ro"
static __attribute__((noinline, minsize)) void trcam(const char* who, int x, float v) {
    if (*(volatile u16*)game_saveblk != 59 || (g.cam->trn += 1) < 4000 || g.cam->trn > 4090) return;
    logf("tcam %s %d kind %d pass %u v %d view %d %d %d %d pos %d %d %d", who, x, (int)g.kind, (u32)g.passes, (int)(v * 10000), (int)(game_view[0] * 10000), (int)(game_view[1] * 10000),
         (int)(game_view[5] * 10000), (int)(game_view[10] * 10000), (int)(game_view[12] * 100), (int)(game_view[13] * 100), (int)(game_view[14] * 100));
}
#pragma clang section text="" rodata=""
#else
#define trcam(a, b, c)
#endif
static int cam_source(void) { return game_cam_map ? 3 : (game_cam_lookat ? 2 : 1); }

// Commit to slot 0. LASTWRITE: the HD camera setter 0x155140 keeps only the first write per slot and frame, and the map
// camera has written the raw tick already, so re-arm the slot: the last write (ours) wins.
static void commit_slot0(void) {
    u8* hd = game_hd;
    if (hd) *(volatile u32*)(hd + 0x2e0) |= 1;
    cam_commit(game_view, 0);
}
static void cam_write(struct cam* c, const float* out, int tag) {
    memcpy(c->orig, game_view, 64);
    memcpy(c->out, out, 64);
    memcpy(game_view, out, 64);
    c->written = 1;
    if (tag == 3 || tag == 1) { commit_slot0(); c->committed = 1; }
}
// The finalize sets FOV and aspect through these two; record what the game set for the viewport being finalized.
void cam_fov_hook(float* v) {
    if (gp_magic == MAGIC && g.cam && g.cam->vp >= 0) g.cam->seen_fov[g.cam->vp] = *v;
    cam_set_fov(v);
}
void cam_aspect_hook(float* v) {
    if (gp_magic == MAGIC && g.cam && g.cam->vp >= 0) { g.cam->seen_aspect[g.cam->vp] = *v; g.cam->seen_ok[g.cam->vp] = 1; }
    cam_set_aspect(v);
}

// Draw-only pass: if the game moved the camera since tick k, draw tick k anyway (not past a cut).
static void cam_hold(struct cam* c, int vp) {
    struct camhist* h = &c->h[vp];
    int tag = cam_source();
    if (cfg_nocam || !h->valid || game_cam_debug || tag != h->tag || (tag == 1 && vp == 1)) return;
    if (c->written && memcmp(game_view, c->out, 64) == 0) return;
    if (memcmp(game_view, h->prev, 64) == 0) return;
    float ia[16], ib[16];
    if (!affine_inverse(game_view, ia) || !affine_inverse(h->prev, ib)) return;
    float d[3] = { ia[12] - ib[12], ia[13] - ib[13], ia[14] - ib[14] };
    if (dot3(d, d) > CUT_DIST * CUT_DIST) return;
    cam_write(c, h->prev, tag);
    c->held++;
}

static void cam_on_finalized(struct cam* c, int vp) {
    struct camhist* h = &c->h[vp];
    if (g.kind == K_DRAW) { cam_hold(c, vp); return; }
    if (g.kind != K_LOGIC && g.kind != K_CATCHUP) return;
    int tag = cam_source();
    int ours = c->written && memcmp(game_view, c->out, 64) == 0;
    memcpy(h->pend, ours ? c->orig : game_view, 64);   // history keeps the game's matrix, never ours
    h->pend_tag = tag;
    h->has_pend = 1;
    u8* blk = game_cam_blocks + vp * 0x1c0;
    h->pend_blk[0] = *(float*)(blk + 0x10); h->pend_blk[1] = *(float*)(blk + 0x14); h->pend_blk[2] = *(float*)(blk + 0x1c);
    h->pend_fov_ok = c->seen_ok[vp];
    h->pend_fov[0] = c->seen_fov[vp]; h->pend_fov[1] = c->seen_aspect[vp];
    if (cfg_nocam || ours || game_cam_debug || g.kind != K_LOGIC) return;
    if (tag == 1 && vp == 1) return;                   // viewport 1's special commit slots
    if (!h->valid || h->tag != tag) { c->skip++; return; }
    int fov_mid = 0;
    if (tag == 1 && h->pend_fov_ok && h->prev_fov_ok) {
        for (int i = 0; i < 3; i++) {
            float a = h->prev_blk[i], b = h->pend_blk[i], m = fabsf_(a) > fabsf_(b) ? fabsf_(a) : fabsf_(b);
            if (m > 0 && fabsf_(a - b) > 0.25f * m) { c->fovcut++; return; }      // zoom cut
            if (a != b) fov_mid = 1;
        }
        if (h->prev_fov[0] != h->pend_fov[0] || h->prev_fov[1] != h->pend_fov[1]) fov_mid = 1;
    }
    float ia[16], ib[16], out[16];
    if (affine_inverse(h->prev, ia) && affine_inverse(game_view, ib)) {           // turn > 20 degrees: a cut (CUTDEG)
        float la = dot3(ia + 8, ia + 8), lb = dot3(ib + 8, ib + 8), dt = dot3(ia + 8, ib + 8);
        if (la > 1e-12f && lb > 1e-12f && dt < 0.9396926f * sqrtf_(la * lb)) { c->rotcut++; return; }
    }
    if (!interp_view_half(h->prev, game_view, out)) { c->cut++; return; }
    if (fov_mid) {
        float f = 0.5f * (h->prev_fov[0] + h->pend_fov[0]), a = 0.5f * (h->prev_fov[1] + h->pend_fov[1]);
        cam_set_fov(&f);                               // the next finalize sets the game's values again
        cam_set_aspect(&a);
        c->fov++;
    }
    if (memcmp(out, game_view, 64) == 0) return;
    cam_write(c, out, tag);
    if (!c->first) { c->first = 1; logf("cam: first interpolated view (source %d, viewport %d)", tag, vp); }
    c->interp++;
}

// Replaces the four Cam_ViewportFinalize CALLs in Sg_MainLoop.
int cam_finalize_hook(int vp, int pass) {
    struct cam* c = gp_magic == MAGIC ? g.cam : 0;
    int rec = c && vp >= 0 && vp <= 2;
    if (rec) { c->vp = vp; c->seen_ok[vp] = 0; }
    if (c) trcam("fin>", vp, 0);
    int r = cam_finalize(vp, pass);
    if (!rec) return r;
    c->vp = -1;
    trcam("fin<", r, 0);
    if (r == 0) cam_on_finalized(c, vp);
    trcam("ours", vp, 0);
    return r;
}

static void cam_pre(int kind) {
    struct cam* c = g.cam;
    if (!c) return;
    if (c->written && memcmp(game_view, c->out, 64) == 0) {     // put the game's view back before anything reads it
        memcpy(game_view, c->orig, 64);
        if (c->committed) commit_slot0();
    }
    c->written = c->committed = 0;
    for (int i = 0; i < 3; i++) {
        c->h[i].has_pend = 0;
        if (kind == K_STOCK) c->h[i].valid = 0;
    }
}
static void cam_post(void) {
    struct cam* c = g.cam;
    if (!c || (g.kind != K_LOGIC && g.kind != K_CATCHUP)) return;
    for (int i = 0; i < 3; i++) {
        struct camhist* h = &c->h[i];
        if (!h->has_pend) { h->valid = 0; continue; }           // viewport not drawn this tick: history broken
        memcpy(h->prev, h->pend, 64);
        memcpy(h->prev_blk, h->pend_blk, sizeof h->prev_blk);
        memcpy(h->prev_fov, h->pend_fov, sizeof h->prev_fov);
        h->prev_fov_ok = h->pend_fov_ok;
        h->tag = h->pend_tag;
        h->valid = 1;
    }
}
COLD_BEGIN
static void cam_init(void) {
    g.cam = (struct cam*)malloc(sizeof(struct cam));
    if (g.cam) { memset(g.cam, 0, sizeof(struct cam)); g.cam->vp = -1; }
    logf("camera smoothing: %s (state %p)", cfg_nocam ? "off (patch option)" : "on", (void*)g.cam);
}
static void cam_report(void) {
    struct cam* c = g.cam;
    if (!c) return;
    if (c->interp || c->cut || c->rotcut || c->fov || c->fovcut || c->skip || c->held)
        logf("1s cam: interp %u cut %u rotcut %u fov %u fovcut %u skip %u held %u src %d", c->interp, c->cut, c->rotcut, c->fov,
             c->fovcut, c->skip, c->held, cam_source());
    c->interp = c->cut = c->rotcut = c->fov = c->fovcut = c->skip = c->held = 0;
}
COLD_END

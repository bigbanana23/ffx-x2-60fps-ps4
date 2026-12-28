// Characters move at 60 fps: port of PC X2-SMOOTH-002 (WARP, RENDERHOLD, CHILDREL on; NOCLOTH / trace left out).
// Each actor's root matrix is set once per logic tick. A logic pass draws it half way between the last two ticks, a
// draw-only pass draws tick k. Children (weapons, props) are moved with their parent. Roots are put back in act_pre.
void act_drawmain(void);                 // Ch_DrawMain 0x3f1350 (PC 0x6DBA00)
extern u8* volatile game_actors;         // actor array (PC 0x01CC9604)
extern volatile s32 game_actor_count;    // (PC 0x01CC9600)
CFG u8 cfg_noact = 0;
#define A_MAX    512
#define A_STRIDE 0xa20                   // PC 0x910
#define A_ROOT   0x220                   // PC 0x1DC
#define A_PARENT 0x1c8                   // PC 0x1A8, 8-byte pointer
#define WARP_MIN 30.0f                   // a step > 30 units and > 3x the previous one is a warp, not a move
#define WARP_RATIO 3.0f

struct ahist { float m[2][16]; float step[2]; u16 id; u8 n, ns; };   // m[0] tick k-1, m[1] tick k
struct act {
    struct ahist h[A_MAX];
    float orig[A_MAX][16], out[A_MAX][16];
    u16 widx[A_MAX]; s16 slot_w[A_MAX];                // write index -> slot, slot -> write index (-1 = not written)
    u8* hist_base; u8* w_base; s32 w_n;
    u8 applied, recorded;
    u32 interp, cut, warp, hold, child, skip_hist, skip_moved, draws;     // per second
    u32 warp_lines, hold_lines;
};

static float tdist(const float* a, const float* b) {
    float d[3] = { a[12] - b[12], a[13] - b[13], a[14] - b[14] };
    return sqrtf_(dot3(d, d));
}
static void act_record(struct act* s) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0) { s->hist_base = 0; return; }
    if (n > A_MAX) n = A_MAX;
    if (base != s->hist_base) { for (int i = 0; i < A_MAX; i++) s->h[i].n = 0; s->hist_base = base; }
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        struct ahist* h = &s->h[i];
        u16 id = *(u16*)a;
        if (a[2] == 0) { h->n = 0; continue; }
        if (h->n && h->id != id) h->n = 0;
        if (!h->n) h->ns = 0;
        memcpy(h->m[0], h->m[1], 64);
        memcpy(h->m[1], a + A_ROOT, 64);
        if (h->n) { h->step[0] = h->step[1]; h->step[1] = tdist(h->m[0], h->m[1]); if (h->ns < 2) h->ns++; }
        h->id = id;
        if (h->n < 2) h->n++;
    }
    for (int i = n; i < A_MAX; i++) s->h[i].n = 0;
}
static void act_write(struct act* s, int i, float* root, const float* out) {
    int w = s->w_n++;
    s->widx[w] = (u16)i; s->slot_w[i] = (s16)w;
    memcpy(s->orig[w], root, 64);
    memcpy(s->out[w], out, 64);
    memcpy(root, out, 64);
}
static int is_warp(const struct ahist* h) {
    float cur = h->step[1], prev = h->ns >= 2 ? h->step[0] : 0.0f;
    return cur > WARP_MIN && cur > WARP_RATIO * prev;
}
static u8* act_parent(const u8* a) { return *(u8* const*)(a + A_PARENT); }

// Children (up to 4 levels): child root = child . inverse(parent as the game had it) . parent as drawn.
static void act_children(struct act* s, u8* base, s32 n) {
    for (int pass = 0; pass < 4; pass++) {
        int progress = 0;
        for (int i = 0; i < n; i++) {
            u8* a = base + (u64)i * A_STRIDE;
            u8* p = act_parent(a);
            if (a[2] == 0 || !p || s->slot_w[i] >= 0 || p < base) continue;
            u64 off = (u64)(p - base), pi = off / A_STRIDE;
            if (off % A_STRIDE || pi >= (u64)n || pi == (u64)i || s->slot_w[pi] < 0) continue;
            int pw = s->slot_w[pi], ok = 1;
            float inv[16], tmp[16], out[16], *root = (float*)(a + A_ROOT);
            if (!affine_inverse(s->orig[pw], inv)) continue;
            mat_mul(root, inv, tmp);
            mat_mul(tmp, s->out[pw], out);
            for (int k = 0; k < 16; k++) if (!finite_(out[k])) ok = 0;
            if (!ok || memcmp(out, root, 64) == 0) continue;
            act_write(s, i, root, out);
            s->child++; progress++;
        }
        if (!progress) break;
    }
}

// logic: 1 = draw at t = 0.5 (logic pass), 0 = draw tick k (draw-only pass)
static void act_apply(struct act* s, int logic) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0 || base != s->hist_base) return;
    if (n > A_MAX) n = A_MAX;
    s->w_base = base; s->w_n = 0;
    for (int i = 0; i < n; i++) s->slot_w[i] = -1;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        if (a[2] == 0 || act_parent(a)) continue;
        struct ahist* h = &s->h[i];
        if (h->n < (logic ? 2 : 1) || h->id != *(u16*)a) { s->skip_hist++; continue; }
        float* root = (float*)(a + A_ROOT);
        int moved = memcmp(root, h->m[1], 64) != 0;
        if (!logic) {
            if (!moved) continue;
            if (s->hold_lines < 20) { s->hold_lines++; logf("act: slot %d id %#x moved on a draw-only pass, drawn at tick k", i, h->id); }
            act_write(s, i, root, h->m[1]);
            s->hold++;
            continue;
        }
        if (moved) { s->skip_moved++; continue; }
        if (is_warp(h)) {
            s->warp++;
            if (s->warp_lines < 30) {
                s->warp_lines++;
                logf("act: warp, no blend: slot %d id %#x step %d (previous %d) pos (%d, %d, %d)", i, h->id, (int)h->step[1],
                     h->ns >= 2 ? (int)h->step[0] : -1, (int)root[12], (int)root[13], (int)root[14]);
            }
            continue;
        }
        float out[16];
        if (!interp_half(h->m[0], h->m[1], out)) { s->cut++; continue; }
        if (memcmp(out, root, 64) == 0) continue;
        act_write(s, i, root, out);
        s->interp++;
    }
    act_children(s, base, n);
}

// Replaces the four Ch_DrawMain CALLs in Sg_MainLoop (one or two run per pass).
void act_draw_hook(void) {
    struct act* s = gp_magic == MAGIC ? g.act : 0;
    if (s) {
        if (!s->applied) {
            s->applied = 1;
            if (g.kind == K_LOGIC || g.kind == K_CATCHUP) {
                act_record(s);
                s->recorded = 1;
                if (g.kind == K_LOGIC && !cfg_noact) act_apply(s, 1);
            } else if (g.kind == K_DRAW && !cfg_noact) act_apply(s, 0);
        }
        s->draws++;
    }
    act_drawmain();
}
static void act_pre(int kind) {
    struct act* s = g.act;
    if (!s) return;
    if (s->w_n && game_actors == s->w_base) {
        s32 n = game_actor_count;
        for (int w = 0; w < s->w_n; w++) {
            if (s->widx[w] >= n) continue;
            float* root = (float*)(s->w_base + (u64)s->widx[w] * A_STRIDE + A_ROOT);
            if (memcmp(root, s->out[w], 64) == 0) memcpy(root, s->orig[w], 64);
        }
    }
    s->w_n = 0;
    s->applied = s->recorded = 0;
    if (kind == K_STOCK) s->hist_base = 0;             // history restarts after holds
}
static void act_post(void) {
    struct act* s = g.act;
    if (s && (g.kind == K_LOGIC || g.kind == K_CATCHUP) && !s->recorded) act_record(s);
}
COLD_BEGIN
static void act_init(void) {
    g.act = (struct act*)malloc(sizeof(struct act));
    if (g.act) memset(g.act, 0, sizeof(struct act));
    logf("character smoothing: %s (state %p, %u bytes)", cfg_noact ? "off (patch option)" : "on", (void*)g.act, (u32)sizeof(struct act));
}
static void act_report(void) {
    struct act* s = g.act;
    if (!s) return;
    if (s->interp || s->cut || s->warp || s->hold || s->child || s->skip_moved)
        logf("1s act: actors %d interp %u child %u cut %u warp %u hold %u skip(hist %u moved %u) draws %u", game_actor_count, s->interp,
             s->child, s->cut, s->warp, s->hold, s->skip_hist, s->skip_moved, s->draws);
    s->interp = s->child = s->cut = s->warp = s->hold = s->skip_hist = s->skip_moved = s->draws = 0;
}
COLD_END

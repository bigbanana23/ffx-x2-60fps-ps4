// Limbs, faces, cloth: port of PC X2-SMOOTH-003 (GATES, HOLD, LOOPGUARD, LOOPEND, ENDEXTRAP + ONCE, SHORTLOOP, PHASE,
// KEYHOLD, SANITY, DAMPHOLD, PEEL + PEEL-SKEL) with the FFX PS4 lessons of src/ffx60.c (SLERP, FORMMATCH, cloth held on
// every draw-only pass) and TEXANIM-001, which the extra skeleton jobs need. Built with -DX2_LIMB (test4 on). UNTESTED.
//
// The engine's half-rate motion switch halves each Ch_StepMotion step. A logic pass samples tick k and steps the clock by
// half a frame; the draw-only pass samples k + 1/2 and steps the other half (lim_walk). A half step that was not taken is
// paid, clock only, at the next logic step (the debt).
// Different from FFX: Ch_UpdateAllActors here runs the skeleton job itself (0x3ec360, on the game thread), so the walk
// does too, and everything our extra step writes into the bones is put back before the next pass (lim_pre). Logic then
// always starts from the stock pose, damped bones and motion blends included.
#pragma clang section text=".cave2"
void lim_step(u8* a, int full);          // Ch_StepMotion 0x3e69a0
void lim_seq(u8* a);                     // Ch_SeqFrame 0x3fbfa0
void lim_motev(u8* a);                   // Ch_MotevDispatch 0x3eab60
void lim_noskel(void);                   // Ch_NoSkelPass 0x3ed880
void lim_sync(void);                     // job sync 0x727540
void lim_job(u8* start, s32* mode, s32* span);       // skeleton job 0x3ec360
void texanim_step(int id, void* b, void* c);         // 0x207760
void cloth_attach(u8* a, int z);         // 0x3e8f60 \  the cloth job 0x3f1220
void cloth_sim(u8* a);                   // 0x3f7c80  > runs these per actor
void cloth_deform(u8* a);                // 0x3f09e0 /
void rot_x(float* dst, const float* src, float ang);   // 0x188330 \  bone rotations of the skeleton job
void rot_y(float* dst, const float* src, float ang);   // 0x1882a0  > (0x3e9a68..0x3e9a9c)
void rot_z(float* dst, const float* src, float ang);   // 0x188210 /
float sinf(float); float cosf(float); float acosf(float); float asinf(float); float atan2f(float, float);
extern volatile s32 game_half;           // 0x1241c94 half-rate switch
extern volatile s8  game_freeze;         // 0xef8490 actor freeze
extern u8 game_op116[];                  // 0x5af7b0 effect-script op 0x116 (silhouette copy of the dressphere change)
extern volatile u64 game_op116_slot;     // 0xbef210 its entry in the op table
CFG u8 cfg_nolimbs = 0;                  // "limb smoothing off"
CFG u8 cfg_nonets = 0;                   // "limb pose fixes off"
CFG u8 cfg_nocloth = 0;                  // "cloth hold off"
CFG u8 cfg_notexanim = 0;                // "character texture fix off"
CFG u8 cfg_nopeel = 0;                   // "dressphere change hold off"
CFG u8 cfg_nochr = 0;                    // "model re-listing off"
void chr_add(void* model);               // 0x108630 adds a model to the HD renderer's list (count +0x1c9a0, array +0x1c9a8)
#define L_MODEL 0x930
#define HD_MODELS 0x1c9a0
#define CHR_MAX 128

// actor offsets (evidence: PLAN_X2.md "Limbs")
#define L_SKIP   0x1ab                   // skipped by the game when SKIP != 0 and KEEP == 0
#define L_KEEP   0x1ac
#define L_FLAGS  0x1bc                   // u64: 0x40 scripted motion, bit 24 "step this actor", bit 16 "ease list nodes only"
#define L_STEPF  0x1000000u
#define L_HDR    0x200                   // bone count u16 at +10
#define L_BONES  0x390
#define L_SEQ    0x7f0
#define L_START  0x7f8
#define L_END    0x7fc
#define L_LEN    0x800
#define L_LOOPS  0x804                   // s16
#define L_CLOCK  0x820                   // 24.8 frames
#define L_SCLK   0x824                   // clock the pose was sampled at
#define L_POSE   0x828
#define L_NODES  0x830
#define L_BLEND  0x83a                   // s16: ticks left of the blend into a new motion
#define L_RATE   0x83e                   // u16: clock step of the last call
#define L_MAP    0x840                   // pose entry -> bone (count u16 +2, u16 entries +8, 0xffff = none; null = 1:1)
#define L_KEYRES 0x8d4                   // key units per turn (0x1000..0x8000)
#define PE_STRIDE 0x240                  // pose entry: 9 channel nodes
#define N_SIZE   0x40                    // node: next +0, type +9 (0 linear), key +0x2a, previous key +0x2c, floats +0x30 / +0x34
#define B_STRIDE 0x180
#define B_ANG    0x100                   // rotation x, y, z (radians), then translation, scale: 24 floats with the targets
#define B_TGT    0x130                   // the same values before damping
#define B_KEEP   0x60
#define P_MAXB   1024
#define R_MAXB   256                     // bones per actor in the tick records
#define R_N      64
#define SAVE_BYTES (768 * 1024)          // bones put back after a draw-only pass (8192 bones)
#define TWO_PI   6.2831853f
#define PI_F     3.14159265f
#define JOB_BONES 0x96
#define CLOCK_HALF 0x80

struct lreg { u16 off, len; };
// Actor fields the extra step / skeleton job write (job sub-functions 0x3e9590, 0x3ea180; blink 0x3ec590, face 0x3ecce0)
static const struct lreg k_common[] = { { 0x178, 4 }, { 0x19c, 8 }, { 0x5a0, 0x1d0 } };
static const struct lreg k_face[] = { { 0x498, 0x24 }, { 0x54c, 4 }, { 0x560, 0x30 } };
#define L_HOLD 0x240

struct prec { u16 id, owner; u8 n, cur; u32 stamp; s16 ang[2][R_MAXB * 3]; };    // target angles of two ticks, turns * 65536
struct psave { u8* bones; u32 off; u16 nb; };
struct lim {
    u8* debt_base;
    u8 debt[A_MAX], walked[A_MAX], held[A_MAX], rec_of[A_MAX];
    u16 debt_id[A_MAX], step_id[A_MAX];
    s32 clk[A_MAX];                      // clock after the logic step (PHASE)
    struct psave ps[A_MAX];
    u8* hold_base; s32 hold_n;
    u8* save; u32 save_used;
    u32 tick;
    s32 peel, peel_id; u64 peel_at;      // PEEL: 0 none, 1 change seen, 2 its module left, 3 the module after it
    u8 in_step, live, peel_live, slerp_ok, first, first_phase, first_net;
    float sgn[3];
    u32 walks, stepped, pays, batches, gseq, gmotev, wrap, clamp, ghold, loopend, stock, phase, realign, overflow;   // per second
    u32 n_slerp, n_key, n_form, n_sanity, n_endx, n_damp, n_blend, n_peel;
    volatile u32 n_cloth, n_tex, n_texrun;
    void* chr[CHR_MAX]; u32 chr_n, n_chr; u8 first_chr;  // CHR-001: models the last logic pass listed
    u8 eq[P_MAXB], anim[P_MAXB * 3];                     // work space of one actor's step
    struct prec rec[R_N];
    u8 hold[A_MAX][L_HOLD];
};
#define LI(a, o)  (*(s32*)((a) + (o)))
#define LS16(a, o) (*(s16*)((a) + (o)))
#define LP(a, o)  (*(u8**)((a) + (o)))
#define LFL(a)    (*(u64*)((a) + L_FLAGS))

static int lim_slot(const u8* a) {
    const u8* base = game_actors; s32 n = game_actor_count;
    if (!base || a < base) return -1;
    u64 d = (u64)(a - base), i = d / A_STRIDE;
    return d % A_STRIDE == 0 && i < (u64)n && i < A_MAX ? (int)i : -1;
}
static int in_range(const u8* a) { return a[2] != 0 && (a[L_SKIP] == 0 || a[L_KEEP] != 0); }
static int bone_count(const u8* a) {
    const u8* hdr = LP(a, L_HDR);
    int n = hdr ? *(const u16*)(hdr + 10) : 0;
    return n <= P_MAXB ? n : 0;
}
static int bone_of(const u8* a, int e, int nb) {
    const u8* map = LP(a, L_MAP);
    if (!map) return e < nb ? e : -1;
    if (e >= *(const u16*)(map + 2)) return -1;
    u16 v = *(const u16*)(map + 8 + 2 * e);
    return v == 0xffff || v >= nb ? -1 : (int)v;
}
static float floorf_(float x) { float r; __asm__("vroundss $9, %1, %1, %0" : "=x"(r) : "x"(x)); return r; }
static float turn_diff(float x, float y) {               // |x - y| in turns, wrapped to [0, 0.5]
    float d = x - y;
    d -= (float)(s32)d;
    if (d > 0.5f) d -= 1.0f;
    if (d < -0.5f) d += 1.0f;
    return d < 0 ? -d : d;
}
static float short_arc(float d) {                        // radians, wrapped to [-pi, pi]
    d -= TWO_PI * floorf_(d / TWO_PI + 0.5f);
    return d;
}
static float* bval(u8* bones, int b, int off) { return (float*)(bones + (u64)b * B_STRIDE + off); }

// ---- HOLD: actor fields put back at the next pass
static void hold_copy(struct lim* L, int i, u8* a, int restore) {
    u8* p = L->hold[i];
    const struct lreg* t[2] = { k_common, k_face };
    u32 cnt[2] = { sizeof k_common / sizeof *k_common, sizeof k_face / sizeof *k_face };
    for (int s = 0; s < L->held[i]; s++)
        for (u32 r = 0; r < cnt[s]; r++) {
            if (restore) memcpy(a + t[s][r].off, p, t[s][r].len); else memcpy(p, a + t[s][r].off, t[s][r].len);
            p += t[s][r].len;
        }
}
static void hold_restore(struct lim* L) {
    if (!L->hold_base) return;
    if (game_actors == L->hold_base) {
        s32 n = game_actor_count;
        if (n > L->hold_n) n = L->hold_n;
        for (int i = 0; i < n; i++) {
            u8* a = L->hold_base + (u64)i * A_STRIDE;
            if (L->held[i]) hold_copy(L, i, a, 1);
            struct psave* s = &L->ps[i];
            if (!s->nb || LP(a, L_BONES) != s->bones || bone_count(a) != s->nb) continue;
            const u8* p = L->save + s->off;
            for (int b = 0; b < s->nb; b++) memcpy(s->bones + (u64)b * B_STRIDE + B_ANG, p + (u64)b * B_KEEP, B_KEEP);
        }
    }
    memset(L->held, 0, sizeof L->held);
    memset(L->ps, 0, sizeof L->ps);
    L->save_used = 0;
    L->hold_base = 0;
}

// ---- tick records (SANITY, ENDEXTRAP): target angles after each logic step
static void rec_angles(struct lim* L, int i, const u8* a) {
    if (i < 0) return;
    int nb = bone_count(a);
    u8* bones = LP(a, L_BONES);
    u16 id = *(const u16*)a;
    struct prec* r = L->rec_of[i] ? &L->rec[L->rec_of[i] - 1] : 0;
    if (r && r->owner != i + 1) { r = 0; L->rec_of[i] = 0; }
    if (!nb || nb > R_MAXB || !bones) { if (r) r->n = 0; return; }
    if (!r) {                                            // a free record, or one unused for more than 4 ticks
        for (int k = 0; k < R_N && !r; k++)
            if (!L->rec[k].owner || L->rec[k].stamp + 4 < L->tick) r = &L->rec[k];
        if (!r) return;
        u8 me = (u8)(r - L->rec + 1);
        if (r->owner && L->rec_of[r->owner - 1] == me) L->rec_of[r->owner - 1] = 0;
        r->owner = (u16)(i + 1); r->n = 0;
        L->rec_of[i] = me;
    }
    if (r->id != id || r->stamp + 1 < L->tick) r->n = 0;  // another actor, or ticks in between without a step
    r->id = id;
    r->stamp = L->tick;
    r->cur ^= 1;
    s16* o = r->ang[r->cur];
    for (int b = 0; b < nb; b++)
        for (int c = 0; c < 3; c++) o[b * 3 + c] = (s16)(s32)(bval(bones, b, B_TGT)[c] * (65536.0f / TWO_PI));
    if (r->n < 2) r->n++;
}
static const struct prec* rec_find(struct lim* L, int i, u16 id, int nb) {
    if (i < 0 || !L->rec_of[i] || nb > R_MAXB) return 0;
    const struct prec* r = &L->rec[L->rec_of[i] - 1];
    return r->owner == i + 1 && r->id == id && r->n >= 2 && r->stamp == L->tick ? r : 0;
}

// Copies the bone values of tick k for hold_restore and the pose nets. 0 = no room or no bones (then no nets either).
static const float* pose_save(struct lim* L, int i, u8* a, int nb) {
    u8* bones = LP(a, L_BONES);
    u32 need = (u32)nb * B_KEEP;
    if (!nb || !bones || i < 0) return 0;
    if (!L->save || L->save_used + need > SAVE_BYTES) { L->overflow++; return 0; }
    u8* p = L->save + L->save_used;
    for (int b = 0; b < nb; b++) memcpy(p + (u64)b * B_KEEP, bones + (u64)b * B_STRIDE + B_ANG, B_KEEP);
    L->ps[i].bones = bones; L->ps[i].off = L->save_used; L->ps[i].nb = (u16)nb;
    L->save_used += need;
    return (const float*)p;
}
#define KANG(b, c) k[(b) * 24 + (c)]                     // tick k: drawn angle
#define KTGT(b, c) k[(b) * 24 + 12 + (c)]                //         target angle

// ---- pose nets. They work on the target angles; pose_finish carries them over to the drawn ones.
// PC KEYHOLD: a bone whose two stream keys differ by more than 0x300/0x1000 turn on one rotation channel keeps tick k.
static int key_res(const u8* a) { s32 r = LI(a, L_KEYRES); return r == 0x1000 || r == 0x2000 || r == 0x4000 || r == 0x8000 ? r : 0; }
static void bone_keep(u8* bones, const float* k, int b) { for (int c = 0; c < 3; c++) bval(bones, b, B_TGT)[c] = KTGT(b, c); }
static void keyhold(struct lim* L, u8* a, int nb, const float* k) {
    int res = key_res(a);
    if (!res || (LI(a, L_SCLK) & 0xff) == 0) return;
    u8* pose = LP(a, L_POSE); u8* bones = LP(a, L_BONES);
    int guard = 0, mask = res - 1, thr = 0x300 * (res / 0x1000);
    for (u8* n = LP(a, L_NODES); n && guard < nb * 9; n = *(u8**)n, guard++) {
        if (n < pose || n >= pose + (u64)nb * PE_STRIDE) break;
        u64 off = (u64)(n - pose);
        if (n[9] == 0 || off % PE_STRIDE >= 3 * N_SIZE) continue;
        int d = (LS16(n, 0x2a) - LS16(n, 0x2c)) & mask;
        if (d > res / 2) d = res - d;
        if (d <= thr) continue;
        int b = bone_of(a, (int)(off / PE_STRIDE), nb);
        if (b >= 0) { bone_keep(bones, k, b); L->n_key++; }
    }
}
// FFX FORMMATCH: a bone more than a quarter turn off tick k is rewritten in the other Euler form (x + 1/2, 1/2 - y,
// z + 1/2 turn: the same rotation) when that one is closer to tick k.
static void form_match(struct lim* L, u8* a, int nb, const float* k) {
    u8* bones = LP(a, L_BONES);
    for (int b = 0; b < nb; b++) {
        float* t = bval(bones, b, B_TGT);
        float worst = 0;
        for (int c = 0; c < 3; c++) { float d = turn_diff(t[c] / TWO_PI, KTGT(b, c) / TWO_PI); if (d > worst) worst = d; }
        if (worst <= 0.25f) continue;
        float e[3], f[3] = { t[0] + PI_F, PI_F - t[1], t[2] + PI_F }, de = 0, df = 0;
        for (int c = 0; c < 3; c++) {
            e[c] = KTGT(b, c) + short_arc(t[c] - KTGT(b, c));
            f[c] = KTGT(b, c) + short_arc(f[c] - KTGT(b, c));
            de += fabsf_(e[c] - KTGT(b, c)); df += fabsf_(f[c] - KTGT(b, c));
        }
        if (df >= de) continue;
        memcpy(t, f, 12);
        L->n_form++;
    }
}
// PC SANITY: a bone with a channel that moved > max(0.06 turn, 3x its last tick delta + 0.01) goes back to tick k, whole.
static void sanity(struct lim* L, int i, u8* a, int nb, const float* k) {
    const struct prec* r = rec_find(L, i, *(u16*)a, nb);
    if (!r) return;
    u8* bones = LP(a, L_BONES);
    const s16 *cur = r->ang[r->cur], *prev = r->ang[r->cur ^ 1];
    for (int b = 0; b < nb; b++)
        for (int c = 0; c < 3; c++) {
            float dh = turn_diff(bval(bones, b, B_TGT)[c] / TWO_PI, KTGT(b, c) / TWO_PI);
            s16 t = (s16)(cur[b * 3 + c] - prev[b * 3 + c]);
            float dt = (float)(t < 0 ? -t : t) * (1.0f / 65536.0f);
            if (dh <= 0.06f || dh <= 3.0f * dt + 0.01f) continue;                 // NaN falls through
            bone_keep(bones, k, b);
            L->n_sanity++;
            if (!L->first_net) { L->first_net = 1; logf("limbs: first bone held (id %#x bone %d ch %d, %d/1000 turn)", *(u16*)a, b, c, (int)(dh * 1000)); }
            break;
        }
}
// PC ENDEXTRAP: the pose was held at an animation's end: go on half a tick with the last tick's turn, unless it was
// more than 0.08 turn (a flip or a cut).
static void end_extrap(struct lim* L, int i, u8* a, int nb) {
    const struct prec* r = rec_find(L, i, *(u16*)a, nb);
    u8* bones = LP(a, L_BONES);
    if (!r || !bones) return;
    const s16 *cur = r->ang[r->cur], *prev = r->ang[r->cur ^ 1];
    for (int b = 0; b < nb; b++) {
        float *x = bval(bones, b, B_ANG), *t = bval(bones, b, B_TGT);
        if (memcmp(x, t, 12) != 0) continue;             // damped, or set by the game some other way
        for (int c = 0; c < 3; c++) {
            s16 d = (s16)(cur[b * 3 + c] - prev[b * 3 + c]);
            if (d <= 5243 && d >= -5243) x[c] = t[c] = t[c] + 0.5f * (float)d * (TWO_PI / 65536.0f);
        }
    }
    L->n_endx++;
}

// FFX SLERP: M = Rx . Ry . Rz (row vectors), signs fitted at start against the game's own helpers.
typedef struct { float m[3][3]; } m3;
typedef struct { float w, x, y, z; } quat;
#pragma clang attribute push(__attribute__((minsize, noinline)), apply_to = function)
static m3 m3_mul(const m3* A, const m3* B) {
    m3 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r.m[i][j] = A->m[i][0] * B->m[0][j] + A->m[i][1] * B->m[1][j] + A->m[i][2] * B->m[2][j];
    return r;
}
static m3 rot_row(int ax, float t) {
    float c = cosf(t), s = sinf(t);
    int p = (ax + 1) % 3, q = (ax + 2) % 3;              // rows p, q turn: p += s*q, q -= s*p
    m3 r;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i][j] = i == j ? 1.0f : 0.0f;
    r.m[p][p] = c; r.m[p][q] = s; r.m[q][p] = -s; r.m[q][q] = c;
    return r;
}
static m3 euler_model(const float* e, const float* sg) {
    m3 x = rot_row(0, sg[0] * e[0]), y = rot_row(1, sg[1] * e[1]), z = rot_row(2, sg[2] * e[2]), xy = m3_mul(&x, &y);
    return m3_mul(&xy, &z);
}
static void euler_of(const m3* R, const float* sg, float* out) {
    float s = R->m[0][2];                                // -sin(y)
    if (s > 1) s = 1;
    if (s < -1) s = -1;
    out[0] = atan2f(R->m[1][2], R->m[2][2]) * sg[0];
    out[1] = asinf(-s) * sg[1];
    out[2] = atan2f(R->m[0][1], R->m[0][0]) * sg[2];
}
static void quat_of(const m3* R, quat* q) {              // any consistent convention: only used with row_of_quat
    float t[16] = { R->m[0][0], R->m[0][1], R->m[0][2], 0, R->m[1][0], R->m[1][1], R->m[1][2], 0, R->m[2][0], R->m[2][1], R->m[2][2] };
    const float *m = t;
    float m00 = m[0], m11 = m[5], m22 = m[10], tr = m00 + m11 + m22, s;
    float yz = m[6] - m[9], zx = m[8] - m[2], xy = m[1] - m[4], sxy = m[1] + m[4], sxz = m[2] + m[8], syz = m[6] + m[9];
    if (tr > 0) { s = sqrtf_(tr + 1) * 2; q->w = 0.25f * s; q->x = yz / s; q->y = zx / s; q->z = xy / s; }
    else if (m00 > m11 && m00 > m22) { s = sqrtf_(1 + m00 - m11 - m22) * 2; q->w = yz / s; q->x = 0.25f * s; q->y = sxy / s; q->z = sxz / s; }
    else if (m11 > m22) { s = sqrtf_(1 + m11 - m00 - m22) * 2; q->w = zx / s; q->x = sxy / s; q->y = 0.25f * s; q->z = syz / s; }
    else { s = sqrtf_(1 + m22 - m00 - m11) * 2; q->w = xy / s; q->x = sxz / s; q->y = syz / s; q->z = 0.25f * s; }
}
static m3 row_of_quat(const quat* q) {
    float w = q->w, x = q->x, y = q->y, z = q->z;
    m3 r = { { { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
               { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) },
               { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) } } };
    return r;
}
static quat slerp_q(quat a, quat b, float t) {
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z, ka = 1 - t, kb = t;
    if (d < 0) { b.w = -b.w; b.x = -b.x; b.y = -b.y; b.z = -b.z; d = -d; }
    if (d <= 0.9995f) { float th = acosf(d), sn = sinf(th); ka = sinf((1 - t) * th) / sn; kb = sinf(t * th) / sn; }
    quat r = { ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z };
    float n = sqrtf_(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
    if (n > 0) { r.w /= n; r.x /= n; r.y /= n; r.z /= n; }
    return r;
}
static int m3_near(const m3* a, const m3* b) {
    for (int i = 0; i < 9; i++) if (!(fabsf_((&a->m[0][0])[i] - (&b->m[0][0])[i]) <= 2e-4f)) return 0;
    return 1;
}
static int slerp_selftest(struct lim* L) {
    static const float T[6][3] = { { 0.3f, 0, 0 }, { 0, 0.4f, 0 }, { 0, 0, 0.5f }, { 0.7f, -1.1f, 2.3f }, { -2.9f, 0.6f, -0.4f }, { 1.4f, 1.2f, -2.2f } };
    for (int combo = 0; combo < 8; combo++) {
        float sg[3] = { (combo & 1) ? -1.0f : 1.0f, (combo & 2) ? -1.0f : 1.0f, (combo & 4) ? -1.0f : 1.0f };
        int good = 1;
        for (int t = 0; t < 6 && good; t++) {
            float gm[16] __attribute__((aligned(16))) = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, e[3];
            rot_x(gm, gm, T[t][0]); rot_y(gm, gm, T[t][1]); rot_z(gm, gm, T[t][2]);
            m3 game, m = euler_model(T[t], sg);
            for (int i = 0; i < 9; i++) game.m[i / 3][i % 3] = gm[i / 3 * 4 + i % 3];
            euler_of(&m, sg, e);
            m3 back = euler_model(e, sg);
            quat q; quat_of(&m, &q);
            m3 mq = row_of_quat(&q);
            good = m3_near(&game, &m) && m3_near(&back, &m) && m3_near(&mq, &m);
        }
        if (good) { memcpy(L->sgn, sg, sizeof sg); return 1; }
    }
    return 0;
}
// Slerps the two key rotations of every animated bone; where the engine's per-channel lerp is > 3 degrees off, writes the
// slerp in the Euler form closest to the engine's values. Returns 1 if it judged the actor (KEYHOLD, SANITY then rest).
static int slerp_pose(struct lim* L, u8* a, int nb) {
    int res = key_res(a);
    u32 frac = (u32)LI(a, L_SCLK) & 0xff;
    u8* pose = LP(a, L_POSE); u8* bones = LP(a, L_BONES);
    if (!L->slerp_ok || !res || !frac || !pose) return 0;
    memset(L->anim, 0, (size_t)nb * 3);
    int guard = 0;
    for (u8* n = LP(a, L_NODES); n && guard < nb * 9; n = *(u8**)n, guard++) {
        if (n < pose || n >= pose + (u64)nb * PE_STRIDE) return 0;
        u64 off = (u64)(n - pose); int ch = (int)(off % PE_STRIDE / N_SIZE);
        if (n[9] && ch < 3) L->anim[off / PE_STRIDE * 3 + (u32)ch] = 1;
    }
    float t = (float)frac / 256.0f, turn = TWO_PI / (float)res;
    for (int e = 0; e < nb; e++) {
        const u8* an = &L->anim[e * 3];
        int b = an[0] || an[1] || an[2] ? bone_of(a, e, nb) : -1;
        if (b < 0) continue;
        float kp[3], kn[3], *lv = bval(bones, b, B_TGT);
        for (int c = 0; c < 3; c++) {
            const u8* n = pose + (u64)e * PE_STRIDE + c * N_SIZE;
            if (an[c]) { kp[c] = LS16(n, 0x2c) * turn; kn[c] = LS16(n, 0x2a) * turn; }
            else kp[c] = kn[c] = *(const float*)(n + 0x34) * TWO_PI;
        }
        m3 mp = euler_model(kp, L->sgn), mn = euler_model(kn, L->sgn), ml = euler_model(lv, L->sgn);
        quat qp, qn, ql;
        quat_of(&mp, &qp); quat_of(&mn, &qn); quat_of(&ml, &ql);
        quat qs = slerp_q(qp, qn, t);
        if (!(fabsf_(ql.w * qs.w + ql.x * qs.x + ql.y * qs.y + ql.z * qs.z) <= 0.99966f)) continue;
        m3 ms = row_of_quat(&qs);
        float x[3], f[3], de = 0, df = 0;
        euler_of(&ms, L->sgn, x);
        f[0] = x[0] + PI_F; f[1] = PI_F - x[1]; f[2] = x[2] + PI_F;
        for (int c = 0; c < 3; c++) {
            x[c] = lv[c] + short_arc(x[c] - lv[c]); f[c] = lv[c] + short_arc(f[c] - lv[c]);
            de += fabsf_(x[c] - lv[c]); df += fabsf_(f[c] - lv[c]);
        }
        memcpy(lv, de <= df ? x : f, 12);
        L->n_slerp++;
    }
    return 1;
}
#pragma clang attribute pop

// The game's damping of hair and the like (0x3e5be0): weight on the old angle 0.7 - 10 x the change, at least 0.
static float damp_filter(float target, float old) {
    old = target + short_arc(old - target);
    float keep = 0.7f - fabsf_(target - old) * 10.0f;
    if (keep < 0) keep = 0;
    return keep * old + (1.0f - keep) * target;
}
// Targets -> drawn angles. Undamped bones (angle == target after the game's step) take the target. A damped bone is drawn
// half way between tick k and what the next logic step will give it. A bone the step left alone keeps its angle.
static void pose_finish(struct lim* L, u8* a, int nb, const float* k) {
    u8* bones = LP(a, L_BONES);
    for (int b = 0; b < nb; b++) {
        float *x = bval(bones, b, B_ANG), *t = bval(bones, b, B_TGT);
        if (L->eq[b]) { memcpy(x, t, 12); continue; }
        if (memcmp(x, &KANG(b, 0), 12) == 0) continue;
        for (int c = 0; c < 3; c++) {
            float next = damp_filter(KTGT(b, c) + 2.0f * short_arc(t[c] - KTGT(b, c)), KANG(b, c));
            x[c] = KANG(b, c) + 0.5f * short_arc(next - KANG(b, c));
        }
        L->n_damp++;
    }
}

// ---- stepping
static void call_step(struct lim* L, u8* a, int full) { L->in_step = 1; lim_step(a, full); L->in_step = 0; }

// The eased channel values (node +0x34) a full step will write: all nodes, or only the listed ones once flag bit 16 is set.
static u32 ease_copy(u8* a, int nb, float* o, int restore) {
    u8* pose = LP(a, L_POSE);
    u32 k = 0, max = (u32)nb * 9;
    if (!(LFL(a) & 0x10000)) {
        for (; k < max; k++) { float* v = (float*)(pose + (u64)k * N_SIZE + 0x34); if (restore) *v = o[k]; else o[k] = *v; }
        return k;
    }
    for (u8* n = LP(a, L_NODES); n && k < max; n = *(u8**)n, k++) { float* v = (float*)(n + 0x34); if (restore) *v = o[k]; else o[k] = *v; }
    return k;
}

// Our full step to k + 1/2. While the game blends into a new motion, every step moves the pose 1/n of the way and counts n
// down: ours goes 1/(2n). Count and channel values are given back, so blends start, run and end as at stock.
static void half_step(struct lim* L, int i, u8* a) {
    int nb = bone_count(a), n = LS16(a, L_BLEND);
    u8* pose = LP(a, L_POSE);
    const float* k = pose_save(L, i, a, nb);
    float* ease = 0;
    int blending = n > 0 && n < 0x4000 && (n > 1 || !(LFL(a) & 0x10000));
    if (k && pose && L->save_used + (u32)nb * 36 <= SAVE_BYTES) {
        ease = (float*)(L->save + L->save_used);         // scratch, only needed until the step is done
        ease_copy(a, nb, ease, 0);
        if (blending) { LS16(a, L_BLEND) = (s16)(n * 2); L->n_blend++; }     // never 1, so the step leaves flag bit 16 alone
    }
    call_step(L, a, 1);
    if (ease) {
        ease_copy(a, nb, ease, 1);
        if (blending) LS16(a, L_BLEND) = (s16)n;
    }
    if (!k) return;
    u8* bones = LP(a, L_BONES);
    if (bones != L->ps[i].bones) { L->ps[i].nb = 0; return; }
    for (int b = 0; b < nb; b++) L->eq[b] = memcmp(bval(bones, b, B_ANG), bval(bones, b, B_TGT), 12) == 0;
    if (!cfg_nonets && pose) {
        int sl = blending ? 0 : slerp_pose(L, a, nb);
        if (!sl && !blending) keyhold(L, a, nb, k);
        form_match(L, a, nb, k);
        if (!sl) sanity(L, i, a, nb, k);
    }
    pose_finish(L, a, nb, k);
}

// PC SHORTLOOP: a looping motion of at most one frame is only sampled at whole frames at stock.
static int short_loop(const u8* a) {
    if ((LFL(a) & 0x40) || *(const u64*)(a + L_SEQ) == 0) return 0;
    return LS16(a, L_LOOPS) != 1 && LI(a, L_LEN) <= 0x100;
}
// PC LOOPGUARD: the clock the stock logic step would sample at for clock c (Ch_SeqFrame's wrap arithmetic, read-only).
// kind: 0 unchanged, 1 wrapped, 2 clamped (play once), 3 no stock equivalent (hold the pose).
static s32 guard_clock(const u8* a, s32 c, int* kind) {
    s32 end = LI(a, L_END), len = LI(a, L_LEN); s16 loops = LS16(a, L_LOOPS);
    *kind = 1;
    if (c < 0) return 0;
    if (loops == 1) { s32 last = end & ~0xff; *kind = c > last ? 2 : 0; return c > last ? last : c; }
    if (c <= end) { *kind = 0; return c; }
    if (len <= 0) { if (loops == 0 && len == 0) return LI(a, L_START); *kind = 3; return c; }
    for (int k = 64; c > end && k > 0; k--) c -= len;
    if (c > end) *kind = 3;
    return c;
}

static void clock_only(struct lim* L, u8* a) {           // half a frame, no pose
    s32 old = game_half;
    game_half = 1; call_step(L, a, 0); game_half = old;
}
// Replaces Ch_UpdateAllActors' CALL of Ch_StepMotion (0x3ec1d7).
void lim_step_hook(u8* a, int full) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (!L) { lim_step(a, full); return; }
    int i = lim_slot(a);
    if (game_actors != L->debt_base) { memset(L->debt, 0, sizeof L->debt); L->debt_base = game_actors; }
    if (i >= 0 && L->debt[i]) {
        L->debt[i] = 0;
        if (L->debt_id[i] == *(u16*)a) { clock_only(L, a); L->pays++; }
    }
    if (game_half && short_loop(a)) {                    // whole stock step: no half step, no debt
        game_half = 0; lim_step(a, full); game_half = 1;
        L->stock++;
        if (full) rec_angles(L, i, a);
        return;
    }
    // PC PHASE: a logic step samples whole frames, as stock; realign one that would land half way.
    if (i >= 0 && game_half && (LI(a, L_CLOCK) & 0xff) == CLOCK_HALF && *(u16*)(a + L_RATE) == 0x100) { clock_only(L, a); L->realign++; }
    lim_step(a, full);
    if (full) rec_angles(L, i, a);
    if (i >= 0 && game_half) { L->debt[i] = 1; L->debt_id[i] = *(u16*)a; L->clk[i] = LI(a, L_CLOCK); }
}
// Ch_StepMotion's CALL of Ch_SeqFrame (0x3e6a78): the actor script runs once per tick.
void lim_seq_hook(u8* a) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (L && L->in_step) { L->gseq++; return; }
    lim_seq(a);
}
// Ch_NoSkelPass's CALLs of Ch_MotevDispatch (0x3eda5d, 0x3edafd): motion events only from the game's own steps.
void lim_motev_hook(u8* a) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (L && g.kind == K_DRAW && !cfg_nolimbs) { L->gmotev++; return; }
    lim_motev(a);
}

static void run_job(struct lim* L, u8* start, s32 span) { s32 mode = 0; lim_job(start, &mode, &span); L->batches++; }

static void walk_step(struct lim* L, int i, u8* a) {
    s32 c0 = LI(a, L_CLOCK), cs = c0;
    int kind = 0, keyed = !(LFL(a) & 0x40) && *(u64*)(a + L_SEQ) != 0;
    if (keyed) cs = guard_clock(a, c0, &kind);
    // PC LOOPEND: a half-frame sample in the last frame of a loop reads past the loop end: hold the pose, then extrapolate.
    if (keyed && kind <= 1 && (cs & 0xff) && LS16(a, L_LOOPS) != 1 && LI(a, L_LEN) > 0 && (cs >> 8) >= (LI(a, L_END) >> 8)) {
        call_step(L, a, 0);
        L->loopend++;
        int nb = bone_count(a);
        if (!cfg_nonets && pose_save(L, i, a, nb)) end_extrap(L, i, a, nb);
        return;
    }
    if (kind == 3) { call_step(L, a, 0); L->ghold++; return; }
    if (kind) LI(a, L_CLOCK) = cs;
    half_step(L, i, a);
    if (!kind) return;
    // PC ENDEXTRAP-ONCE: strides of a walk are play-once motions; their last pose must not stand still for a frame.
    if (kind == 2 && !cfg_nonets && L->ps[i].nb && c0 >= (LI(a, L_END) & ~0xff)) end_extrap(L, i, a, L->ps[i].nb);
    LI(a, L_CLOCK) = c0 + (LI(a, L_CLOCK) - cs);         // unwrapped + the half step: the next logic step wraps as stock
    if (kind == 2) L->clamp++; else L->wrap++;
}

// Draw-only pass: what Ch_UpdateAllActors does for the actors that owe a half step, then the skeleton jobs.
// peel != 0: no steps; only rebuild the skeletons the last logic pass built, with the held pose (PC PEEL-SKEL).
static void lim_walk(struct lim* L, int peel) {
    u8* base = game_actors; s32 n = game_actor_count;
    if (!base || n <= 0 || (!peel && base != L->debt_base)) return;
    if (n > A_MAX) n = A_MAX;
    lim_sync();
    L->hold_base = base; L->hold_n = n;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        if (!in_range(a)) continue;
        if (!act_parent(a)) L->held[i] = 2;              // a job touches every root actor of its batch
        else if (peel ? L->step_id[i] : L->debt[i]) L->held[i] = 1;
        if (L->held[i]) hold_copy(L, i, a, 0);
    }
    u8* cursor = base;
    s32 span = 0, bones = 0;
    for (int i = 0; i < n; i++) {
        u8* a = base + (u64)i * A_STRIDE;
        u16 id = *(u16*)a;
        int built = 0;
        span++;
        if (peel) {
            if (in_range(a) && L->step_id[i] == id && id && !(LFL(a) & L_STEPF)) { LFL(a) |= L_STEPF; built = 1; L->n_peel++; }
        } else if (in_range(a) && L->debt[i]) {
            if (L->debt_id[i] != id) L->debt[i] = 0;     // slot reused
            else if (short_loop(a)) {}                   // keeps the debt: whole steps from the next logic step on
            else if (LI(a, L_CLOCK) != L->clk[i]) {      // a new motion began after the logic step: it starts on a whole frame
                L->debt[i] = 0; L->phase++;
                if (!L->first_phase) { L->first_phase = 1; logf("limbs: first new motion after the logic step (id %#x)", id); }
            } else {
                L->debt[i] = 0;
                LFL(a) |= L_STEPF;
                walk_step(L, i, a);
                L->walked[i] = 1; L->stepped++; built = 1;
            }
        }
        if (built && !act_parent(a) && LP(a, L_HDR)) bones += *(u16*)(LP(a, L_HDR) + 10);
        if (bones >= JOB_BONES) { run_job(L, cursor, span); cursor = a + A_STRIDE; span = 0; bones = 0; }
    }
    if (bones) run_job(L, cursor, span);
}

// Replaces Sg_MainLoop's CALL of Ch_NoSkelPass (0x339e4b), which runs on every pass between update and draw.
void lim_noskel_hook(void) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (L && !cfg_nolimbs) {
        if (g.kind == K_DRAW && game_freeze == 0 && (L->live || L->peel_live)) {
            L->walks++;
            lim_walk(L, !L->live);
            if (L->stepped && !L->first) { L->first = 1; logf("limbs: first in-between walk (%u actors)", L->stepped); }
        } else if (g.kind == K_LOGIC && L->peel_live) {
            u8* base = game_actors; s32 n = game_actor_count;
            for (int i = 0; i < A_MAX; i++) {
                u8* a = base + (u64)i * A_STRIDE;
                L->step_id[i] = base && i < n && a[2] && (LFL(a) & L_STEPF) ? *(u16*)a : 0;
            }
        }
    }
    lim_noskel();
}

// ---- cloth and hair: no time step in the simulation, so a second run per tick swings them twice as fast. Held on every
// draw-only pass (30 Hz, as on FFX). Ch_DrawMain runs them inline (0x3f2ac8); the job version has no caller here.
static int cloth_skip(void) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (!L || cfg_nocloth || g.kind != K_DRAW) return 0;
    __atomic_fetch_add(&L->n_cloth, 1, __ATOMIC_RELAXED);
    return 1;
}
void cloth_attach_hook(u8* a, int z) { if (!cloth_skip()) cloth_attach(a, z); }
void cloth_sim_hook(u8* a) { if (!cloth_skip()) cloth_sim(a); }
void cloth_deform_hook(u8* a) { if (!cloth_skip()) cloth_deform(a); }
// TEXANIM-001: animated character textures step in the skeleton job.
void texanim_hook(int id, void* b, void* c) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (L && g.kind == K_DRAW && !cfg_notexanim) { L->n_tex++; return; }
    if (L) L->n_texrun++;
    texanim_step(id, b, c);
}

// ---- CHR-001: Ch_DrawMain lists a character's model only when the actor was stepped (Ch_NoSkelPass sets flag 0x1000 on
// the others), so actors without a half step would be drawn on every second frame wherever the list is emptied each pass.
// Models listed by the logic pass and missing after a draw-only pass are listed again, if an active actor still owns them.
void chr_add_hook(void* model) {
    struct lim* L = gp_magic == MAGIC ? g.lim : 0;
    if (L && g.kind != K_DRAW && L->chr_n < CHR_MAX) L->chr[L->chr_n++] = model;
    chr_add(model);
}
static void chr_post(void) {
    struct lim* L = g.lim;
    u8* hd = game_hd; u8* base = game_actors; s32 n = game_actor_count;
    if (!L || g.kind != K_DRAW || !L->chr_n || cfg_nochr || !hd || !base || n <= 0) return;
    if (n > A_MAX) n = A_MAX;
    for (u32 k = 0; k < L->chr_n; k++) {
        void* m = L->chr[k];
        s32 cnt = *(s32*)(hd + HD_MODELS), there = 0, owned = 0;
        void** arr = *(void***)(hd + HD_MODELS + 8);
        if (!m || !arr || cnt < 0 || cnt > 4096) continue;
        for (int i = 0; i < cnt && !there; i++) there = arr[i] == m;
        for (int i = 0; i < n && !there && !owned; i++) { u8* a = base + (u64)i * A_STRIDE; owned = a[2] && *(void**)(a + L_MODEL) == m; }
        if (there || !owned) continue;
        chr_add(m);
        L->n_chr++;
        if (!L->first_chr) { L->first_chr = 1; logf("models: first one listed again on a draw-only pass"); }
    }
}

// ---- PEEL: a dressphere change draws two models on top of each other; with half steps they come apart, so limbs run at
// the stock rate until the change's module (936..938, or whichever runs op 0x116) and the one right after it have left.
void* op116_hook(void* scr, void* pc) {
    struct lim* L = g.lim;
    if (L && !cfg_nopeel && L->peel != 1) { L->peel = 1; L->peel_id = magic_id(); L->peel_at = g.passes; logf("limbs: op 0x116, stock rate for the change (module %d)", L->peel_id); }
    return ((void* (*)(void*, void*))game_op116)(scr, pc);
}
static void peel_update(struct lim* L) {
    s32 m = magic_id();
    if (cfg_nopeel) { L->peel = 0; return; }
    if (L->peel != 1 && m >= 936 && m <= 938) {
        L->peel = 1; L->peel_id = m; L->peel_at = g.passes;
        logf("limbs: dressphere change (module %d), stock rate", m);
    }
    if (!L->peel) return;
    u64 age = g.passes - L->peel_at;
    if (L->peel == 1 && m != L->peel_id) { L->peel = 2; L->peel_at = g.passes; age = 0; }
    if (L->peel == 2 && m != -1) { L->peel = 3; L->peel_id = m; L->peel_at = g.passes; age = 0; }
    if ((L->peel == 3 && m != L->peel_id) || age > (L->peel == 2 ? 120 : 1800)) { L->peel = 0; logf("limbs: change over, 60 Hz limbs again"); }
}

static void lim_pre(int kind) {
    struct lim* L = g.lim;
    if (!L) return;
    hold_restore(L);
    if (kind != K_DRAW) { L->tick++; L->chr_n = 0; }
    peel_update(L);
    int paced = kind == K_LOGIC || kind == K_DRAW;
    L->live = !cfg_nolimbs && paced && !L->peel;
    L->peel_live = !cfg_nolimbs && paced && L->peel;
    game_half = L->live;
    memset(L->walked, 0, sizeof L->walked);
}
#pragma clang section text=""
COLD_BEGIN
static void lim_init(void) {
    struct lim* L = (struct lim*)malloc(sizeof(struct lim));
    if (!L) { logf("limbs: NO MEMORY"); return; }
    memset(L, 0, sizeof *L);
    L->save = (u8*)malloc(SAVE_BYTES);
    L->slerp_ok = (u8)slerp_selftest(L);
    int op = 0;
    if (game_op116_slot == (u64)game_op116) { game_op116_slot = (u64)op116_hook; op = 1; }
    logf("limb smoothing: %s (state %u bytes, bone store %s), half switch was %d; pose fixes %s, slerp %s (signs %d %d %d); cloth hold %s; "
         "texture fix %s; op 0x116 %d", cfg_nolimbs ? "off (patch option)" : "on", (u32)sizeof *L, L->save ? "on" : "NO MEMORY", game_half,
         cfg_nonets ? "off" : "on", L->slerp_ok ? "on" : "OFF (no sign fit)", (int)L->sgn[0], (int)L->sgn[1], (int)L->sgn[2],
         cfg_nocloth ? "off" : "on", cfg_notexanim ? "off" : "on", op);
    __asm__ volatile("" ::: "memory");
    g.lim = L;
}
static void lim_report(void) {
    struct lim* L = g.lim;
    if (!L) return;
    if (L->walks || L->stock || L->n_cloth || L->n_tex)
        logf("1s limb: walks %u stepped %u jobs %u pays %u stock %u gated(seq %u motev %u) guard(wrap %u clamp %u hold %u end %u) phase %u "
             "realign %u peel %u overflow %u", L->walks, L->stepped, L->batches, L->pays, L->stock, L->gseq, L->gmotev, L->wrap, L->clamp,
             L->ghold, L->loopend, L->phase, L->realign, L->n_peel, L->overflow);
    if (L->n_chr || L->n_slerp || L->n_key || L->n_form || L->n_sanity || L->n_endx || L->n_damp || L->n_blend || L->n_cloth || L->n_tex)
        logf("1s pose: slerp %u keyhold %u form %u sanity %u endextrap %u damped %u blend %u | cloth held %u | texanim skip %u run %u | models %u re-listed %u",
             L->n_slerp, L->n_key, L->n_form, L->n_sanity, L->n_endx, L->n_damp, L->n_blend, L->n_cloth, L->n_tex, L->n_texrun, L->chr_n, L->n_chr);
    L->walks = L->stepped = L->batches = L->pays = L->stock = L->gseq = L->gmotev = L->wrap = L->clamp = L->ghold = L->loopend = 0;
    L->phase = L->realign = L->n_peel = L->overflow = 0;
    L->n_slerp = L->n_key = L->n_form = L->n_sanity = L->n_endx = L->n_damp = L->n_blend = L->n_cloth = L->n_tex = L->n_texrun = L->n_chr = 0;
}
COLD_END

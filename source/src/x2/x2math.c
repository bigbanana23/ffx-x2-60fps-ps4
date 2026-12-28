// Matrix interpolation (PC x2_smooth_common.cpp, as in src/ffx60.c). Row-vector 4x4, translation in row 3. All uses are
// at t = 0.5, where nlerp equals slerp, so no trigonometry is needed.
#define CUT_DIST 500.0f                  // PC SMOOTH_CUT_DIST: a longer step in one tick is a cut
static float fabsf_(float x) { return x < 0 ? -x : x; }
static float sqrtf_(float x) { float r; __asm__("vsqrtss %1, %1, %0" : "=x"(r) : "x"(x)); return r; }
static int finite_(float x) { return x == x && x - x == 0.0f; }
static float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static int is_affine(const float* m) {
    for (int i = 0; i < 16; i++) if (!finite_(m[i])) return 0;
    return fabsf_(m[3]) < 1e-4f && fabsf_(m[7]) < 1e-4f && fabsf_(m[11]) < 1e-4f && fabsf_(m[15] - 1.0f) < 1e-4f;
}
static float det3(const float* m) {
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
}
static int affine_inverse(const float* m, float* out) {
    if (!is_affine(m)) return 0;
    float d = det3(m);
    if (!(fabsf_(d) > 1e-12f)) return 0;
    float id = 1.0f / d, o[16];
    o[0] = (m[5] * m[10] - m[6] * m[9]) * id;  o[1] = (m[2] * m[9] - m[1] * m[10]) * id; o[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    o[4] = (m[6] * m[8] - m[4] * m[10]) * id;  o[5] = (m[0] * m[10] - m[2] * m[8]) * id; o[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    o[8] = (m[4] * m[9] - m[5] * m[8]) * id;   o[9] = (m[1] * m[8] - m[0] * m[9]) * id;  o[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    o[3] = o[7] = o[11] = 0.0f; o[15] = 1.0f;
    for (int c = 0; c < 3; c++) o[12 + c] = -(m[12] * o[c] + m[13] * o[4 + c] + m[14] * o[8 + c]);
    for (int i = 0; i < 16; i++) if (!finite_(o[i])) return 0;
    memcpy(out, o, 64);
    return 1;
}
static void mat_mul(const float* a, const float* b, float* out) {    // out = a . b, out may not alias
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            out[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + a[r * 4 + 3] * b[12 + c];
}
static void mat_to_quat(const float* R, float* q) {
    float tr = R[0] + R[4] + R[8];
    if (tr > 0.0f) {
        float s = sqrtf_(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * s; q[0] = (R[7] - R[5]) / s; q[1] = (R[2] - R[6]) / s; q[2] = (R[3] - R[1]) / s;
    } else if (R[0] > R[4] && R[0] > R[8]) {
        float s = sqrtf_(1.0f + R[0] - R[4] - R[8]) * 2.0f;
        q[3] = (R[7] - R[5]) / s; q[0] = 0.25f * s; q[1] = (R[1] + R[3]) / s; q[2] = (R[2] + R[6]) / s;
    } else if (R[4] > R[8]) {
        float s = sqrtf_(1.0f + R[4] - R[0] - R[8]) * 2.0f;
        q[3] = (R[2] - R[6]) / s; q[0] = (R[1] + R[3]) / s; q[1] = 0.25f * s; q[2] = (R[5] + R[7]) / s;
    } else {
        float s = sqrtf_(1.0f + R[8] - R[0] - R[4]) * 2.0f;
        q[3] = (R[3] - R[1]) / s; q[0] = (R[2] + R[6]) / s; q[1] = (R[5] + R[7]) / s; q[2] = 0.25f * s;
    }
    float n = sqrtf_(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) q[i] /= n;
}
static void quat_to_mat(const float* q, float* R) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    R[0] = 1 - 2 * (y * y + z * z); R[1] = 2 * (x * y - z * w);     R[2] = 2 * (x * z + y * w);
    R[3] = 2 * (x * y + z * w);     R[4] = 1 - 2 * (x * x + z * z); R[5] = 2 * (y * z - x * w);
    R[6] = 2 * (x * z - y * w);     R[7] = 2 * (y * z + x * w);     R[8] = 1 - 2 * (x * x + y * y);
}
// Row-normalised rotation of a 4x4 (a mirrored basis is flipped to a proper rotation) as a quaternion.
static int basis_quat(const float* m, float* q, float* len, int* mirrored) {
    float R[9];
    for (int r = 0; r < 3; r++) {
        len[r] = sqrtf_(dot3(m + r * 4, m + r * 4));
        if (!(len[r] > 1e-6f)) return 0;
        for (int c = 0; c < 3; c++) R[r * 3 + c] = m[r * 4 + c] / len[r];
    }
    *mirrored = det3(m) < 0.0f;
    if (*mirrored) for (int c = 0; c < 3; c++) R[6 + c] = -R[6 + c];
    mat_to_quat(R, q);
    return 1;
}
// Half way between a and b: translation, rotation, row lengths. 0 (out untouched) on a cut: step > CUT_DIST, turn > 60
// degrees, handedness change, or not affine.
static int interp_half(const float* a, const float* b, float* out) {
    if (!is_affine(a) || !is_affine(b)) return 0;
    float d[3] = { b[12] - a[12], b[13] - a[13], b[14] - a[14] };
    if (dot3(d, d) > CUT_DIST * CUT_DIST) return 0;
    float o[16];
    if (memcmp(a, b, 48) == 0) {
        memcpy(o, b, 64);
    } else {
        float qa[4], qb[4], la[3], lb[3], q[4], R[9], n = 0.0f; int ma, mb;
        if (!basis_quat(a, qa, la, &ma) || !basis_quat(b, qb, lb, &mb) || ma != mb) return 0;
        float c = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
        if (c < 0.0f) { c = -c; for (int i = 0; i < 4; i++) qb[i] = -qb[i]; }
        if (c < 0.8660254f) return 0;
        for (int i = 0; i < 4; i++) { q[i] = 0.5f * (qa[i] + qb[i]); n += q[i] * q[i]; }
        n = sqrtf_(n);
        if (!(n > 1e-6f)) return 0;
        for (int i = 0; i < 4; i++) q[i] /= n;
        quat_to_mat(q, R);
        if (ma) for (int k = 0; k < 3; k++) R[6 + k] = -R[6 + k];
        for (int r = 0; r < 3; r++) {
            float l = 0.5f * (la[r] + lb[r]);
            for (int k = 0; k < 3; k++) o[r * 4 + k] = R[r * 3 + k] * l;
            o[r * 4 + 3] = b[r * 4 + 3];
        }
        o[15] = b[15];
    }
    for (int k = 0; k < 3; k++) o[12 + k] = a[12 + k] + 0.5f * d[k];
    for (int i = 0; i < 16; i++) if (!finite_(o[i])) return 0;
    memcpy(out, o, 64);
    return 1;
}
static int interp_view_half(const float* a, const float* b, float* out) {
    float ia[16], ib[16], io[16];
    return affine_inverse(a, ia) && affine_inverse(b, ib) && interp_half(ia, ib, io) && affine_inverse(io, out);
}

// Feature HOLD (test15): single spots of the main program that move something on in drawing code, so at 60 fps twice per tick.
// Found by the static search (M10c, analysis/x2/PLAN_X2.md). Each write goes through a stub that leaves it out on draw-only passes.
//   X2-COUNT  countdown number over a character: colour pulse (0x31cd35)        X2-RAIN   rain drops (job 0x56e820)
//   X2-SPIN   128 turning battle sprites (0x36ce8e)                             X2-SHEET  map distortion sheet clocks (0x4f37fc)
//   X2-CAMH   camera height offset * 0.9 (0x3edb51)                             X2-DELAY  start delay of map particle programs (0x532077)
//   X2-DOTS   dots of effect-script op 0x109 (job 0x56db60)                     X2-SHAT   battle-start shatter angles
//   X2-SCROLL battle window text too wide: waits and slides (0x472f47)          X2-WIND   pppEiWfacc: wind push (0x58df7b)
//   X2-FILTER pppDrawFilter: texture scroll (0x57f597, 0x57f5ae)                X2-FLARE  lens flare picture animation (4 ops)
//   X2-FILT   MegaBirth particles near the cut-off plane: stored brightness dimmed on ticks only (0x57cc7c, 0x575cc7)
//   X2-BLUR   MotionBlur: weight of the last picture -> its square root, two passes then keep as much as one tick did
//   X2-SHEETPIC sheet effect: its two pictures are exchanged back after a draw-only pass
//   X2-ZOOM   zoom blur: a draw-only pass does not store its picture
//   X2-BLUR2  picture blur is asked for anew for every picture; code that runs on ticks only asks too rarely: a tick's request stays for the next pass
// hold_now (free zero bytes behind the runtime's pointer) is set at the start of a pass and stays until the next one: some of this
// runs in drawing jobs that may finish after the pass.
#pragma clang section text=".cave2" rodata=".cave2.ro"
CFG u8 cfg_nohold2 = 0;                              // "small speed fixes off"
extern volatile u32 hold_now;
void blur_set(void* o, float w);                     // 0x1b7ea0
int  sheet_draw(void** o);                           // 0x19b830
int  blur_draw(u8* o);                               // 0x19c770: draws when byte +0x58 is set, then clears it

__attribute__((noinline, minsize)) void hold_pre(int kind) {
    hold_now = kind == K_DRAW && !cfg_nofix && !cfg_nohold2;
    if (kind != K_DRAW && g.cam) {                   // a tick starts: the last tick's map camera values become the previous ones
        struct cam* c = g.cam;
        c->map.prev[0] = c->map.v[0]; c->map.prev[1] = c->map.v[1]; c->map.prev_ok = c->map.last; c->map.last = 0;
    } else if (hold_now && g.cam && !cfg_nocam && g.cam->map.last) {
        cam_set_fov(&g.cam->map.v[0]); cam_set_aspect(&g.cam->map.v[1]);      // the renderer widens its projection in place on every pass (y * 4/3): needs a fresh one
    }
}

void blur_hook(void* o, float w) {
    if (gp_magic == MAGIC && g.kind != K_STOCK && !cfg_nofix && !cfg_nohold2 && w > 0) __asm__("vsqrtss %0, %0, %0" : "+x"(w));
    blur_set(o, w);
}
int blur2_hook(u8* o) {
    u8 want = o[0x58];
    int r = blur_draw(o);
    if (want && gp_magic == MAGIC && g.kind == K_LOGIC && !cfg_nofix && !cfg_nohold2) o[0x58] = 1;
    return r;
}
// X2-MAPCAM: the map camera (0x509110) sets field of view and aspect after the event camera's finalize, on ticks only. A draw-only pass kept
// the event camera's values, or, where that one sets nothing (genk0200, genk1300, mtgz0300), the projection of the tick, which the renderer had
// already widened and widened again: picture stretched on every other frame. Now the tick's last values are set again (hold_pre), and a zoom goes half way on the logic pass like the view (not over a cut).
static int mapcam_on(void) { return gp_magic == MAGIC && g.cam && !cfg_nofix && !cfg_nohold2 && !cfg_nocam && g.kind != K_STOCK; }
static void mapcam_set(int i, float* p, void (*set)(float*)) {
    float v = *p, w = v;
    if (gp_magic == MAGIC && g.cam) trcam("map", i, v);
    if (mapcam_on()) {
        struct cam* c = g.cam;
        c->map.v[i] = v; c->map.last = 1;
        if (g.kind == K_LOGIC && c->map.prev_ok && c->h[0].valid && c->h[0].tag == 3) {
            const float* a = c->h[0].prev; float ia[16], ib[16], q = c->map.prev[i], m = fabsf_(q) > fabsf_(v) ? fabsf_(q) : fabsf_(v);
            if (q != v && fabsf_(q - v) <= 0.25f * m && affine_inverse(a, ia) && affine_inverse(game_view, ib)) {
                float d[3] = { ia[12] - ib[12], ia[13] - ib[13], ia[14] - ib[14] };
                float la = dot3(ia + 8, ia + 8), lb = dot3(ib + 8, ib + 8), dt = dot3(ia + 8, ib + 8);
                if (dot3(d, d) <= CUT_DIST * CUT_DIST && dt >= 0.9396926f * sqrtf_(la * lb)) w = 0.5f * (q + v);
            }
        }
    }
    set(&w);
}
void map_fov_hook(float* v) { mapcam_set(0, v, cam_set_fov); }
void map_aspect_hook(float* v) { mapcam_set(1, v, cam_set_aspect); }
void fin_fov_hook(float* v) {
    if (gp_magic == MAGIC && g.cam) trcam("finfov", 0, *v);
    if (mapcam_on() && g.kind == K_DRAW && g.cam->map.last) { cam_set_fov(&g.cam->map.v[0]); return; }
    if (mapcam_on() && g.kind != K_DRAW) g.cam->map.last = 0;      // the event camera wrote after the map: its values count
    cam_fov_hook(v);
}
void fin_aspect_hook(float* v) {
    if (gp_magic == MAGIC && g.cam) trcam("finasp", 1, *v);
    if (mapcam_on() && g.kind == K_DRAW && g.cam->map.last) { cam_set_aspect(&g.cam->map.v[1]); return; }
    cam_aspect_hook(v);
}
int sheet_hook(void** o) {
    void* a = o[0];
    int r = sheet_draw(o);
    if (hold_now && o[0] != a) { o[1] = o[0]; o[0] = a; }
    return r;
}
#pragma clang section text="" rodata=""

#ifndef X2_HOSTTEST
__asm__(
    ".section .cave2,\"ax\",@progbits\n"
    ".macro HB name\n.globl \\name\n\\name:\n  cmpl $0, hold_now(%rip)\n.endm\n"
    "HB hb_vadd\n  jne 1f\n  jmp vec_add\n1: ret\n"                                                  // call vec_add(to, a, b): rain, shatter
    "HB hb_count\n  jne 1f\n  vmovss %xmm0, 0x1820(%r13)\n1: ret\n"
    "HB hb_spin\n  jne 1f\n  vmovss %xmm0, 0x14(%r15,%r12)\n1: ret\n"
    "HB hb_sheet\n  jne sheet_skip\n  vxorps %xmm0, %xmm0, %xmm0\n  vcvtss2sd 0x6acc8(%r12), %xmm0, %xmm1\n  jmp sheet_go\n"
    "HB hb_camh\n  jne 1f\n  vmulss camh_k(%rip), %xmm0, %xmm0\n1: ret\n"
    // js / jg follow: held = "still waiting" (greater than 0), nothing counted, nothing started
    "HB hb_delay\n  jne 1f\n  lea -1(%rax), %ecx\n  mov %ecx, (%r15)\n  test %eax, %eax\n  ret\n1: or $1, %eax\n  ret\n"
    "HB hb_dot0\n  lea 1(%rax), %edx\n  jne 1f\n  mov %dx, (%rsi)\n1: ret\n"
    "HB hb_dot1\n  vmovss -0xc(%rsi), %xmm3\n  je 1f\n  vxorps %xmm3, %xmm3, %xmm3\n1: ret\n"
    "HB hb_dot2\n  vmovss -8(%rsi), %xmm4\n  je 1f\n  vxorps %xmm4, %xmm4, %xmm4\n1: ret\n"
    ".globl hb_dot3\nhb_dot3:\n  pushfq\n  cmpl $0, hold_now(%rip)\n  vmovss -4(%rsi), %xmm4\n  je 1f\n  vxorps %xmm4, %xmm4, %xmm4\n1: popfq\n  ret\n"   // a cmp before, its jl after
    "HB hb_scroll\n  jne 1f\n  inc %edx\n1: movzwl %dx, %esi\n  ret\n"
    "HB hb_wind\n  vmovss 0x10(%r12), %xmm0\n  je 1f\n  vxorps %xmm0, %xmm0, %xmm0\n1: ret\n"        // reach 0: outside the wind
    "HB hb_filt0\n  mov 0x1c(%r14), %ebx\n  je 1f\n  xor %ebx, %ebx\n1: lea (%rsi,%rbx), %ecx\n  ret\n"
    "HB hb_filt1\n  jne 1f\n  add 0x20(%r14), %ecx\n  mov %ecx, 0xc8(%r12,%rax)\n1: ret\n"
    "HB hb_flare\n  jne 1f\n  add $0x200, %eax\n1: ret\n"
    "HB hb_mb0\n  jne 1f\n  vmovss %xmm0, 0x94(%r15)\n1: ret\n"
    "HB hb_mb1\n  jne 1f\n  vmovss %xmm0, 0x54(%r15)\n1: ret\n"
    "HB hb_zoom\n  jne 1f\n  jmp pic_copy\n1: xor %eax, %eax\n  ret\n"
    ".text\n");
#endif

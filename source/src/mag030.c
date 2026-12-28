// 5c, MAG-030 (prepared 2026-12-18, not yet tested on hardware): battle OPP effect units step once per tick.
//
// Included in ffx60.c only when built with `tools/build.py --mag030` (defines FFX60_MAG030).
// The OPP effect walk 0x2f5390 (PC OppMain_EffectWalk 0x80BD50) runs once per pass and calls a handler per unit
// record from the table 0xa42110 (20 slots, filled by relocations at load; PC 0xC48E78): handler(scratch, ctx),
// record = [scratch+0x220] (stride 0x120 on PS4, PC 0x100). Handlers for op 1 (keyframes, 0x309910), op 9 (particle
// sub-units, buffer [rec+0xa8]: header 0x20, u16 count at +0, 0x50 per entry; 0x30b360), op 10 (texture scroll,
// 0x309cc0) and op 17 (trail ring, buffer [rec+0xc0]: u16 count at +4, entries from +0x10, 0x20 each; 0x30a300)
// advance their state on every call. build.py points those 4 slots at the wrappers below: on draw-only passes the
// handler runs (it draws), then the record and the op's buffer are put back, unless the unit ended during the call
// (+0xb0 bit 0x8000 newly set) or changed op (+0xbb). Off with "speed fixes off" or "OPP effect fix off".
#pragma clang section text=".cave2"

__attribute__((section(".cfg"), used)) const volatile u8 cfg_nom30 = 0;    // "OPP effect fix off" option

#define M30_REC 0x120
#define M30_BUF 0x80000                      // 512 KB: Grenade smoke (op 9) needs more than 16 KB (was 0x4000)
struct m30 { u8 rec[M30_REC]; u8 buf[M30_BUF]; u32 n_calls, n_restored, n_ended, n_big, max_len; };

void m30_op1_fn(u8* s, void* c);                     // 0x309910
void m30_op9_fn(u8* s, void* c);                     // 0x30b360
void m30_op10_fn(u8* s, void* c);                    // 0x309cc0
void m30_op17_fn(u8* s, void* c);                    // 0x30a300

static struct m30* m30_get(void) {
    if (!g.m30) { g.m30 = malloc(sizeof(struct m30)); if (g.m30) memset(g.m30, 0, sizeof(struct m30)); }
    return (struct m30*)g.m30;
}

static void m30_call(int op, void (*fn)(u8*, void*), u8* s, void* c) {
    struct m30* m = (cfg_nofix || cfg_nom30 || g.kind != K_DRAW) ? 0 : m30_get();
    u8* rec = s ? *(u8**)(s + 0x220) : 0;
    if (!m || !rec) { fn(s, c); return; }
    m->n_calls++;
    u8* buf = 0; u32 len = 0;
    if (op == 9 && (buf = *(u8**)(rec + 0xa8))) len = 0x20 + (u32)*(u16*)buf * 0x50;
    if (op == 17 && (buf = *(u8**)(rec + 0xc0))) len = 0x10 + (u32)*(u16*)(buf + 4) * 0x20;
    if (len > m->max_len) m->max_len = len;
    if (len > M30_BUF) { m->n_big++; buf = 0; }
    memcpy(m->rec, rec, M30_REC);
    if (buf) memcpy(m->buf, buf, len);
    fn(s, c);
    u16 f0 = *(u16*)(m->rec + 0xb0), f1 = *(volatile u16*)(rec + 0xb0);
    if (((f1 & 0x8000) && !(f0 & 0x8000)) || rec[0xbb] != m->rec[0xbb]) { m->n_ended++; return; }
    memcpy(rec, m->rec, M30_REC);
    if (buf) memcpy(buf, m->buf, len);
    m->n_restored++;
}

void m30_op1(u8* s, void* c)  { m30_call(1, m30_op1_fn, s, c); }
void m30_op9(u8* s, void* c)  { m30_call(9, m30_op9_fn, s, c); }
void m30_op10(u8* s, void* c) { m30_call(10, m30_op10_fn, s, c); }
void m30_op17(u8* s, void* c) { m30_call(17, m30_op17_fn, s, c); }

static void m30_report(void) {
    struct m30* m = (struct m30*)g.m30;
    if (!m || !m->n_calls) return;
    logf("1s mag030: draw-only OPP calls %u restored %u ended %u big %u max buf %u", m->n_calls, m->n_restored, m->n_ended, m->n_big, m->max_len);
    m->n_calls = m->n_restored = m->n_ended = m->n_big = m->max_len = 0;
}

#pragma clang section text=""

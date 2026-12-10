#pragma GCC optimize ("-fwrapv", "-fno-strict-aliasing")
#include <nds.h>
#include <string.h>
#include "rr.h"

void gte_cmd(R3K *c, uint32_t op);
void F_800901C0(R3K *c);
void F_80090290(R3K *c);

#define SW(o) (*(int32_t *)(S + (o)))
#define SH(o) (*(int16_t *)(S + (o)))
#define SHU(o) (*(uint16_t *)(S + (o)))
#define PW(o) (*(int32_t *)(P + (o)))
#define PH(o) (*(int16_t *)(P + (o)))
#define PHU(o) (*(uint16_t *)(P + (o)))
#define S16(v) ((int32_t)(int16_t)(v))

static inline int32_t gword(uint32_t a) { return *(int32_t *)rr_ptr(a); }

#ifndef TS_NWRAM
#define TS_NWRAM 1
#endif
#if TS_NWRAM
#define TS_PIN RR_PIN
#else
#define TS_PIN
#endif
static int32_t call1(R3K *c, void (*f)(R3K *), int32_t a0)
{
    c->r[4] = (uint32_t)a0;
    f(c);
    return (int32_t)c->r[2];
}

TS_PIN static void seg_turn(R3K *c, uint8_t *S)
{
    uint32_t *d = c->gte_d;
    SW(56) = 0;
    for (;;) {
        int32_t i = SW(8);
        int32_t n = gword(0x800ABCB4);
        int32_t r = (S16(SH(336 + 2 * i)) + 1) % n;
        SW(52) = r;
        int32_t k = SH(336 + 2 * i);
        uint32_t T = (uint32_t)gword(0x800ABC8C);
        const uint8_t *A = rr_ptr(T + (uint32_t)(k * 60));
        SW(120) = *(const int32_t *)(A + 8);
        SW(128) = *(const int32_t *)(A + 12);
        const uint8_t *B = rr_ptr(T + (uint32_t)(r * 60));
        uint32_t a0 = SHU(128);
        uint32_t v1 = (uint32_t)*(const uint16_t *)(B + 8) - SHU(120);
        SH(112) = (int16_t)v1; SH(116) = (int16_t)v1;
        uint32_t v0 = (uint32_t)*(const uint16_t *)(B + 12) - a0;
        SH(114) = (int16_t)v0; SH(118) = (int16_t)v0;
        i = SW(8);
        uint32_t a0b = SHU(120);
        int32_t s = SW(272 + 16 * i) + SW(272 + 16 * (i + 1));
        s = (s + (int32_t)((uint32_t)s >> 31)) >> 1;
        SH(100) = (int16_t)((uint32_t)s - a0b);
        i = SW(8);
        s = SW(280 + 16 * i) + SW(280 + 16 * (i + 1));
        s = (s + (int32_t)((uint32_t)s >> 31)) >> 1;
        SH(102) = (int16_t)((uint32_t)s - SHU(128));
        SH(112) = (int16_t)(SHU(112) + *(const uint16_t *)(B + 0));
        SH(114) = (int16_t)(SHU(114) + *(const uint16_t *)(B + 2));
        SH(116) = (int16_t)(SHU(116) + *(const uint16_t *)(B + 4));
        uint32_t t4 = (uint32_t)SW(100);
        SH(118) = (int16_t)(SHU(118) + *(const uint16_t *)(B + 6));
        SH(104) = (int16_t)*(const uint16_t *)(A + 0);
        SH(106) = (int16_t)*(const uint16_t *)(A + 2);
        uint32_t t2 = (uint32_t)SW(104);
        SH(108) = (int16_t)*(const uint16_t *)(A + 4);
        SH(110) = (int16_t)*(const uint16_t *)(A + 6);
        uint32_t t3 = (uint32_t)SW(108);
        d[12] = t2; d[14] = t4; d[13] = t3;
        gte_cmd(c, 0x1400006);
        SW(60) = (int32_t)d[24];
        t2 = (uint32_t)SW(116); t3 = (uint32_t)SW(112); t4 = (uint32_t)SW(100);
        d[12] = t2; d[14] = t4; d[13] = t3;
        gte_cmd(c, 0x1400006);
        SW(64) = (int32_t)d[24];
        if (SW(60) >= 0 && SW(64) >= 0) return;
        int32_t w = SW(56) + 1;
        i = SW(8);
        SW(56) = w;
        n = gword(0x800ABCB4);
        int32_t a1 = SH(336 + 2 * i) + n;
        int32_t e = (w & 1) ? a1 + w : a1 - w;
        SH(336 + 2 * i) = (int16_t)(e % n);
    }
}

TS_PIN static void trackseg(R3K *c)
{
    uint8_t *S = rr_scratch + 0x80;
    uint8_t *P = rr_ptr(c->r[4]);
    uint32_t *d = c->gte_d, *k = c->gte_c;
    uint32_t sp = c->r[29];
    c->r[29] = sp - 40;

    int32_t v0 = PW(16), v1 = PW(24);
    PW(496) = 0;
    PW(32) = v0 >> 2;
    PW(40) = v1 >> 2;
    memcpy(S + 0x110, P + 136, 16);
    memcpy(S + 0x120, P + 152, 16);
    memcpy(S + 0x130, P + 168, 16);
    memcpy(S + 0x140, P + 184, 16);
    SH(192) = 0; SH(186) = 0; SH(200) = 0; SH(198) = 0; SH(196) = 0; SH(230) = 0;
    SH(228) = 0; SH(226) = 0; SH(222) = 0; SH(220) = 0; SH(218) = 0;
    memcpy(S + 0x100, P + 32, 16);
    int32_t a0 = PW(240), n = gword(0x800ABCB4);
    int32_t rem = (a0 - 2 + n) % n;
    SW(20) = a0;
    int32_t h268 = PH(268);
    SW(8) = 0;
    SW(48) = h268;
    SW(32) = rem;
    for (;;) {
        int32_t i = SW(8);
        SW(272 + 16 * i) = SW(256) + (SW(272 + 16 * i) >> 2);
        i = SW(8);
        SW(280 + 16 * i) = SW(264) + (SW(280 + 16 * i) >> 2);
        i = SW(8);
        SW(272 + 16 * (i + 1)) = SW(256) + (SW(272 + 16 * (i + 1)) >> 2);
        i = SW(8);
        SW(280 + 16 * (i + 1)) = SW(264) + (SW(280 + 16 * (i + 1)) >> 2);
        i = SW(8);
        SH(336 + 2 * i) = (int16_t)PHU(248 + 2 * i);
        seg_turn(c, S);
        i = SW(8);
        int32_t kk = SH(336 + 2 * i);
        uint32_t T = (uint32_t)gword(0x800ABC8C);
        memcpy(S + 384 + 52 * i, rr_ptr(T + (uint32_t)(kk * 60) + 8), 52);
        i = SW(8);
        n = gword(0x800ABCB4);
        int32_t r2 = (SH(336 + 2 * i) + 1) % n;
        T = (uint32_t)gword(0x800ABC8C);
        memcpy(S + 384 + 52 * (i + 1), rr_ptr(T + (uint32_t)(r2 * 60) + 8), 52);
        i = SW(8);
        uint16_t sv = SHU(336 + 2 * i);
        PH(248 + 2 * i) = (int16_t)sv;
        PH(248 + 2 * (i + 1)) = (int16_t)sv;
        SW(8) = SW(8) + 2;
        if (!(SW(8) < 3)) break;
    }
    SW(8) = 0;
    for (;;) {
        int32_t j = SW(8);
        uint32_t t0;
        SW(12) = j;
        if (SHU(336) == SHU(340) && j >= 2) { t0 = 0; goto inner; }
        {
            j = SW(12);
            SH(372) = (int16_t)SHU(410 + 52 * j);
            j = SW(12);
            SH(374) = (int16_t)SHU(408 + 52 * j);
            SH(36) = (int16_t)call1(c, F_800901C0, SH(372));
            SH(38) = (int16_t)call1(c, F_80090290, SH(372));
            SH(40) = (int16_t)call1(c, F_800901C0, SH(374));
            SH(42) = (int16_t)call1(c, F_80090290, SH(374));
            if (SHU(372) != SHU(374)) {
                j = SW(12);
                SW(56) = 1;
                uint16_t a = SHU(404 + 52 * j);
                SH(354) = (int16_t)a; SH(372) = (int16_t)a;
                SH(352) = (int16_t)(SHU(394 + 52 * j) + 1024);
            } else {
                j = SW(12);
                SW(56) = 0;
                int32_t t1 = SH(404 + 52 * j) * S16(SHU(38));
                SH(354) = (int16_t)(t1 >> 12); SH(372) = (int16_t)(t1 >> 12);
                int32_t sn = S16(SHU(36));
                j = SW(12);
                SH(352) = (int16_t)(SHU(406 + 52 * j) + 1024);
                t1 = sn * SH(404 + 52 * j);
                SH(374) = (int16_t)(t1 >> 12);
            }
            int32_t a352 = SH(352);
            int32_t cs = call1(c, F_80090290, a352);
            SH(194) = (int16_t)cs; SH(184) = (int16_t)cs;
            int32_t sn = call1(c, F_800901C0, SH(352));
            SH(188) = (int16_t)sn; SH(190) = (int16_t)-sn;
            k[0] = (uint32_t)SW(184); k[1] = (uint32_t)SW(188);
            k[2] = (uint32_t)SW(192); k[3] = (uint32_t)SW(196); k[4] = (uint32_t)SW(200);
            j = SW(12);
            SH(364) = (int16_t)(SHU(392 + 52 * (j + 1)) - SHU(392 + 52 * j));
            SH(360) = (int16_t)(SHU(398 + 52 * (j + 1)) - SHU(398 + 52 * j));
            SH(356) = (int16_t)(SHU(402 + 52 * (j + 1)) - SHU(402 + 52 * j));
            SH(358) = (int16_t)(SHU(400 + 52 * (j + 1)) - SHU(400 + 52 * j));
            t0 = 0;
        }
inner:
        for (;;) {
            int32_t p = SW(8) + (int32_t)t0;
            j = SW(12);
            SH(248) = (int16_t)(SHU(272 + 16 * p) - SHU(384 + 52 * j));
            p = SW(8) + (int32_t)t0;
            j = SW(12);
            SH(252) = (int16_t)(SHU(280 + 16 * p) - SHU(388 + 52 * j));
            d[0] = (uint32_t)SW(248); d[1] = (uint32_t)SW(252);
            gte_cmd(c, 0x486012);
            int32_t a372 = SH(372), a374 = SH(374);
            SW(52) = 0;
            SH(366) = 0;
            SW(64) = a374;
            SW(60) = a372;
            SW(20) = (int32_t)d[9]; SW(24) = (int32_t)d[10]; SW(28) = (int32_t)d[11];
            if (SW(56) == 1) {
                int32_t q1 = (SW(24) * S16(SHU(36))) / S16(SHU(38));
                int32_t q2 = (SW(24) * S16(SHU(40))) / S16(SHU(42));
                int32_t x = SW(20) - q1;
                int32_t a2 = x * S16(SHU(354));
                SW(20) = x;
                SW(64) = q1;
                int32_t y = SW(60) - q1;
                int32_t z = y + q2;
                int32_t q3 = a2 / z;
                SW(60) = y;
                SW(60) = z;
                SW(20) = q3;
            } else {
                int32_t q = (SW(64) * SW(20)) / S16(SHU(354));
                SW(24) = SW(24) - q;
            }
            int32_t q = (int32_t)((uint32_t)SW(20) << 10) / S16(SHU(354));
            int32_t m360 = S16(SHU(360)) * q;
            j = SW(12);
            SW(16) = q;
            int32_t q16 = SW(16);
            int32_t m356 = S16(SHU(356)) * q16;
            SH(344) = (int16_t)(SHU(398 + 52 * j) + (m360 >> 10));
            int32_t m358 = S16(SHU(358)) * q16;
            SH(346) = (int16_t)(SHU(402 + 52 * j) + (m356 >> 10));
            int32_t a0v = (int32_t)SHU(400 + 52 * j) + (m358 >> 10);
            int32_t w24 = SW(24);
            uint32_t a1 = SHU(346);
            SH(348) = (int16_t)a0v;
            if (S16(a1) < w24) {
                SW(52) = 1;
                uint32_t lo24 = SHU(24);
                SW(24) = S16(a1);
                SH(362) = (int16_t)(lo24 - a1);
            } else if (w24 < -S16(a0v)) {
                uint32_t lo24 = SHU(24);
                SW(52) = 2;
                int32_t h348 = SH(348);
                SH(362) = (int16_t)-(int32_t)(lo24 + (uint32_t)a0v);
                SW(24) = -h348;
            }
            if (SW(52) > 0) {
                int32_t e = SW(52) - 1;
                j = SW(12);
                SW(52) = e;
                int32_t o = 2 * e;
                SH(356) = (int16_t)(SHU(428 + o + 52 * (j + 1)) - SHU(428 + o + 52 * j));
                int32_t t1 = S16(SHU(356)) * SW(16);
                o = 2 * SW(52);
                SH(356) = (int16_t)(SHU(428 + o + 52 * j) + (t1 >> 10));
                o = 2 * SW(52);
                SH(368) = (int16_t)(SHU(432 + o + 52 * (j + 1)) - SHU(432 + o + 52 * j));
                uint32_t h362 = SHU(362);
                t1 = S16(SHU(368)) * SW(16);
                o = 2 * SW(52);
                uint32_t h356 = SHU(356);
                SH(368) = (int16_t)(SHU(432 + o + 52 * j) + (t1 >> 10));
                if (S16(h362) < S16(h356)) {
                    SH(370) = (int16_t)h362;
                    SH(362) = 0;
                } else {
                    j = SW(12);
                    SH(370) = (int16_t)h356;
                    SH(362) = (int16_t)(SHU(362) - h356);
                    o = 2 * SW(52);
                    SH(366) = (int16_t)(SHU(424 + o + 52 * (j + 1)) - SHU(424 + o + 52 * j));
                    t1 = S16(SHU(366)) * SW(16);
                    o = 2 * SW(52);
                    int32_t a4 = (int32_t)SHU(424 + o + 52 * j) + (t1 >> 10);
                    int32_t t2 = S16(a4) * S16(SHU(362));
                    SH(366) = (int16_t)a4;
                    int32_t v = (int32_t)((uint32_t)t2 << 11) >> 16;
                    if (SW(52) != 0) v = -v;
                    int32_t a1i = SW(8) + (int32_t)t0;
                    o = 2 * SW(52);
                    j = SW(12);
                    SH(366) = (int16_t)v;
                    P[496 + a1i] = S[416 + o + 52 * j];
                }
                int32_t t3 = S16(SHU(368)) * S16(SHU(370));
                int32_t v = (int32_t)((uint32_t)t3 << 11) >> 16;
                if (SW(52) != 0) v = -v;
                uint32_t h366 = SHU(366);
                SH(368) = (int16_t)v;
                SH(366) = (int16_t)(h366 + (uint32_t)v);
            }
            {
                int32_t m = S16(SHU(364)) * SW(16);
                int32_t a1i = SW(8) + (int32_t)t0;
                t0++;
                a1i = 2 * a1i + 8 * SW(-4);
                int32_t m2 = S16(SHU(344)) * SW(24);
                j = SW(12);
                uint32_t v = (uint32_t)SHU(392 + 52 * j) + (uint32_t)(m >> 10) + (uint32_t)(m2 >> 5);
                SH(592 + a1i) = (int16_t)(SHU(366) + v);
            }
            if (!((int32_t)t0 < 2)) break;
        }
        SW(8) = SW(8) + 2;
        if (!(SW(8) < 4)) break;
    }
    c->r[29] = sp;
    c->r[2] = 0;
}

#ifndef TRACKSEG_CHECK
#ifndef TS_AB
#define TS_AB 1
#endif
volatile int ts_native = TS_AB;
void F_80027EFC_orig(R3K *c);
volatile uint32_t ts_run;
void hle_TrackSeg(R3K *c) { ts_run++; if (ts_native) trackseg(c); else F_80027EFC_orig(c); }
#else
volatile uint32_t ts_run;

void F_80027EFC_orig(R3K *c);
uint32_t ts_calls, ts_bad, ts_what, ts_first, ts_dbg[16];
void hle_TrackSeg(R3K *c)
{
    static R3K s;
    static uint8_t sc0[0x400], sc1[0x400], p0[0x200], p1[0x200];
    uint8_t *P = rr_ptr(c->r[4]);
    memcpy(sc0, rr_scratch, 0x400); memcpy(p0, P, 0x200);
    s = *c;
    F_80027EFC_orig(c);
    R3K o = *c;
    memcpy(sc1, rr_scratch, 0x400); memcpy(p1, P, 0x200);
    *c = s;
    memcpy(rr_scratch, sc0, 0x400); memcpy(P, p0, 0x200);
    trackseg(c);
    ts_calls++;
    uint32_t w = 0;
    for (int i = 0x80; i < 0x400; i++) if (sc1[i] != rr_scratch[i]) { w |= 1; if (!ts_first) ts_first = 0x1000 | (uint32_t)i; break; }
    if (memcmp(p1, P, 0x200)) w |= 2;
    if (memcmp(o.gte_d, c->gte_d, sizeof o.gte_d)) w |= 4;
    if (memcmp(o.gte_c, c->gte_c, sizeof o.gte_c)) w |= 8;
    if (o.r[2] != c->r[2] || o.r[29] != c->r[29]) w |= 16;
    if (w && !ts_bad) {
        int m = 0;
        for (int q = 0x80; q < 0x400 && m < 10; q += 4) if (*(uint32_t *)(sc1 + q) != *(uint32_t *)(rr_scratch + q)) { ts_dbg[m++] = (uint32_t)(q - 0x80); ts_dbg[m++] = *(uint32_t *)(sc1 + q) ^ *(uint32_t *)(rr_scratch + q); }
        for (int q = 0; q < 32; q++) if (o.gte_c[q] != c->gte_c[q]) { ts_dbg[10] = 0x100 | (uint32_t)q; ts_dbg[11] = o.gte_c[q]; ts_dbg[12] = c->gte_c[q]; break; }
        for (int q = 0; q < 32; q++) if (o.gte_d[q] != c->gte_d[q]) { ts_dbg[13] = 0x200 | (uint32_t)q; ts_dbg[14] = o.gte_d[q]; ts_dbg[15] = c->gte_d[q]; break; }
    }
    if (w) { ts_bad++; ts_what |= w; }
    *c = o;
    memcpy(rr_scratch, sc1, 0x400); memcpy(P, p1, 0x200);
}
#endif

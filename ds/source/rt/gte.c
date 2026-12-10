#pragma GCC optimize ("O2")
#include <nds.h>
#include <stdio.h>
#include "rr.h"

#define GTE_HOT ARM_CODE ITCM_CODE
#define INL static inline __attribute__((always_inline))

uint32_t gte_cmd_count[64];

#define D(c, i) ((c)->gte_d[i])
#define C(c, i) ((c)->gte_c[i])
#define LO(v) ((int32_t)(int16_t)((v) & 0xFFFF))
#define HI(v) ((int32_t)(int16_t)((v) >> 16))

enum { VXY0, VZ0, VXY1, VZ1, VXY2, VZ2, RGBC, OTZ, IR0, IR1, IR2, IR3, SXY0, SXY1, SXY2, SXYP,
       SZ0, SZ1, SZ2, SZ3, RGB0, RGB1, RGB2, RES1, MAC0, MAC1, MAC2, MAC3, IRGB, ORGB, LZCS, LZCR };

enum { R11R12, R13R21, R22R23, R31R32, R33, TRX, TRY, TRZ, L11L12, L13L21, L22L23, L31L32, L33,
       RBK, GBK, BBK, LR1LR2, LR3LG1, LG2LG3, LB1LB2, LB3, RFC, GFC, BFC, OFX, OFY, H, DQA, DQB,
       ZSF3, ZSF4, FLAG };

INL int clz32(uint32_t v) { return v ? __builtin_clz(v) : 32; }

GTE_HOT uint32_t gte_read_data(R3K *c, int r)
{
    r &= 31;
    switch (r) {
    case VZ0: case VZ1: case VZ2: case IR0: case IR1: case IR2: case IR3:
        return (uint32_t)LO(D(c, r));
    case OTZ: case SZ0: case SZ1: case SZ2: case SZ3:
        return D(c, r) & 0xFFFF;
    case SXYP: return D(c, SXY2);
    case IRGB: case ORGB: {
        int32_t r5 = LO(D(c, IR1)) >> 7, g5 = LO(D(c, IR2)) >> 7, b5 = LO(D(c, IR3)) >> 7;
        r5 = r5 < 0 ? 0 : r5 > 31 ? 31 : r5; g5 = g5 < 0 ? 0 : g5 > 31 ? 31 : g5; b5 = b5 < 0 ? 0 : b5 > 31 ? 31 : b5;
        return (uint32_t)(r5 | g5 << 5 | b5 << 10);
    }
    case LZCR: {
        uint32_t v = D(c, LZCS);
        return (uint32_t)((int32_t)v < 0 ? clz32(~v) : clz32(v));
    }
    }
    return D(c, r);
}

GTE_HOT void gte_write_data(R3K *c, int r, uint32_t v)
{
    r &= 31;
    switch (r) {
    case SXYP: D(c, SXY0) = D(c, SXY1); D(c, SXY1) = D(c, SXY2); D(c, SXY2) = v; return;
    case IRGB:
        D(c, IRGB) = v & 0x7FFF;
        D(c, IR1) = (v & 0x1F) << 7; D(c, IR2) = ((v >> 5) & 0x1F) << 7; D(c, IR3) = ((v >> 10) & 0x1F) << 7;
        return;
    case ORGB: case LZCR: return;
    case OTZ: case SZ0: case SZ1: case SZ2: case SZ3: D(c, r) = v & 0xFFFF; return;
    }
    D(c, r) = v;
}

GTE_HOT uint32_t gte_read_ctrl(R3K *c, int r)
{
    r &= 31;
    switch (r) {
    case R33: case L33: case LB3: case H: case DQA: case ZSF3: case ZSF4:
        return (uint32_t)LO(C(c, r));
    }
    return C(c, r);
}

GTE_HOT void gte_write_ctrl(R3K *c, int r, uint32_t v)
{
    r &= 31;
    if (r == FLAG) {
        v &= 0x7FFFF000;
        if (v & 0x7F87E000) v |= 0x80000000u;
        C(c, FLAG) = v;
        return;
    }
    C(c, r) = v;
}

static uint32_t flag;

INL int64_t mac_chk(int i, int64_t v)
{

    if (__builtin_expect((uint64_t)(v + 0x80000000000LL) < 0x100000000000ULL, 1)) return v;
    if (v > 0) flag |= 1u << (31 - i);
    else flag |= 1u << (28 - i);
    return (int64_t)((uint64_t)v << 20) >> 20;
}
INL void mac0_chk(int64_t v)
{
    if (v > 0x7FFFFFFFLL) flag |= 1u << 16;
    else if (v < -0x80000000LL) flag |= 1u << 15;
}
INL int32_t sat_ir(int i, int32_t v, int lm)
{
    int32_t lo = lm ? 0 : -0x8000;
    if (v < lo) { flag |= 1u << (25 - i); return lo; }
    if (v > 0x7FFF) { flag |= 1u << (25 - i); return 0x7FFF; }
    return v;
}
INL void set_mac_ir(R3K *c, const int64_t m[3], int sf, int lm)
{
    for (int i = 0; i < 3; i++) {
        int64_t v = mac_chk(i + 1, m[i]) >> (sf * 12);
        D(c, MAC1 + i) = (uint32_t)(int32_t)v;
        D(c, IR1 + i) = (uint32_t)sat_ir(i + 1, (int32_t)v, lm);
    }
}
INL uint32_t sat_col(int i, int32_t v)
{
    if (v < 0) { flag |= 1u << (21 - i); return 0; }
    if (v > 255) { flag |= 1u << (21 - i); return 255; }
    return (uint32_t)v;
}
INL void push_color(R3K *c)
{
    uint32_t code = D(c, RGBC) >> 24;
    uint32_t r = sat_col(0, (int32_t)D(c, MAC1) >> 4), g = sat_col(1, (int32_t)D(c, MAC2) >> 4), b = sat_col(2, (int32_t)D(c, MAC3) >> 4);
    D(c, RGB0) = D(c, RGB1);
    D(c, RGB1) = D(c, RGB2);
    D(c, RGB2) = r | g << 8 | b << 16 | code << 24;
}
INL void push_sz(R3K *c, int64_t v)
{
    if (v < 0) { flag |= 1u << 18; v = 0; }
    else if (v > 0xFFFF) { flag |= 1u << 18; v = 0xFFFF; }
    D(c, SZ0) = D(c, SZ1); D(c, SZ1) = D(c, SZ2); D(c, SZ2) = D(c, SZ3); D(c, SZ3) = (uint32_t)v;
}
INL int32_t sat_sxy(int bit, int64_t v)
{
    if (v < -0x400) { flag |= 1u << bit; return -0x400; }
    if (v > 0x3FF) { flag |= 1u << bit; return 0x3FF; }
    return (int32_t)v;
}
INL int32_t sat_ir0(int64_t v)
{
    if (v < 0) { flag |= 1u << 12; return 0; }
    if (v > 0x1000) { flag |= 1u << 12; return 0x1000; }
    return (int32_t)v;
}

INL int32_t mat(R3K *c, int which, int r, int k)
{
    int base = which == 0 ? R11R12 : which == 1 ? L11L12 : LR1LR2;
    int idx = r * 3 + k;
    uint32_t w = C(c, base + idx / 2);
    return idx & 1 ? HI(w) : LO(w);
}
INL void vec(R3K *c, int v, int32_t out[3])
{
    if (v == 3) { out[0] = LO(D(c, IR1)); out[1] = LO(D(c, IR2)); out[2] = LO(D(c, IR3)); return; }
    uint32_t xy = D(c, VXY0 + v * 2);
    out[0] = LO(xy); out[1] = HI(xy); out[2] = LO(D(c, VZ0 + v * 2));
}

INL void mat_vec(R3K *c, int which, const int32_t v[3], const int32_t t[3], int sf, int lm)
{
    int64_t m[3];
    for (int r = 0; r < 3; r++) {
        int64_t acc = (int64_t)t[r] << 12;
        for (int k = 0; k < 3; k++) acc = mac_chk(r + 1, acc + (int64_t)mat(c, which, r, k) * v[k]);
        m[r] = acc;
    }
    set_mac_ir(c, m, sf, lm);
}

static uint8_t unr_table[257];
static void unr_init(void)
{
    for (int i = 0; i < 257; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr_table[i] = (uint8_t)(v < 0 ? 0 : v);
    }
}
INL uint32_t divide(uint32_t h, uint32_t sz3)
{
    if (h >= sz3 * 2) { flag |= 1u << 17; return 0x1FFFF; }
    if (!unr_table[0]) unr_init();
    int z = __builtin_clz(sz3) - 16;
    uint64_t n = (uint64_t)h << z;
    uint32_t d = sz3 << z;
    uint32_t u = unr_table[(d - 0x7FC0) >> 7] + 0x101;
    d = (uint32_t)((0x2000080 - (uint64_t)d * u) >> 8);
    d = (uint32_t)((0x0000080 + (uint64_t)d * u) >> 8);
    uint64_t r = (n * d + 0x8000) >> 16;
    if (r > 0x1FFFF) { flag |= 1u << 17; r = 0x1FFFF; }
    return (uint32_t)r;
}

INL void rtp(R3K *c, int v, int sf, int lm, int last)
{
    int32_t vv[3], t[3] = { (int32_t)C(c, TRX), (int32_t)C(c, TRY), (int32_t)C(c, TRZ) };
    vec(c, v, vv);
    mat_vec(c, 0, vv, t, sf, lm);
    push_sz(c, (int64_t)(int32_t)D(c, MAC3) >> ((1 - sf) * 12));
    uint32_t n = divide(C(c, H) & 0xFFFF, D(c, SZ3) & 0xFFFF);
    int64_t x = (int64_t)n * LO(D(c, IR1)) + (int32_t)C(c, OFX);
    int64_t y = (int64_t)n * LO(D(c, IR2)) + (int32_t)C(c, OFY);
    mac0_chk(x); mac0_chk(y);
    int32_t sx = sat_sxy(14, x >> 16), sy = sat_sxy(13, y >> 16);
    D(c, SXY0) = D(c, SXY1); D(c, SXY1) = D(c, SXY2);
    D(c, SXY2) = (uint32_t)(sx & 0xFFFF) | (uint32_t)sy << 16;
    if (last) {
        int64_t d = (int64_t)n * LO(C(c, DQA)) + (int32_t)C(c, DQB);
        mac0_chk(d);
        D(c, MAC0) = (uint32_t)(int32_t)d;
        D(c, IR0) = (uint32_t)sat_ir0(d >> 12);
    }
}

INL void interpolate(R3K *c, int64_t m[3], int sf, int lm)
{
    int32_t fc[3] = { (int32_t)C(c, RFC), (int32_t)C(c, GFC), (int32_t)C(c, BFC) };
    int32_t ir0 = LO(D(c, IR0));
    for (int i = 0; i < 3; i++) {
        int64_t d = mac_chk(i + 1, ((int64_t)fc[i] << 12) - m[i]) >> (sf * 12);
        int32_t ir = sat_ir(i + 1, (int32_t)d, 0);
        m[i] = mac_chk(i + 1, (int64_t)ir * ir0 + m[i]);
    }
    set_mac_ir(c, m, sf, lm);
    push_color(c);
}

INL void color_mul(R3K *c, int64_t m[3])
{
    uint32_t rgb = D(c, RGBC);
    for (int i = 0; i < 3; i++) m[i] = ((int64_t)((rgb >> (8 * i)) & 0xFF) * LO(D(c, IR1 + i))) << 4;
}

INL void light(R3K *c, int v, int sf, int lm)
{
    int32_t vv[3], zero[3] = { 0, 0, 0 }, bk[3] = { (int32_t)C(c, RBK), (int32_t)C(c, GBK), (int32_t)C(c, BBK) };
    vec(c, v, vv);
    mat_vec(c, 1, vv, zero, sf, lm);
    int32_t ir[3] = { LO(D(c, IR1)), LO(D(c, IR2)), LO(D(c, IR3)) };
    mat_vec(c, 2, ir, bk, sf, lm);
}
INL void bk_lcm(R3K *c, int sf, int lm)
{
    int32_t bk[3] = { (int32_t)C(c, RBK), (int32_t)C(c, GBK), (int32_t)C(c, BBK) };
    int32_t ir[3] = { LO(D(c, IR1)), LO(D(c, IR2)), LO(D(c, IR3)) };
    mat_vec(c, 2, ir, bk, sf, lm);
}

INL void nc(R3K *c, int v, int sf, int lm)
{
    light(c, v, sf, lm);
    push_color(c);
}
INL void ncc(R3K *c, int v, int sf, int lm)
{
    int64_t m[3];
    light(c, v, sf, lm);
    color_mul(c, m);
    set_mac_ir(c, m, sf, lm);
    push_color(c);
}
INL void ncd(R3K *c, int v, int sf, int lm)
{
    int64_t m[3];
    light(c, v, sf, lm);
    color_mul(c, m);
    interpolate(c, m, sf, lm);
}
INL void dpc(R3K *c, uint32_t rgb, int sf, int lm)
{
    int64_t m[3];
    for (int i = 0; i < 3; i++) m[i] = (int64_t)((rgb >> (8 * i)) & 0xFF) << 16;
    interpolate(c, m, sf, lm);
}

static void gte_cmd_(R3K *c, uint32_t op);

#define F_CHK(i, v) do { int64_t v_ = (v); \
        if (__builtin_expect((uint64_t)(v_ + 0x80000000000LL) >= 0x100000000000ULL, 0)) { \
            fl |= v_ > 0 ? 1u << (31 - (i)) : 1u << (28 - (i)); \
            v_ = (int64_t)((uint64_t)v_ << 20) >> 20; } \
        (v) = v_; } while (0)
INL int32_t f_ir(uint32_t *fl, int i, int32_t v, int lm)
{
    int32_t lo = lm ? 0 : -0x8000;
    if (v < lo) { *fl |= 1u << (25 - i); return lo; }
    if (v > 0x7FFF) { *fl |= 1u << (25 - i); return 0x7FFF; }
    return v;
}
INL void f_setmac(uint32_t *d, uint32_t *fl, int64_t m0, int64_t m1, int64_t m2, int sf, int lm)
{
    uint32_t fl_ = *fl;
    { uint32_t fl = fl_; F_CHK(1, m0); F_CHK(2, m1); F_CHK(3, m2); fl_ = fl; }
    int s = sf * 12;
    int32_t a = (int32_t)(m0 >> s), b = (int32_t)(m1 >> s), e = (int32_t)(m2 >> s);
    d[MAC1] = (uint32_t)a; d[MAC2] = (uint32_t)b; d[MAC3] = (uint32_t)e;
    d[IR1] = (uint32_t)f_ir(&fl_, 1, a, lm); d[IR2] = (uint32_t)f_ir(&fl_, 2, b, lm); d[IR3] = (uint32_t)f_ir(&fl_, 3, e, lm);
    *fl = fl_;
}
INL uint32_t f_col(uint32_t *fl, int i, int32_t v)
{
    if (v < 0) { *fl |= 1u << (21 - i); return 0; }
    if (v > 255) { *fl |= 1u << (21 - i); return 255; }
    return (uint32_t)v;
}
INL void f_pushcol(uint32_t *d, uint32_t *fl)
{
    uint32_t r = f_col(fl, 0, (int32_t)d[MAC1] >> 4), g = f_col(fl, 1, (int32_t)d[MAC2] >> 4), b = f_col(fl, 2, (int32_t)d[MAC3] >> 4);
    d[RGB0] = d[RGB1]; d[RGB1] = d[RGB2];
    d[RGB2] = r | g << 8 | b << 16 | (d[RGBC] >> 24) << 24;
}
INL void f_flag(R3K *c, uint32_t fl)
{
    if (fl & 0x7F87E000) fl |= 0x80000000u;
    C(c, FLAG) = fl;
}

INL void f_mat(const uint32_t *k, int base, int32_t m[9])
{
    m[0] = LO(k[base]); m[1] = HI(k[base]); m[2] = LO(k[base + 1]); m[3] = HI(k[base + 1]);
    m[4] = LO(k[base + 2]); m[5] = HI(k[base + 2]); m[6] = LO(k[base + 3]); m[7] = HI(k[base + 3]);
    m[8] = LO(k[base + 4]);
}

#define F_ROW(i, t, a, b, e, v0, v1, v2, out) do { int64_t acc_ = (int64_t)(t) << 12; \
        acc_ += (int64_t)(a) * (v0); F_CHK(i, acc_); acc_ += (int64_t)(b) * (v1); F_CHK(i, acc_); \
        acc_ += (int64_t)(e) * (v2); F_CHK(i, acc_); (out) = acc_; } while (0)

INL uint32_t f_divide(uint32_t *fl, uint32_t h, uint32_t sz3)
{
    if (h >= sz3 * 2) { *fl |= 1u << 17; return 0x1FFFF; }
    if (!unr_table[0]) unr_init();
    int z = __builtin_clz(sz3) - 16;
    uint64_t n = (uint64_t)h << z;
    uint32_t d = sz3 << z;
    uint32_t u = unr_table[(d - 0x7FC0) >> 7] + 0x101;
    d = (uint32_t)((0x2000080 - (uint64_t)d * u) >> 8);
    d = (uint32_t)((0x0000080 + (uint64_t)d * u) >> 8);
    uint64_t r = (n * d + 0x8000) >> 16;
    if (r > 0x1FFFF) { *fl |= 1u << 17; r = 0x1FFFF; }
    return (uint32_t)r;
}

GTE_HOT __attribute__((noinline)) static void fast_rtp(R3K *c, uint32_t op, int n)
{
    int sf = (op >> 19) & 1, lm = (op >> 10) & 1;
    uint32_t fl = 0, *d = c->gte_d;
    const uint32_t *k = c->gte_c;
    int32_t m[9];
    f_mat(k, R11R12, m);
    int32_t tx = (int32_t)k[TRX], ty = (int32_t)k[TRY], tz = (int32_t)k[TRZ];
    uint32_t h = k[H] & 0xFFFF, nn = 0;
    int32_t ofx = (int32_t)k[OFX], ofy = (int32_t)k[OFY];
    for (int v = 0; v < n; v++) {
        int vi = n == 1 ? 0 : v;
        uint32_t xy = d[VXY0 + vi * 2];
        int32_t vx = LO(xy), vy = HI(xy), vz = LO(d[VZ0 + vi * 2]);
        int64_t a1, a2, a3;
        F_ROW(1, tx, m[0], m[1], m[2], vx, vy, vz, a1);
        F_ROW(2, ty, m[3], m[4], m[5], vx, vy, vz, a2);
        F_ROW(3, tz, m[6], m[7], m[8], vx, vy, vz, a3);
        f_setmac(d, &fl, a1, a2, a3, sf, lm);
        int64_t z = (int64_t)(int32_t)d[MAC3] >> ((1 - sf) * 12);
        if (z < 0) { fl |= 1u << 18; z = 0; } else if (z > 0xFFFF) { fl |= 1u << 18; z = 0xFFFF; }
        d[SZ0] = d[SZ1]; d[SZ1] = d[SZ2]; d[SZ2] = d[SZ3]; d[SZ3] = (uint32_t)z;
        nn = f_divide(&fl, h, (uint32_t)z);
        int64_t x = (int64_t)nn * LO(d[IR1]) + ofx, y = (int64_t)nn * LO(d[IR2]) + ofy;
        if (x > 0x7FFFFFFFLL) fl |= 1u << 16; else if (x < -0x80000000LL) fl |= 1u << 15;
        if (y > 0x7FFFFFFFLL) fl |= 1u << 16; else if (y < -0x80000000LL) fl |= 1u << 15;
        int64_t sx = x >> 16, sy = y >> 16;
        if (sx < -0x400) { fl |= 1u << 14; sx = -0x400; } else if (sx > 0x3FF) { fl |= 1u << 14; sx = 0x3FF; }
        if (sy < -0x400) { fl |= 1u << 13; sy = -0x400; } else if (sy > 0x3FF) { fl |= 1u << 13; sy = 0x3FF; }
        d[SXY0] = d[SXY1]; d[SXY1] = d[SXY2];
        d[SXY2] = (uint32_t)(sx & 0xFFFF) | (uint32_t)sy << 16;
    }
    int64_t q = (int64_t)nn * LO(k[DQA]) + (int32_t)k[DQB];
    if (q > 0x7FFFFFFFLL) fl |= 1u << 16; else if (q < -0x80000000LL) fl |= 1u << 15;
    d[MAC0] = (uint32_t)(int32_t)q;
    int64_t i0 = q >> 12;
    if (i0 < 0) { fl |= 1u << 12; i0 = 0; } else if (i0 > 0x1000) { fl |= 1u << 12; i0 = 0x1000; }
    d[IR0] = (uint32_t)i0;
    f_flag(c, fl);
}

GTE_HOT __attribute__((noinline)) static void fast_mvmva(R3K *c, uint32_t op)
{
    int sf = (op >> 19) & 1, lm = (op >> 10) & 1;
    int mx = (op >> 17) & 3, v = (op >> 15) & 3, cv = (op >> 13) & 3;
    uint32_t fl = 0, *d = c->gte_d;
    const uint32_t *k = c->gte_c;
    int32_t m[9], vx, vy, vz, t0 = 0, t1 = 0, t2 = 0;
    f_mat(k, mx == 1 ? L11L12 : mx == 2 ? LR1LR2 : R11R12, m);
    if (v == 3) { vx = LO(d[IR1]); vy = LO(d[IR2]); vz = LO(d[IR3]); }
    else { uint32_t xy = d[VXY0 + v * 2]; vx = LO(xy); vy = HI(xy); vz = LO(d[VZ0 + v * 2]); }
    if (cv == 0) { t0 = (int32_t)k[TRX]; t1 = (int32_t)k[TRY]; t2 = (int32_t)k[TRZ]; }
    else if (cv == 1) { t0 = (int32_t)k[RBK]; t1 = (int32_t)k[GBK]; t2 = (int32_t)k[BBK]; }
    else if (cv == 2) { t0 = (int32_t)k[RFC]; t1 = (int32_t)k[GFC]; t2 = (int32_t)k[BFC]; }
    int64_t a1, a2, a3;
    F_ROW(1, t0, m[0], m[1], m[2], vx, vy, vz, a1);
    F_ROW(2, t1, m[3], m[4], m[5], vx, vy, vz, a2);
    F_ROW(3, t2, m[6], m[7], m[8], vx, vy, vz, a3);
    f_setmac(d, &fl, a1, a2, a3, sf, lm);
    f_flag(c, fl);
}

INL void f_interp(R3K *c, uint32_t *flp, int64_t m0, int64_t m1, int64_t m2, int sf, int lm)
{
    uint32_t fl = *flp, *d = c->gte_d;
    const uint32_t *k = c->gte_c;
    int32_t ir0 = LO(d[IR0]);
    int64_t m[3] = { m0, m1, m2 };
    const int32_t fc[3] = { (int32_t)k[RFC], (int32_t)k[GFC], (int32_t)k[BFC] };
    for (int i = 0; i < 3; i++) {
        int64_t t = ((int64_t)fc[i] << 12) - m[i];
        F_CHK(i + 1, t);
        t >>= sf * 12;
        int32_t ir = f_ir(&fl, i + 1, (int32_t)t, 0);
        int64_t r = (int64_t)ir * ir0 + m[i];
        F_CHK(i + 1, r);
        m[i] = r;
    }
    f_setmac(d, &fl, m[0], m[1], m[2], sf, lm);
    f_pushcol(d, &fl);
    *flp = fl;
}

GTE_HOT __attribute__((noinline)) static void fast_misc(R3K *c, uint32_t op)
{
    int sf = (op >> 19) & 1, lm = (op >> 10) & 1;
    uint32_t fl = 0, *d = c->gte_d;
    const uint32_t *k = c->gte_c;
    switch (op & 63) {
    case 0x10: {
        uint32_t rgb = d[RGBC];
        f_interp(c, &fl, (int64_t)(rgb & 0xFF) << 16, (int64_t)((rgb >> 8) & 0xFF) << 16, (int64_t)((rgb >> 16) & 0xFF) << 16, sf, lm);
        break;
    }
    case 0x11:
        f_interp(c, &fl, (int64_t)LO(d[IR1]) << 12, (int64_t)LO(d[IR2]) << 12, (int64_t)LO(d[IR3]) << 12, sf, lm);
        break;
    case 0x28: {
        int64_t a = LO(d[IR1]), b = LO(d[IR2]), e = LO(d[IR3]);
        f_setmac(d, &fl, a * a, b * b, e * e, sf, lm);
        break;
    }
    case 0x2D: case 0x2E: {
        int64_t v = (op & 63) == 0x2D
            ? (int64_t)LO(k[ZSF3]) * ((d[SZ1] & 0xFFFF) + (d[SZ2] & 0xFFFF) + (d[SZ3] & 0xFFFF))
            : (int64_t)LO(k[ZSF4]) * ((d[SZ0] & 0xFFFF) + (d[SZ1] & 0xFFFF) + (d[SZ2] & 0xFFFF) + (d[SZ3] & 0xFFFF));
        if (v > 0x7FFFFFFFLL) fl |= 1u << 16; else if (v < -0x80000000LL) fl |= 1u << 15;
        d[MAC0] = (uint32_t)(int32_t)v;
        int64_t o = v >> 12;
        if (o < 0) { fl |= 1u << 18; o = 0; } else if (o > 0xFFFF) { fl |= 1u << 18; o = 0xFFFF; }
        d[OTZ] = (uint32_t)o;
        break;
    }
    case 0x1C: {
        int32_t m[9];
        f_mat(k, LR1LR2, m);
        int32_t i1 = LO(d[IR1]), i2 = LO(d[IR2]), i3 = LO(d[IR3]);
        int64_t a1, a2, a3;
        F_ROW(1, (int32_t)k[RBK], m[0], m[1], m[2], i1, i2, i3, a1);
        F_ROW(2, (int32_t)k[GBK], m[3], m[4], m[5], i1, i2, i3, a2);
        F_ROW(3, (int32_t)k[BBK], m[6], m[7], m[8], i1, i2, i3, a3);
        f_setmac(d, &fl, a1, a2, a3, sf, lm);
        uint32_t rgb = d[RGBC];
        f_setmac(d, &fl, ((int64_t)(rgb & 0xFF) * LO(d[IR1])) << 4, ((int64_t)((rgb >> 8) & 0xFF) * LO(d[IR2])) << 4,
                 ((int64_t)((rgb >> 16) & 0xFF) * LO(d[IR3])) << 4, sf, lm);
        f_pushcol(d, &fl);
        break;
    }
    }
    f_flag(c, fl);
}

#ifdef GTE_BENCH

void gte_fasttest(void)
{
    static R3K a, b;
    static const uint32_t ops[] = { 0x01, 0x30, 0x12, 0x10, 0x11, 0x28, 0x2D, 0x2E, 0x1C };
    uint32_t seed = 12345, bad = 0, first_op = 0, first_reg = 0;
    for (int it = 0; it < 30000; it++) {
        for (int r = 0; r < 32; r++) {
            seed = seed * 1103515245 + 12345; uint32_t x = seed;
            seed = seed * 1103515245 + 12345; x ^= seed >> 16;
            if (it & 1) x &= 0x0FFF0FFF;
            gte_write_data(&a, r, x);
            seed = seed * 1103515245 + 12345; uint32_t y = seed ^ (seed >> 13);
            if (it & 2) y &= 0x0FFF0FFF;
            if (r != FLAG) gte_write_ctrl(&a, r, y);
        }
        if (it & 4) gte_write_ctrl(&a, H, 0x100 + (it & 0xFF));
        b = a;
        uint32_t op = ops[it % 9] | ((it & 8) ? 1u << 19 : 0) | ((it & 16) ? 1u << 10 : 0) | (((uint32_t)it >> 5 & 0x3F) << 13);
        gte_cmd_(&a, op);
        switch (op & 63) {
        case 0x01: fast_rtp(&b, op, 1); break;
        case 0x30: fast_rtp(&b, op, 3); break;
        case 0x12: fast_mvmva(&b, op); break;
        default: fast_misc(&b, op);
        }
        for (int r = 0; r < 32; r++)
            if (a.gte_d[r] != b.gte_d[r] || (r == 31 && a.gte_c[31] != b.gte_c[31])) {
                if (!bad) { first_op = op; first_reg = r; }
                bad++;
                break;
            }
    }
    printf("gte fast test: %lu / 30000 differ", bad);
    if (bad) printf(" (first op %08lX reg %lu)", first_op, first_reg);
    printf("\n");
}
#endif

GTE_HOT void gte_cmd(R3K *c, uint32_t op)
{
    PROF_BEGIN();
    switch (op & 63) {
    case 0x10: case 0x11: case 0x28: case 0x2D: case 0x2E: case 0x1C: fast_misc(c, op); break;
    case 0x01: fast_rtp(c, op, 1); break;
    case 0x30: fast_rtp(c, op, 3); break;
    case 0x12: fast_mvmva(c, op); break;
    case 0x06: {
        int32_t x0 = LO(D(c, SXY0)), y0 = HI(D(c, SXY0)), x1 = LO(D(c, SXY1)), y1 = HI(D(c, SXY1));
        int32_t x2 = LO(D(c, SXY2)), y2 = HI(D(c, SXY2));
        int64_t v = (int64_t)x0 * y1 + (int64_t)x1 * y2 + (int64_t)x2 * y0 - (int64_t)x0 * y2 - (int64_t)x1 * y0 - (int64_t)x2 * y1;
        flag = 0;
        mac0_chk(v);
        D(c, MAC0) = (uint32_t)(int32_t)v;
        if (flag & 0x7F87E000) flag |= 0x80000000u;
        C(c, FLAG) = flag;
        break;
    }
    default: gte_cmd_(c, op);
    }
    PROF_END(1);
}
ARM_CODE RR_PIN __attribute__((noinline)) static void gte_cmd_(R3K *c, uint32_t op)
{
    int sf = (op >> 19) & 1, lm = (op >> 10) & 1;
    flag = 0;
    gte_cmd_count[op & 63]++;
    switch (op & 63) {
    case 0x01: rtp(c, 0, sf, lm, 1); break;
    case 0x30: rtp(c, 0, sf, lm, 0); rtp(c, 1, sf, lm, 0); rtp(c, 2, sf, lm, 1); break;
    case 0x06: {
        int32_t x0 = LO(D(c, SXY0)), y0 = HI(D(c, SXY0)), x1 = LO(D(c, SXY1)), y1 = HI(D(c, SXY1));
        int32_t x2 = LO(D(c, SXY2)), y2 = HI(D(c, SXY2));
        int64_t v = (int64_t)x0 * y1 + (int64_t)x1 * y2 + (int64_t)x2 * y0 - (int64_t)x0 * y2 - (int64_t)x1 * y0 - (int64_t)x2 * y1;
        mac0_chk(v);
        D(c, MAC0) = (uint32_t)(int32_t)v;
        break;
    }
    case 0x0C: {
        int32_t d1 = LO(C(c, R11R12)), d2 = LO(C(c, R22R23)), d3 = LO(C(c, R33));
        int32_t i1 = LO(D(c, IR1)), i2 = LO(D(c, IR2)), i3 = LO(D(c, IR3));
        int64_t m[3] = { (int64_t)d2 * i3 - (int64_t)d3 * i2, (int64_t)d3 * i1 - (int64_t)d1 * i3, (int64_t)d1 * i2 - (int64_t)d2 * i1 };
        set_mac_ir(c, m, sf, lm);
        break;
    }
    case 0x10: dpc(c, D(c, RGBC), sf, lm); break;
    case 0x2A: for (int i = 0; i < 3; i++) dpc(c, D(c, RGB0), sf, lm); break;
    case 0x11: {
        int64_t m[3];
        for (int i = 0; i < 3; i++) m[i] = (int64_t)LO(D(c, IR1 + i)) << 12;
        interpolate(c, m, sf, lm);
        break;
    }
    case 0x29: { int64_t m[3]; color_mul(c, m); interpolate(c, m, sf, lm); break; }
    case 0x12: {
        int mx = (op >> 17) & 3, v = (op >> 15) & 3, cv = (op >> 13) & 3;
        int32_t vv[3], t[3] = { 0, 0, 0 };
        vec(c, v, vv);
        if (cv == 0) { t[0] = (int32_t)C(c, TRX); t[1] = (int32_t)C(c, TRY); t[2] = (int32_t)C(c, TRZ); }
        else if (cv == 1) { t[0] = (int32_t)C(c, RBK); t[1] = (int32_t)C(c, GBK); t[2] = (int32_t)C(c, BBK); }
        else if (cv == 2) { t[0] = (int32_t)C(c, RFC); t[1] = (int32_t)C(c, GFC); t[2] = (int32_t)C(c, BFC); }
        if (mx == 3) mx = 0;
        mat_vec(c, mx, vv, t, sf, lm);
        break;
    }
    case 0x28: {
        int64_t m[3];
        for (int i = 0; i < 3; i++) { int64_t v = LO(D(c, IR1 + i)); m[i] = v * v; }
        set_mac_ir(c, m, sf, lm);
        break;
    }
    case 0x2D: case 0x2E: {
        int64_t v = (op & 63) == 0x2D
            ? (int64_t)LO(C(c, ZSF3)) * ((D(c, SZ1) & 0xFFFF) + (D(c, SZ2) & 0xFFFF) + (D(c, SZ3) & 0xFFFF))
            : (int64_t)LO(C(c, ZSF4)) * ((D(c, SZ0) & 0xFFFF) + (D(c, SZ1) & 0xFFFF) + (D(c, SZ2) & 0xFFFF) + (D(c, SZ3) & 0xFFFF));
        mac0_chk(v);
        D(c, MAC0) = (uint32_t)(int32_t)v;
        int64_t o = v >> 12;
        if (o < 0) { flag |= 1u << 18; o = 0; } else if (o > 0xFFFF) { flag |= 1u << 18; o = 0xFFFF; }
        D(c, OTZ) = (uint32_t)o;
        break;
    }
    case 0x3D: case 0x3E: {
        int64_t m[3];
        int32_t ir0 = LO(D(c, IR0));
        for (int i = 0; i < 3; i++) {
            int64_t base = (op & 63) == 0x3E ? (int64_t)(int32_t)D(c, MAC1 + i) << (sf * 12) : 0;
            m[i] = mac_chk(i + 1, base + (int64_t)LO(D(c, IR1 + i)) * ir0);
        }
        set_mac_ir(c, m, sf, lm);
        push_color(c);
        break;
    }
    case 0x1E: nc(c, 0, sf, lm); break;
    case 0x20: nc(c, 0, sf, lm); nc(c, 1, sf, lm); nc(c, 2, sf, lm); break;
    case 0x1B: ncc(c, 0, sf, lm); break;
    case 0x3F: ncc(c, 0, sf, lm); ncc(c, 1, sf, lm); ncc(c, 2, sf, lm); break;
    case 0x13: ncd(c, 0, sf, lm); break;
    case 0x16: ncd(c, 0, sf, lm); ncd(c, 1, sf, lm); ncd(c, 2, sf, lm); break;
    case 0x1C: {
        int64_t m[3];
        bk_lcm(c, sf, lm);
        color_mul(c, m);
        set_mac_ir(c, m, sf, lm);
        push_color(c);
        break;
    }
    case 0x14: { int64_t m[3]; bk_lcm(c, sf, lm); color_mul(c, m); interpolate(c, m, sf, lm); break; }
    default: {
        static uint64_t told;
        if (!(told & (1ull << (op & 63)))) { told |= 1ull << (op & 63); printf("gte: op %02lX ignored\n", op & 63); }
    }
    }
    if (flag & 0x7F87E000) flag |= 0x80000000u;
    C(c, FLAG) = flag;
}

#ifdef GTE_BENCH

void gte_bench(void)
{
    static R3K t;
    uint32_t hw_sysclk(void);
    gte_write_ctrl(&t, R11R12, 0x0FF00010); gte_write_ctrl(&t, R13R21, 0x00200030); gte_write_ctrl(&t, R22R23, 0x0040FE00);
    gte_write_ctrl(&t, R31R32, 0x00500060); gte_write_ctrl(&t, R33, 0x0F80);
    gte_write_ctrl(&t, TRX, 100); gte_write_ctrl(&t, TRY, -200); gte_write_ctrl(&t, TRZ, 3000);
    gte_write_ctrl(&t, H, 300); gte_write_ctrl(&t, OFX, 160 << 16); gte_write_ctrl(&t, OFY, 120 << 16);
    gte_write_ctrl(&t, DQA, 0xFF00); gte_write_ctrl(&t, DQB, 0x01000000);
    gte_write_ctrl(&t, ZSF3, 0x155); gte_write_ctrl(&t, ZSF4, 0x100);
    for (int r = L11L12; r <= LB3; r++) gte_write_ctrl(&t, r, 0x08000400);
    gte_write_ctrl(&t, RFC, 0x400); gte_write_ctrl(&t, GFC, 0x300); gte_write_ctrl(&t, BFC, 0x200);
    gte_write_data(&t, VXY0, 0x00320064); gte_write_data(&t, VZ0, 0x40);
    gte_write_data(&t, VXY1, 0xFFCE0010); gte_write_data(&t, VZ1, 0x80);
    gte_write_data(&t, VXY2, 0x00100020); gte_write_data(&t, VZ2, 0xFFC0);
    gte_write_data(&t, RGBC, 0x30808080);
    static const struct { uint32_t op; const char *name; } ops[] = {
        { 0x00080030, "RTPT" }, { 0x00080001, "RTPS" }, { 0x004A6012, "MVMVA" }, { 0x01400006, "NCLIP" },
        { 0x00A80428, "SQR" }, { 0x00980011, "INTPL" }, { 0x0168002E, "AVSZ4" }, { 0x0138041C, "CC" },
        { 0x00780010, "DPCS" }, { 0x00C8041E, "NCS" } };
    printf("gte bench (bus clocks/op):\n");
    for (unsigned k = 0; k < sizeof ops / sizeof ops[0]; k++) {
        gte_write_data(&t, IR0, 0x800); gte_write_data(&t, IR1, 0x500); gte_write_data(&t, IR2, 0x300); gte_write_data(&t, IR3, 0x200);
        uint32_t t0 = hw_sysclk();
        for (int i = 0; i < 10000; i++) gte_cmd(&t, ops[k].op);
        uint32_t dt = hw_sysclk() - t0;
        printf(" %s %lu", ops[k].name, dt / 10000);
    }
    printf("\n");
}
#endif

#ifdef GTE_SELFTEST

void gte_selftest(void)
{
    static R3K t;
    gte_write_ctrl(&t, R11R12, 0x1000); gte_write_ctrl(&t, R13R21, 0); gte_write_ctrl(&t, R22R23, 0x1000);
    gte_write_ctrl(&t, R31R32, 0); gte_write_ctrl(&t, R33, 0x1000);
    gte_write_ctrl(&t, TRX, 0); gte_write_ctrl(&t, TRY, 0); gte_write_ctrl(&t, TRZ, 1000);
    gte_write_ctrl(&t, H, 200); gte_write_ctrl(&t, OFX, 160 << 16); gte_write_ctrl(&t, OFY, 120 << 16);
    gte_write_data(&t, VXY0, (50u << 16) | 100); gte_write_data(&t, VZ0, 0);
    gte_cmd(&t, 0x00080001);
    uint32_t sxy = gte_read_data(&t, SXY2);
    printf("gte test: SX %ld SY %ld SZ3 %lu flag %08lX (want 179 129 1000)\n",
           (long)LO(sxy), (long)HI(sxy), gte_read_data(&t, SZ3), gte_read_ctrl(&t, FLAG));

    gte_write_data(&t, SXY0, 0); gte_write_data(&t, SXY1, 10); gte_write_data(&t, SXY2, 10u << 16);
    gte_cmd(&t, 0x00000006);
    printf("gte test: NCLIP %ld (want 100)\n", (long)(int32_t)gte_read_data(&t, MAC0));

    gte_write_data(&t, SZ1, 300); gte_write_data(&t, SZ2, 600); gte_write_data(&t, SZ3, 900);
    gte_write_ctrl(&t, ZSF3, 0x555);
    gte_cmd(&t, 0x0000002D);
    printf("gte test: OTZ %lu (want 599)\n", gte_read_data(&t, OTZ));
}
#endif

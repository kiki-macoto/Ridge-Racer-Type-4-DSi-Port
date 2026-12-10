#include <nds.h>
#include <string.h>
#include <stdio.h>
#include "rr.h"

#define GL_FN ARM_CODE RR_PIN

GL_FN static void mulmat(R3K *c, int into_m1)
{
    uint32_t a0 = c->r[4], a1 = c->r[5];
    const uint8_t *pa = rr_ptr(a0), *pb = rr_ptr(a1);
    uint32_t wa[5], wb[5];
    memcpy(wa, pa, 20); memcpy(wb, pb, 20);
    int32_t m[9], v[9];
    for (int i = 0; i < 9; i++) {
        m[i] = (int16_t)(wa[i >> 1] >> (16 * (i & 1)));
        v[i] = (int16_t)(wb[i >> 1] >> (16 * (i & 1)));
    }
    uint32_t *k = c->gte_c, *d = c->gte_d;
    for (int i = 0; i < 5; i++) k[i] = wa[i];
    int32_t r[9], mac[3] = { 0, 0, 0 };
    uint32_t fl = 0;
    for (int j = 0; j < 3; j++) {
        fl = 0;
        for (int i = 0; i < 3; i++) {
            int64_t s = (int64_t)m[3 * i] * v[j] + (int64_t)m[3 * i + 1] * v[3 + j] + (int64_t)m[3 * i + 2] * v[6 + j];
            int32_t a = (int32_t)(s >> 12), ir = a;
            if (a < -0x8000) { ir = -0x8000; fl |= 1u << (24 - i); }
            else if (a > 0x7FFF) { ir = 0x7FFF; fl |= 1u << (24 - i); }
            mac[i] = a;
            r[3 * i + j] = ir;
        }
    }

    d[0] = (wb[1] & 0xFFFF) | (wb[2] & 0xFFFF0000u);
    d[1] = wb[4];
    d[9] = (uint32_t)r[2]; d[10] = (uint32_t)r[5]; d[11] = (uint32_t)r[8];
    d[25] = (uint32_t)mac[0]; d[26] = (uint32_t)mac[1]; d[27] = (uint32_t)mac[2];
    k[31] = fl | ((fl & 0x7F87E000) ? 0x80000000u : 0);
    uint32_t out[5];
    out[0] = ((uint32_t)r[0] & 0xFFFF) | (uint32_t)r[1] << 16;
    out[1] = ((uint32_t)r[2] & 0xFFFF) | (uint32_t)r[3] << 16;
    out[2] = ((uint32_t)r[4] & 0xFFFF) | (uint32_t)r[5] << 16;
    out[3] = ((uint32_t)r[6] & 0xFFFF) | (uint32_t)r[7] << 16;
    out[4] = (uint32_t)r[8];
    uint32_t dst = into_m1 ? a1 : a0;
    memcpy(rr_ptr(dst), out, 20);
    c->r[2] = dst;
}

#define SIN_TAB 0x800A66A8u
static inline int32_t sin_t(uint32_t i) { return *(int16_t *)rr_ptr(SIN_TAB + 2 * i); }

GL_FN static int32_t rsin_x(R3K *c, uint32_t x)
{
    if (x <= 2048) {
        if (x <= 1024) { c->r[1] = 0x800A0000u + 2 * x; return sin_t(x); }
        c->r[1] = 0x800A0000u + 2 * (2048 - x); return sin_t(2048 - x);
    }
    if (x > 3072) { c->r[1] = 0x800A0000u + 2 * (4096 - x); return -sin_t(4096 - x); }
    c->r[1] = 0x800A0000u + 2 * x; return -sin_t(x - 2048);
}
GL_FN static int32_t rsin_n(R3K *c, uint32_t a)
{
    int32_t v;
    if ((int32_t)a < 0) { a = (0u - a) & 0xFFF; v = -rsin_x(c, a); }
    else { a &= 0xFFF; v = rsin_x(c, a); }
    c->r[4] = a;
    return v;
}
GL_FN static int32_t rcos_n(R3K *c, uint32_t a)
{
    if ((int32_t)a < 0) a = 0u - a;
    uint32_t x = a & 0xFFF;
    int32_t v;
    c->r[4] = x;
    if (x <= 2048) {
        if (x <= 1024) { c->r[1] = 0x800A0000u + 2 * (1024 - x); v = sin_t(1024 - x); }
        else { c->r[1] = 0x800A0000u + 2 * x; v = -sin_t(x - 1024); }
    } else if (x > 3072) { c->r[1] = 0x800A0000u + 2 * x; v = sin_t(x - 3072); }
    else { c->r[1] = 0x800A0000u + 2 * (3072 - x); v = -sin_t(3072 - x); }
    return v;
}
GL_FN static void rsin_hle(R3K *c) { c->r[2] = (uint32_t)rsin_n(c, c->r[4]); }
GL_FN static void rcos_hle(R3K *c) { c->r[2] = (uint32_t)rcos_n(c, c->r[4]); }

GL_FN static void rotm(R3K *c, int axis)
{
    uint32_t m = c->r[4], ang = c->r[5];
    int32_t s = rsin_n(c, ang);
    int32_t k = rcos_n(c, ang);
    uint16_t o[9];
    uint16_t S = (uint16_t)s, N = (uint16_t)-s, K = (uint16_t)k;
    if (axis == 2) { uint16_t t[9] = { K, N, 0, S, K, 0, 0, 0, 4096 }; memcpy(o, t, 18); }
    else if (axis == 1) { uint16_t t[9] = { K, 0, N, 0, 4096, 0, S, 0, K }; memcpy(o, t, 18); }
    else { uint16_t t[9] = { 4096, 0, 0, 0, K, N, 0, S, K }; memcpy(o, t, 18); }
    memcpy(rr_ptr(m), o, 18);
    c->r[2] = axis == 2 ? 4096u : (uint32_t)k;
    c->r[3] = axis == 1 ? 4096u : (uint32_t)-s;
}

#ifndef ROT_CHECK
#ifndef ROT_AB
#define ROT_AB 1
#endif
volatile int rot_native = ROT_AB;
void F_800901C0_orig(R3K *c);
void F_80090290_orig(R3K *c);
void F_8006DEFC_orig(R3K *c);
void F_8006DF68_orig(R3K *c);
void F_8006DFD4_orig(R3K *c);
GL_FN void hle_Rsin(R3K *c) { if (rot_native) rsin_hle(c); else F_800901C0_orig(c); }
GL_FN void hle_Rcos(R3K *c) { if (rot_native) rcos_hle(c); else F_80090290_orig(c); }
GL_FN void hle_RotZ(R3K *c) { if (rot_native) rotm(c, 2); else F_8006DEFC_orig(c); }
GL_FN void hle_RotY(R3K *c) { if (rot_native) rotm(c, 1); else F_8006DF68_orig(c); }
GL_FN void hle_RotX(R3K *c) { if (rot_native) rotm(c, 0); else F_8006DFD4_orig(c); }
#else

void F_800901C0_orig(R3K *c);
void F_80090290_orig(R3K *c);
void F_8006DEFC_orig(R3K *c);
void F_8006DF68_orig(R3K *c);
void F_8006DFD4_orig(R3K *c);
void panel_line(int y, const char *t);
static void rot_sweep(R3K *c)
{
    static int done;
    static R3K s, o;
    if (done) return;
    done = 1;
    uint32_t m = c->r[4], n = 0, bad = 0, bad_a = 0, bad_w = 0;
    uint8_t keep[20], mo[20];
    memcpy(keep, rr_ptr(m), 20);
    s = *c;
    static const uint32_t extra[] = { 0x7FFFFFFFu, 0x80000000u, 0x80000001u, 0xFFFFF000u, 0x12345678u, 0x87654321u };
    for (int k = -9000; k < 9000 + 6; k++) {
        uint32_t ang = k < 9000 ? (uint32_t)k : extra[k - 9000];
        for (int f = 0; f < 5; f++) {
            static void (*const orig[5])(R3K *) = { F_800901C0_orig, F_80090290_orig, F_8006DFD4_orig, F_8006DF68_orig, F_8006DEFC_orig };
            *c = s; c->r[4] = f < 2 ? ang : m; c->r[5] = ang;
            memset(rr_ptr(m), 0xA5, 20);
            orig[f](c);
            o = *c; memcpy(mo, rr_ptr(m), 20);
            *c = s; c->r[4] = f < 2 ? ang : m; c->r[5] = ang;
            memset(rr_ptr(m), 0xA5, 20);
            if (f == 0) rsin_hle(c); else if (f == 1) rcos_hle(c); else rotm(c, f - 2);
            n++;
            uint32_t w = 0;
            if (o.r[2] != c->r[2]) w |= 1;
            if (f >= 2 && o.r[3] != c->r[3]) w |= 2;
            if (o.r[4] != c->r[4]) w |= 4;
            if (o.r[1] != c->r[1]) w |= 8;
            if (memcmp(mo, rr_ptr(m), 20)) w |= 16;
            if (w) { if (!bad) bad_a = ang | (uint32_t)f << 28; bad++; bad_w |= w << (5 * f); }
        }
    }
    *c = s;
    memcpy(rr_ptr(m), keep, 20);
    char b[40];
    snprintf(b, sizeof b, "rot %lu bad %lu w%lX a%lX", (unsigned long)n, (unsigned long)bad, (unsigned long)bad_w, (unsigned long)bad_a);
    printf("%s\n", b);
    panel_line(18, b);
}
void hle_Rsin(R3K *c) { F_800901C0_orig(c); }
void hle_Rcos(R3K *c) { F_80090290_orig(c); }
void hle_RotZ(R3K *c) { rot_sweep(c); F_8006DEFC_orig(c); }
void hle_RotY(R3K *c) { rot_sweep(c); F_8006DF68_orig(c); }
void hle_RotX(R3K *c) { rot_sweep(c); F_8006DFD4_orig(c); }
#endif

#ifndef GTELIB_CHECK
#ifndef GL_AB
#define GL_AB 1
#endif
volatile int gl_native = GL_AB;
void F_80090A40_orig(R3K *c);
void F_80090B50_orig(R3K *c);
GL_FN void hle_MulMatrix(R3K *c) { if (gl_native) mulmat(c, 0); else F_80090A40_orig(c); }
GL_FN void hle_MulMatrix2(R3K *c) { if (gl_native) mulmat(c, 1); else F_80090B50_orig(c); }
#else

void F_80090A40_orig(R3K *c);
void F_80090B50_orig(R3K *c);
uint32_t gl_calls, gl_bad, gl_bad_what;
static void gl_check(R3K *c, void (*orig)(R3K *), int into_m1)
{
    static R3K s;
    uint32_t a0 = c->r[4], a1 = c->r[5];
    uint8_t ma[20], mb[20], na[20], nb[20];
    memcpy(ma, rr_ptr(a0), 20); memcpy(mb, rr_ptr(a1), 20);
    s = *c;
    orig(c);
    memcpy(na, rr_ptr(a0), 20); memcpy(nb, rr_ptr(a1), 20);
    R3K o = *c;
    *c = s;
    memcpy(rr_ptr(a0), ma, 20); memcpy(rr_ptr(a1), mb, 20);
    mulmat(c, into_m1);
    gl_calls++;
    uint32_t what = 0;
    if (memcmp(na, rr_ptr(a0), 20) || memcmp(nb, rr_ptr(a1), 20)) what |= 1;
    if (memcmp(o.gte_d, c->gte_d, sizeof o.gte_d)) what |= 2;
    if (memcmp(o.gte_c, c->gte_c, sizeof o.gte_c)) what |= 4;
    if (o.r[2] != c->r[2]) what |= 8;
    if (what) { gl_bad++; gl_bad_what |= what; }
}
void hle_MulMatrix(R3K *c) { gl_check(c, F_80090A40_orig, 0); }
void hle_MulMatrix2(R3K *c) { gl_check(c, F_80090B50_orig, 1); }
#endif

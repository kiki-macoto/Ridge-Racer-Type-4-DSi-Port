#pragma GCC optimize ("-fwrapv", "-fno-strict-aliasing")
#include <nds.h>
#include <string.h>
#include "rr.h"

void F_8005F0CC_orig(R3K *c);
static void model3_run(R3K *c)
{
    uint32_t t; int b; (void)t; (void)b;
    const uint32_t ra0 = c->r[31]; (void)ra0;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    R[15] = R[5] & 0xFFFFu;
    R[15] = R[15] << 3;
    R[14] = 0x800A0000u;
    R[14] = R[14] | 0x1F54u;
    R[25] = R[14] + R[15];
    R[10] = MR32((R[25] + 0x0u));
    R[11] = MR32((R[25] + 0x4u));
    R[5] = R[5] >> 16;
    R[6] = MR32((R[4] + 0x0u));
    R[8] = MR32((R[4] + 0x74u));
    R[9] = MR32((R[4] + 0x54u));
    R[12] = MR32((R[4] + 0x60u));
    R[13] = MR32((R[4] + 0x4u));
    R[14] = MR32((R[4] + 0x98u));
    R[13] = R[13] + 0x200u;
    R[13] = R[13] + R[14];
L_8005F10C:;
    R[14] = MR32((R[8] + 0x0u));
    R[24] = MR32((R[8] + 0x4u));
    R[15] = R[14] >> 16;
    R[14] = R[14] & 0xFFFFu;
    R[25] = R[24] >> 16;
    R[24] = R[24] & 0xFFFFu;
    R[14] = R[14] << 3;
    R[15] = R[15] << 3;
    R[24] = R[24] << 3;
    R[14] = R[14] + R[9];
    R[15] = R[15] + R[9];
    R[24] = R[24] + R[9];
    c->gte_d[0] = MR32((R[14] + 0x0u));
    c->gte_d[1] = MR32((R[14] + 0x4u));
    c->gte_d[2] = MR32((R[15] + 0x0u));
    c->gte_d[3] = MR32((R[15] + 0x4u));
    c->gte_d[4] = MR32((R[24] + 0x0u));
    c->gte_d[5] = MR32((R[24] + 0x4u));
    R[25] = R[25] << 3;
    gte_cmd(c, 0x280030u);
    R[3] = MR32((R[4] + 0x64u));
    R[25] = R[25] + R[9];
    gte_cmd(c, 0x1400006u);
    b = R[3] != 0u;
    R[2] = c->gte_d[24];
    if (b) { goto L_8005F180; }
    b = (int32_t)R[2] > 0;
    if (b) { goto L_8005F188; }
    goto L_8005F280;
L_8005F180:;
    b = (int32_t)R[2] >= 0;
    MW32((R[4] + 0x88u), c->gte_d[12]);
    if (b) { goto L_8005F280; }
    goto L_8005F18C;
L_8005F188:;
    MW32((R[4] + 0x88u), c->gte_d[12]);
L_8005F18C:;
    MW32((R[4] + 0x8Cu), c->gte_d[13]);
    MW32((R[4] + 0x90u), c->gte_d[14]);
    c->gte_d[0] = MR32((R[25] + 0x0u));
    c->gte_d[1] = MR32((R[25] + 0x4u));
    R[2] = (uint32_t)MR16S((R[4] + 0x70u));
    gte_cmd(c, 0x180001u);
    R[3] = (uint32_t)MR16S((R[4] + 0x6Cu));
    R[14] = (uint32_t)MR16S((R[4] + 0x88u));
    R[15] = (uint32_t)MR16S((R[4] + 0x8Cu));
    MW32((R[4] + 0x94u), c->gte_d[14]);
    R[24] = (uint32_t)MR16S((R[4] + 0x90u));
    gte_cmd(c, 0x168002Eu);
    R[25] = (uint32_t)MR16S((R[4] + 0x94u));
    R[7] = (c->gte_d[7] & 0xFFFFu);
    R[1] = ((int32_t)R[2] < (int32_t)R[14]);
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[15]);
    if (b) { goto L_8005F1E4; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[24]);
    if (b) { goto L_8005F1E4; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[25]);
    if (b) { goto L_8005F1E4; }
    b = R[1] != 0u;
    R[1] = ((int32_t)R[14] < (int32_t)R[3]);
    if (b) { goto L_8005F280; }
    goto L_8005F1E8;
L_8005F1E4:;
    R[1] = ((int32_t)R[14] < (int32_t)R[3]);
L_8005F1E8:;
    b = R[1] == 0u;
    R[1] = ((int32_t)R[15] < (int32_t)R[3]);
    if (b) { goto L_8005F204; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[24] < (int32_t)R[3]);
    if (b) { goto L_8005F204; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[25] < (int32_t)R[3]);
    if (b) { goto L_8005F204; }
    b = R[1] != 0u;
    R[2] = (uint32_t)MR16S((R[4] + 0x72u));
    if (b) { goto L_8005F280; }
    goto L_8005F208;
L_8005F204:;
    R[2] = (uint32_t)MR16S((R[4] + 0x72u));
L_8005F208:;
    R[3] = (uint32_t)MR16S((R[4] + 0x6Eu));
    R[14] = (uint32_t)MR16S((R[4] + 0x8Au));
    R[15] = (uint32_t)MR16S((R[4] + 0x8Eu));
    R[24] = (uint32_t)MR16S((R[4] + 0x92u));
    R[25] = (uint32_t)MR16S((R[4] + 0x96u));
    R[1] = ((int32_t)R[2] < (int32_t)R[14]);
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[15]);
    if (b) { goto L_8005F23C; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[24]);
    if (b) { goto L_8005F23C; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[2] < (int32_t)R[25]);
    if (b) { goto L_8005F23C; }
    b = R[1] != 0u;
    R[1] = ((int32_t)R[14] < (int32_t)R[3]);
    if (b) { goto L_8005F280; }
    goto L_8005F240;
L_8005F23C:;
    R[1] = ((int32_t)R[14] < (int32_t)R[3]);
L_8005F240:;
    b = R[1] == 0u;
    R[1] = ((int32_t)R[15] < (int32_t)R[3]);
    if (b) { goto L_8005F25C; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[24] < (int32_t)R[3]);
    if (b) { goto L_8005F25C; }
    b = R[1] == 0u;
    R[1] = ((int32_t)R[25] < (int32_t)R[3]);
    if (b) { goto L_8005F25C; }
    b = R[1] != 0u;
    R[7] = (uint32_t)((int32_t)R[7] >> (R[12] & 31));
    if (b) { goto L_8005F280; }
    goto L_8005F260;
L_8005F25C:;
    R[7] = (uint32_t)((int32_t)R[7] >> (R[12] & 31));
L_8005F260:;
    R[2] = R[7] + 0xFFFFFFFFu;
    R[2] = (R[2] < 0x1BFu);
    b = R[2] == 0u;
    R[14] = MR32((R[4] + 0x88u));
    if (b) { goto L_8005F280; }
    R[15] = MR32((R[4] + 0x8Cu));
    R[24] = MR32((R[4] + 0x90u));
    t = R[10];
    R[25] = MR32((R[4] + 0x94u));
    if (t == 0x8005F50Cu) goto L_8005F50C;
    memcpy(c->r, R, sizeof R); rr_jump(c, t); return;
L_8005F280:;
    R[5] = R[5] + 0xFFFFFFFFu;
    b = R[5] != 0u;
    R[8] = R[8] + R[11];
    if (b) { RR_LOOP_CHECK(0x8005F284u); goto L_8005F10C; }
    MW32((R[4] + 0x74u), R[8]);
    MW32((R[4] + 0x0u), R[6]);
    t = R[31];
    memcpy(c->r, R, sizeof R);
    if (t != ra0) c->ret_to = t; return;
L_8005F50C:;
    MW32((R[6] + 0x8u), R[14]);
    MW32((R[6] + 0x14u), R[15]);
    MW32((R[6] + 0x20u), R[24]);
    MW32((R[6] + 0x2Cu), R[25]);
    R[2] = MR32((R[4] + 0x58u));
    R[14] = MR32((R[8] + 0x8u));
    R[24] = MR32((R[8] + 0xCu));
    R[15] = R[14] >> 16;
    R[14] = R[14] & 0xFFFFu;
    R[25] = R[24] >> 16;
    R[24] = R[24] & 0xFFFFu;
    R[14] = R[14] << 3;
    R[15] = R[15] << 3;
    R[24] = R[24] << 3;
    R[25] = R[25] << 3;
    R[14] = R[14] + R[2];
    R[15] = R[15] + R[2];
    R[24] = R[24] + R[2];
    R[25] = R[25] + R[2];
    R[2] = 0x3C800000u;
    R[2] = R[2] | 0x8080u;
    R[3] = MR32((R[4] + 0x7Cu));
    c->gte_d[0] = MR32((R[14] + 0x0u));
    c->gte_d[1] = MR32((R[14] + 0x4u));
    c->gte_d[2] = MR32((R[15] + 0x0u));
    c->gte_d[3] = MR32((R[15] + 0x4u));
    c->gte_d[4] = MR32((R[24] + 0x0u));
    c->gte_d[5] = MR32((R[24] + 0x4u));
    c->gte_d[6] = R[2];
    b = R[3] != 0u;
    R[14] = MR32((R[8] + 0x10u));
    if (b) { goto L_8005F618; }
    gte_cmd(c, 0xD80420u);
    R[24] = MR32((R[4] + 0x78u));
    R[15] = MR32((R[8] + 0x14u));
    R[14] = R[14] + R[24];
    R[24] = MR32((R[8] + 0x18u));
    MW32((R[6] + 0xCu), R[14]);
    MW32((R[6] + 0x18u), R[15]);
    R[14] = R[24] & 0xFFFFu;
    R[15] = R[24] >> 16;
    MW16((R[6] + 0x24u), R[14]);
    MW16((R[6] + 0x30u), R[15]);
    R[2] = (uint32_t)MR8S((R[8] + 0x1Du));
    R[1] = 0xC000000u;
    R[7] = R[7] + R[2];
    R[7] = R[7] << 2;
    R[7] = R[7] + R[13];
    R[14] = R[6] << 8;
    R[2] = MR32((R[7] + 0x0u));
    R[14] = R[14] >> 8;
    MW32((R[7] + 0x0u), R[14]);
    R[2] = R[2] | R[1];
    R[14] = c->gte_d[20];
    MW32((R[6] + 0x10u), c->gte_d[21]);
    MW32((R[6] + 0x1Cu), c->gte_d[22]);
    c->gte_d[0] = MR32((R[25] + 0x0u));
    c->gte_d[1] = MR32((R[25] + 0x4u));
    MW32((R[6] + 0x0u), R[2]);
    gte_cmd(c, 0xC8041Eu);
    R[14] = R[14] << 8;
    R[14] = R[14] >> 8;
    R[15] = 0x3C000000u;
    R[14] = R[14] | R[15];
    MW32((R[6] + 0x4u), R[14]);
    MW32((R[6] + 0x28u), c->gte_d[22]);
    goto L_8005F6D8;
L_8005F618:;
    gte_cmd(c, 0x4A6412u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0x138041Cu);
    gte_cmd(c, 0x4AE412u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0x138041Cu);
    gte_cmd(c, 0x4B6412u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0x138041Cu);
    MW32((R[6] + 0x4u), c->gte_d[20]);
    MW32((R[6] + 0x10u), c->gte_d[21]);
    MW32((R[6] + 0x1Cu), c->gte_d[22]);
    c->gte_d[0] = MR32((R[25] + 0x0u));
    c->gte_d[1] = MR32((R[25] + 0x4u));
    gte_cmd(c, 0x4A6412u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0xA80428u);
    gte_cmd(c, 0x138041Cu);
    MW32((R[6] + 0x28u), c->gte_d[22]);
    R[14] = MR32((R[8] + 0x10u));
    R[24] = MR32((R[4] + 0x78u));
    R[15] = MR32((R[8] + 0x14u));
    R[14] = R[14] + R[24];
    R[24] = MR32((R[8] + 0x18u));
    MW32((R[6] + 0xCu), R[14]);
    MW32((R[6] + 0x18u), R[15]);
    R[14] = R[24] & 0xFFFFu;
    R[15] = R[24] >> 16;
    MW16((R[6] + 0x24u), R[14]);
    MW16((R[6] + 0x30u), R[15]);
    R[2] = (uint32_t)MR8S((R[8] + 0x1Du));
    R[1] = 0xC000000u;
    R[7] = R[7] + R[2];
    R[7] = R[7] << 2;
    R[7] = R[7] + R[13];
    R[14] = R[6] << 8;
    R[2] = MR32((R[7] + 0x0u));
    R[14] = R[14] >> 8;
    MW32((R[7] + 0x0u), R[14]);
    R[2] = R[2] | R[1];
    MW32((R[6] + 0x0u), R[2]);
L_8005F6D8:;
    R[6] = R[6] + 0x34u;
    R[5] = R[5] + 0xFFFFFFFFu;
    b = R[5] != 0u;
    R[8] = R[8] + 0x20u;
    if (b) { RR_LOOP_CHECK(0x8005F6E0u); goto L_8005F10C; }
    MW32((R[4] + 0x74u), R[8]);
    MW32((R[4] + 0x0u), R[6]);
    t = R[31];
    memcpy(c->r, R, sizeof R);
    if (t != ra0) c->ret_to = t; return;
}

#ifndef M3_AB
#define M3_AB 1
#endif
#ifndef M3F_AB
#define M3F_AB 1
#endif
#ifndef M6_AB
#define M6_AB 1
#endif
#ifndef M3C_AB
#define M3C_AB 1
#endif
volatile int m3_native = M3_AB;
volatile int m3_fast = M3F_AB;
void model3_fast(R3K *c);
static void model3(R3K *c)
{
    if (m3_fast && (M3C_AB || mr32_i(c->r[4] + 0x7C) == 0)) model3_fast(c);
    else model3_run(c);
}
#ifndef M3_CHECK
#ifdef M3_PROF
uint32_t m3p_t[8], m3p_n[8];
#endif
void hle_ModelType(R3K *c)
{
#ifdef M3_PROF
    uint32_t ty = c->r[5] & 7, t0 = hw_sysclk(); m3p_n[ty] += c->r[5] >> 16;
#endif
    if (m3_native && (c->r[5] & 0xFFFF) == 7) model3(c);
    else if (M6_AB && m3_fast && (c->r[5] & 0xFFFF) == 6) model3_fast(c);
    else F_8005F0CC_orig(c);
#ifdef M3_PROF
    if (c->jump_to) rr_resolve(c);
    m3p_t[ty] += hw_sysclk() - t0;
#endif
}
#else

uint32_t m3_calls, m3_bad, m3_rm, m3_gd, m3_gc, m3_off, m3_va, m3_vb, m3_fastn;
void m3_check_print(void)
{
    printf("m3 %lu bad %lu fast %lu r%lX gd%lX gc%lX @%lX %lX/%lX\n", m3_calls, m3_bad, m3_fastn, m3_rm, m3_gd, m3_gc, m3_off, m3_va, m3_vb);
}
void hle_ModelType(R3K *c)
{
    int ty = c->r[5] & 0xFFFF;
    if (ty != 7 && !(ty == 6 && M6_AB)) { F_8005F0CC_orig(c); return; }
    uint32_t a0 = c->r[4], ot = mr32_i(a0 + 4) + 512 + mr32_i(a0 + 0x98);
    uint32_t a[4] = { 0x1F800000, mr32_i(a0), ot - 0x400, a0 }, n[4] = { 0x400, 0x8000, 0x1800, 0x100 };
    static uint8_t s[0xA000], o[0xA000];
    static R3K sc, oc;
    uint8_t *p[4];
    for (int i = 0; i < 4; i++) {
        p[i] = rr_ptr(a[i]);
        uint8_t *e = rr_ptr(a[i] + n[i] - 1);
        if (!p[i] || !e || e - p[i] != (int)n[i] - 1) { if (ty == 7) model3(c); else model3_fast(c); return; }
    }
    m3_calls++;
    if (ty == 6) m3_fastn++;
    sc = *c;
    for (int i = 0, x = 0; i < 4; x += n[i], i++) memcpy(s + x, p[i], n[i]);
    F_8005F0CC_orig(c);
    if (c->jump_to) rr_resolve(c);
    oc = *c;
    for (int i = 0, x = 0; i < 4; x += n[i], i++) memcpy(o + x, p[i], n[i]);
    *c = sc;
    for (int i = 0, x = 0; i < 4; x += n[i], i++) memcpy(p[i], s + x, n[i]);
    if (ty == 7) model3(c); else model3_fast(c);
    if (c->jump_to) rr_resolve(c);
    int bad = 0, first = !m3_bad;
    for (int i = 1; i < 32; i++) if (oc.r[i] != c->r[i]) { m3_rm |= 1u << i; bad = 1; }
    for (int i = 0; i < 32; i++) {
        if (oc.gte_d[i] != c->gte_d[i]) { m3_gd |= 1u << i; bad = 1; }
        if (i != 31 && oc.gte_c[i] != c->gte_c[i]) { m3_gc |= 1u << i; bad = 1; }
    }
    for (int i = 0, x = 0; i < 4; x += n[i], i++)
        for (uint32_t j = 0; j < n[i]; j++)
            if (o[x + j] != p[i][j]) { if (first) { m3_off = a[i] + j; m3_va = o[x + j]; m3_vb = p[i][j]; } bad = 1; goto done; }
done:
    if (bad) m3_bad++;
}
#endif

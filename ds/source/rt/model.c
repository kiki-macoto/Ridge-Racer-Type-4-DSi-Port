#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "rr.h"

#define SMUL_(xy) static inline __attribute__((always_inline)) int32_t __smul##xy(int32_t a, int32_t b) \
    { int32_t r; __asm__("smul" #xy " %0, %1, %2" : "=r"(r) : "r"(a), "r"(b)); return r; }
#define SMLA_(xy) static inline __attribute__((always_inline)) int32_t __smla##xy(int32_t a, int32_t b, int32_t acc) \
    { int32_t r; __asm__("smla" #xy " %0, %1, %2, %3" : "=r"(r) : "r"(a), "r"(b), "r"(acc)); return r; }
SMUL_(bb) SMUL_(tb) SMLA_(bb) SMLA_(tt) SMLA_(tb) SMLA_(bt)
#undef SMUL_
#undef SMLA_

#define MODEL_HOT ARM_CODE ITCM_CODE
#define HELPER MODEL_HOT __attribute__((noinline)) static

enum { R11R12, R13R21, R22R23, R31R32, R33, TRX, TRY, TRZ, L11L12, L13L21, L22L23, L31L32, L33,
       RBK, GBK, BBK, LR1LR2, LR3LG1, LG2LG3, LB1LB2, LB3, RFC, GFC, BFC, OFX, OFY, H, DQA, DQB,
       ZSF3, ZSF4, FLAG };
#define LO(v) ((int32_t)(int16_t)((v) & 0xFFFF))
#define HI(v) ((int32_t)(int16_t)((uint32_t)(v) >> 16))

#ifndef SUBCUT
#define SUBCUT 1
#endif
volatile int subcut = SUBCUT;
volatile int subcut_k = SUBCUT;
static inline __attribute__((always_inline)) int32_t clampi(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

#ifdef UNR_DTCM
DTCM_BSS static uint8_t unr[260];
#else
static uint8_t unr[257];
#endif
#ifdef CODE_PAD
#define PAD_S2(x) #x
#define PAD_S(x) PAD_S2(x)
__attribute__((noinline)) static void code_pad(void) { __asm__ volatile(".space " PAD_S(CODE_PAD)); }
#endif
static void unr_init(void)
{
#ifdef CODE_PAD
    code_pad();
#endif
    for (int i = 0; i < 257; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr[i] = (uint8_t)(v < 0 ? 0 : v);
    }
}
static inline uint32_t gdiv(uint32_t h, uint32_t sz)
{
    if (h >= sz * 2) return 0x1FFFF;
    int z = __builtin_clz(sz) - 16;
    uint64_t n = (uint64_t)h << z;
    uint32_t d = sz << z;
    uint32_t u = unr[(d - 0x7FC0) >> 7] + 0x101;
    d = (uint32_t)((0x2000080 - (uint64_t)d * u) >> 8);
    d = (uint32_t)((0x0000080 + (uint64_t)d * u) >> 8);
    uint64_t r = (n * d + 0x8000) >> 16;
    return r > 0x1FFFF ? 0x1FFFF : (uint32_t)r;
}

typedef struct {
    int32_t r[9], tx, ty, tz, ofx, ofy;
    int32_t l[9], lc[9], bk[3];
    uint32_t h, zsf4, rgbc;
    uint32_t rk[5];
    int small;
    uint32_t lk[5], ck[5];
    int lsmall, csmall;
} Gte;

static inline __attribute__((always_inline)) void rot3(const Gte *g, uint32_t xy, uint32_t zw, int32_t *m1, int32_t *m2, int32_t *m3)
{
    if (g->small) {
        const uint32_t *rk = g->rk;
        int32_t s1 = __smlabb((int32_t)rk[1], (int32_t)zw, __smlatt((int32_t)rk[0], (int32_t)xy, __smulbb((int32_t)rk[0], (int32_t)xy)));
        int32_t s2 = __smlatb((int32_t)rk[2], (int32_t)zw, __smlabt((int32_t)rk[2], (int32_t)xy, __smultb((int32_t)rk[1], (int32_t)xy)));
        int32_t s3 = __smlabb((int32_t)rk[4], (int32_t)zw, __smlatt((int32_t)rk[3], (int32_t)xy, __smulbb((int32_t)rk[3], (int32_t)xy)));
        *m1 = (int32_t)((uint32_t)g->tx + (uint32_t)(s1 >> 12));
        *m2 = (int32_t)((uint32_t)g->ty + (uint32_t)(s2 >> 12));
        *m3 = (int32_t)((uint32_t)g->tz + (uint32_t)(s3 >> 12));
        return;
    }
    int32_t vx = LO(xy), vy = HI(xy), vz = LO(zw);
    *m1 = (int32_t)((((int64_t)g->tx << 12) + (int64_t)g->r[0] * vx + (int64_t)g->r[1] * vy + (int64_t)g->r[2] * vz) >> 12);
    *m2 = (int32_t)((((int64_t)g->ty << 12) + (int64_t)g->r[3] * vx + (int64_t)g->r[4] * vy + (int64_t)g->r[5] * vz) >> 12);
    *m3 = (int32_t)((((int64_t)g->tz << 12) + (int64_t)g->r[6] * vx + (int64_t)g->r[7] * vy + (int64_t)g->r[8] * vz) >> 12);
}

static inline __attribute__((always_inline)) void llm3(const Gte *g, uint32_t xy, uint32_t zw, int32_t v[3])
{
    if (g->lsmall) {
        const uint32_t *k = g->lk;
        v[0] = __smlabb((int32_t)k[1], (int32_t)zw, __smlatt((int32_t)k[0], (int32_t)xy, __smulbb((int32_t)k[0], (int32_t)xy))) >> 12;
        v[1] = __smlatb((int32_t)k[2], (int32_t)zw, __smlabt((int32_t)k[2], (int32_t)xy, __smultb((int32_t)k[1], (int32_t)xy))) >> 12;
        v[2] = __smlabb((int32_t)k[4], (int32_t)zw, __smlatt((int32_t)k[3], (int32_t)xy, __smulbb((int32_t)k[3], (int32_t)xy))) >> 12;
        return;
    }
    int32_t vx = LO(xy), vy = HI(xy), vz = LO(zw);
    for (int i = 0; i < 3; i++)
        v[i] = (int32_t)(((int64_t)g->l[i * 3] * vx + (int64_t)g->l[i * 3 + 1] * vy + (int64_t)g->l[i * 3 + 2] * vz) >> 12);
}

static inline __attribute__((always_inline)) void cc3(const Gte *g, const int32_t ir[3], int32_t a[3])
{
    if (g->csmall) {
        const uint32_t *k = g->ck;
        int32_t s0 = __smlabb((int32_t)k[1], ir[2], __smlatb((int32_t)k[0], ir[1], __smulbb((int32_t)k[0], ir[0])));
        int32_t s1 = __smlatb((int32_t)k[2], ir[2], __smlabb((int32_t)k[2], ir[1], __smultb((int32_t)k[1], ir[0])));
        int32_t s2 = __smlabb((int32_t)k[4], ir[2], __smlatb((int32_t)k[3], ir[1], __smulbb((int32_t)k[3], ir[0])));
        a[0] = (int32_t)((uint32_t)g->bk[0] + (uint32_t)(s0 >> 12));
        a[1] = (int32_t)((uint32_t)g->bk[1] + (uint32_t)(s1 >> 12));
        a[2] = (int32_t)((uint32_t)g->bk[2] + (uint32_t)(s2 >> 12));
        return;
    }
    for (int i = 0; i < 3; i++)
        a[i] = (int32_t)((((int64_t)g->bk[i] << 12) + (int64_t)g->lc[i * 3] * ir[0] + (int64_t)g->lc[i * 3 + 1] * ir[1] + (int64_t)g->lc[i * 3 + 2] * ir[2]) >> 12);
}
static void unpack(const uint32_t *k, int base, int32_t m[9])
{
    m[0] = LO(k[base]); m[1] = HI(k[base]); m[2] = LO(k[base + 1]); m[3] = HI(k[base + 1]);
    m[4] = LO(k[base + 2]); m[5] = HI(k[base + 2]); m[6] = LO(k[base + 3]); m[7] = HI(k[base + 3]);
    m[8] = LO(k[base + 4]);
}

HELPER uint32_t rtp(const Gte *g, uint32_t xy, uint32_t zw, uint32_t *sz)
{
    int32_t m1, m2, m3;
    rot3(g, xy, zw, &m1, &m2, &m3);
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    uint32_t z = (uint32_t)clampi(m3, 0, 0xFFFF);
    *sz = z;
    uint32_t n = gdiv(g->h, z);
    int32_t sx = (int32_t)(((int64_t)n * i1 + g->ofx) >> 16), sy = (int32_t)(((int64_t)n * i2 + g->ofy) >> 16);
    sx = clampi(sx, -0x400, 0x3FF); sy = clampi(sy, -0x400, 0x3FF);
    return (uint32_t)(sx & 0xFFFF) | (uint32_t)sy << 16;
}

static inline __attribute__((always_inline)) int32_t nclip(uint32_t a, uint32_t b, uint32_t e)
{
    int32_t x0 = LO(a), y0 = HI(a), x1 = LO(b), y1 = HI(b), x2 = LO(e), y2 = HI(e);
#ifndef NCLIP_OLD

    uint32_t r = (uint32_t)x0 * (uint32_t)(y1 - y2) + (uint32_t)x1 * (uint32_t)(y2 - y0) + (uint32_t)x2 * (uint32_t)(y0 - y1);
    return (int32_t)r;
#else
    return (int32_t)((int64_t)x0 * y1 + (int64_t)x1 * y2 + (int64_t)x2 * y0 - (int64_t)x0 * y2 - (int64_t)x1 * y0 - (int64_t)x2 * y1);
#endif
}

HELPER uint32_t light(const Gte *g, uint32_t xy, uint32_t zw)
{
    int32_t ir[3], lv[3], ac[3];
    llm3(g, xy, zw, lv);
    for (int i = 0; i < 3; i++) {
        int32_t v = clampi(lv[i], 0, 0x7FFF);
        v = clampi((v * v) >> 12, 0, 0x7FFF);
        ir[i] = clampi((v * v) >> 12, 0, 0x7FFF);
    }
    cc3(g, ir, ac);
    uint32_t out = g->rgbc & 0xFF000000u;
    for (int i = 0; i < 3; i++) {
        int32_t a = clampi(ac[i], 0, 0x7FFF);
        int32_t m = (int32_t)((((int64_t)((g->rgbc >> (8 * i)) & 0xFF) * a) << 4) >> 12);
        out |= (uint32_t)clampi(m >> 4, 0, 255) << (8 * i);
    }
    return out;
}

HELPER uint32_t light_a(const Gte *g, uint32_t xy, uint32_t zw, uint32_t *a2)
{
    int32_t ir[3], a[3], lv[3];
    llm3(g, xy, zw, lv);
    for (int i = 0; i < 3; i++) {
        int32_t v = clampi(lv[i], 0, 0x7FFF);
        v = clampi((v * v) >> 12, 0, 0x7FFF);
        ir[i] = clampi((v * v) >> 12, 0, 0x7FFF);
    }
    cc3(g, ir, a);
    for (int i = 0; i < 3; i++) a[i] = clampi(a[i], 0, 0x7FFF);
    *a2 = (uint32_t)a[2];
    return (uint32_t)a[0] | (uint32_t)a[1] << 16;
}

static inline __attribute__((always_inline)) uint32_t light_rgbc(uint32_t a01, uint32_t a2, uint32_t rgbc)
{
    uint32_t r = ((rgbc & 0xFF) * (a01 & 0xFFFF)) >> 12, gg = (((rgbc >> 8) & 0xFF) * (a01 >> 16)) >> 12;
    uint32_t b = (((rgbc >> 16) & 0xFF) * a2) >> 12;
    return (rgbc & 0xFF000000u) | (r > 255 ? 255 : r) | (gg > 255 ? 255 : gg) << 8 | (b > 255 ? 255 : b) << 16;
}

HELPER uint32_t env_uv(const Gte *g, uint32_t xy, uint32_t zw, int vs)
{
    int32_t m1, m2;
    if (g->small) {
        const uint32_t *rk = g->rk;
        m1 = __smlabb((int32_t)rk[1], (int32_t)zw, __smlatt((int32_t)rk[0], (int32_t)xy, __smulbb((int32_t)rk[0], (int32_t)xy))) >> 12;
        m2 = __smlatb((int32_t)rk[2], (int32_t)zw, __smlabt((int32_t)rk[2], (int32_t)xy, __smultb((int32_t)rk[1], (int32_t)xy))) >> 12;
    } else {
        int32_t vx = LO(xy), vy = HI(xy), vz = LO(zw);
        m1 = (int32_t)(((int64_t)g->r[0] * vx + (int64_t)g->r[1] * vy + (int64_t)g->r[2] * vz) >> 12);
        m2 = (int32_t)(((int64_t)g->r[3] * vx + (int64_t)g->r[4] * vy + (int64_t)g->r[5] * vz) >> 12);
    }
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    uint32_t u = (uint32_t)((i1 >> 6) + 192), v = (uint32_t)((i2 >> (vs & 31)) + 192);
    return v << 8 | u;
}

static inline __attribute__((always_inline)) uint8_t *PTR(uint32_t a)
{
    return (a & 0x1FFFFFFF) < 0x800000 ? rr_ram + (a & 0x1FFFFF) : rr_scratch + (a & 0x3FF);
}
#define R32(a) (*(uint32_t *)PTR(a))
#define W32(a, v) (*(uint32_t *)PTR(a) = (v))
#define W8(a, v) (*PTR(a) = (uint8_t)(v))

#ifndef ROT_AB
#define ROT_AB 1
#endif
volatile int rot_fast = ROT_AB;

typedef struct { uint32_t xy, zw, gen, p, sz, n; int e; } VtxC;
#define VC_N 256
static VtxC tvc[VC_N];
static uint32_t vc_gen = 1;
#ifdef DISP_TIME
uint32_t vc_hit, vc_miss;
#endif
static inline void vc_new(void) { if (++vc_gen == 0) { memset(tvc, 0, sizeof tvc); vc_gen = 1; } }
static void gte_load(Gte *g, R3K *c)
{
    vc_new();
    if (!unr[0]) unr_init();
    const uint32_t *k = c->gte_c;
    unpack(k, R11R12, g->r); unpack(k, L11L12, g->l); unpack(k, LR1LR2, g->lc);
    g->tx = (int32_t)k[TRX]; g->ty = (int32_t)k[TRY]; g->tz = (int32_t)k[TRZ];
    g->ofx = (int32_t)k[OFX]; g->ofy = (int32_t)k[OFY];
    g->bk[0] = (int32_t)k[RBK]; g->bk[1] = (int32_t)k[GBK]; g->bk[2] = (int32_t)k[BBK];
    g->h = k[H] & 0xFFFF; g->zsf4 = (uint32_t)LO(k[ZSF4]);
    g->small = rot_fast;
    for (int i = 0; i < 5; i++) g->rk[i] = k[R11R12 + i];
    for (int i = 0; i < 9; i++) if (g->r[i] > 0x2000 || g->r[i] < -0x2000) g->small = 0;
    g->lsmall = g->csmall = rot_fast;
    for (int i = 0; i < 5; i++) { g->lk[i] = k[L11L12 + i]; g->ck[i] = k[LR1LR2 + i]; }
    for (int i = 0; i < 9; i++) {
        if (g->l[i] > 0x2000 || g->l[i] < -0x2000) g->lsmall = 0;
        if (g->lc[i] > 0x2000 || g->lc[i] < -0x2000) g->csmall = 0;
    }
    g->rgbc = c->gte_d[6];
}

#define MC_N 128
#ifdef MC_OFF
#define MC_ON 0
#else
#define MC_ON 1
#endif
typedef struct { uint32_t tag, xy, sz; } VCache;
typedef struct { uint32_t tag, col, etag, env; } NCache;
static VCache vcache[MC_N];
static NCache ncache[MC_N];
static uint32_t mc_gen;
#ifdef MODEL_CHECK
static uint32_t mc_vhit, mc_vmiss, mc_nhit, mc_nmiss;
#define MC_COUNT(x) ((x)++)
#else
#define MC_COUNT(x) ((void)0)
#endif
static inline __attribute__((always_inline)) uint32_t mc_next(void)
{
    mc_gen += 1u << 17;
    if (!mc_gen) { memset(vcache, 0, sizeof vcache); memset(ncache, 0, sizeof ncache); mc_gen = 1u << 17; }
    return mc_gen;
}
static inline __attribute__((always_inline)) uint32_t vrtp(const Gte *g, uint32_t gen, uint32_t off, uint32_t xy, uint32_t zw, uint32_t *sz)
{
    uint32_t t = gen | (off & 0x1FFFF);
    VCache *e = &vcache[off & (MC_N - 1)];
    if (MC_ON && e->tag == t) { MC_COUNT(mc_vhit); *sz = e->sz; return e->xy; }
    MC_COUNT(mc_vmiss);
    uint32_t p = rtp(g, xy, zw, sz);
    e->tag = t; e->xy = p; e->sz = *sz;
    return p;
}
static inline __attribute__((always_inline)) uint32_t nlight(const Gte *g, uint32_t gen, uint32_t off, uint32_t xy, uint32_t zw)
{
    uint32_t t = gen | (off & 0x1FFFF);
    NCache *e = &ncache[off & (MC_N - 1)];
    if (MC_ON && e->tag == t) { MC_COUNT(mc_nhit); return e->col; }
    MC_COUNT(mc_nmiss);
    e->tag = t; e->col = light(g, xy, zw);
    return e->col;
}

static inline __attribute__((always_inline)) uint32_t nenv(const Gte *g, uint32_t gen, uint32_t off, uint32_t xy, uint32_t zw, int vs)
{
    uint32_t t = gen | (off & 0x1FFFF);
    NCache *e = &ncache[off & (MC_N - 1)];
    if (!MC_ON || e->etag != t) { e->etag = t; e->env = env_uv(g, xy, zw, vs); }
    return e->env;
}

static inline __attribute__((always_inline)) uint32_t nlight2(const Gte *g, uint32_t gen, uint32_t off, uint32_t xy, uint32_t zw, uint32_t rgbc)
{
    uint32_t t = gen | (off & 0x1FFFF);
    NCache *e = &ncache[off & (MC_N - 1)];
    if (!MC_ON || e->tag != t) { MC_COUNT(mc_nmiss); e->tag = t; e->col = light_a(g, xy, zw, &e->env); }
    else MC_COUNT(mc_nhit);
    return light_rgbc(e->col, e->env, rgbc);
}

#define RP(a) (rr_ram + ((a) & 0x1FFFFF))
#define RR(a) (*(uint32_t *)RP(a))
#define RW(a, v) (*(uint32_t *)RP(a) = (v))
#define RW8(a, v) (*RP(a) = (uint8_t)(v))
#define RHS(a) ((uint32_t)(int32_t)*(int16_t *)RP(a))
#define WR(o) (*(uint32_t *)(Wp + (o)))
#define WW(o, v) (*(uint32_t *)(Wp + (o)) = (v))
#define WH(o) ((uint32_t)(int32_t)*(int16_t *)(Wp + (o)))

#ifndef ENV_OFF
#define ENV_OFF 1
#endif
volatile uint32_t env_stat[4] = { 0x53564E45u, 0x31504B53u };
#ifdef TP_STAT
static inline uint32_t flags_peek(uint32_t s0) { return *(uint16_t *)(rr_ram + ((s0 + 30) & 0x1FFFFF)); }
#endif

volatile uint32_t cz_dbg[2 + 64] = { 0x5A524143u, 0x31474244u };
static uint32_t cz_n, cz_tz[32], cz_key[32];
static inline void tex_model_mark(uint32_t tpw, uint32_t clw, int32_t tz, int src)
{
    extern volatile uint32_t tex_model_pages;
    tex_model_pages |= 1u << (tpw & 31);
    uint32_t key = (tpw & 31) | (clw & 0xFFFF) << 8 | (uint32_t)src << 31;
    for (uint32_t i = 0; i < cz_n; i++) if (cz_key[i] == key) { if ((uint32_t)tz < cz_tz[i]) cz_tz[i] = (uint32_t)tz; return; }
    if (cz_n < 32) { cz_key[cz_n] = key; cz_tz[cz_n++] = (uint32_t)tz; }
}

#define PL_Z 1200
#define PL_DZ 8
#define PL_FRAMES 30
#define PL_N 16
static uint32_t ph_key[32], ph_tz[32], ph_cnt[32], ph_n;
uint32_t pl_key[PL_N], pl_n, pl_ver;
void tex_model_reset(void) { pl_n = 0; pl_ver++; ph_n = 0; }
void tex_model_frame(void)
{
    for (uint32_t i = 0; i < 32; i++) { cz_dbg[2 + 2 * i] = i < cz_n ? cz_tz[i] : 0; cz_dbg[3 + 2 * i] = i < cz_n ? cz_key[i] : 0; }
    uint32_t nk[32], nt[32], nc[32], nn = 0;
    for (uint32_t i = 0; i < cz_n; i++) {
        uint32_t key = cz_key[i] & 0x7FFFFFFFu, tz = cz_tz[i], c = 0;
        if ((int32_t)tz <= 0 || tz >= PL_Z) continue;
        for (uint32_t j = 0; j < ph_n; j++)
            if (ph_key[j] == key) { int32_t d = (int32_t)(tz - ph_tz[j]); if (d >= -PL_DZ && d <= PL_DZ) c = ph_cnt[j] + 1; break; }
        if (nn < 32) { nk[nn] = key; nt[nn] = tz; nc[nn++] = c; }
    }

    uint32_t zmin = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < nn; i++) if (nc[i] >= PL_FRAMES && nt[i] < zmin) zmin = nt[i];
    for (uint32_t i = 0; i < nn; i++) {
        if (nc[i] < PL_FRAMES || nt[i] > zmin + 2 * PL_DZ) continue;
        uint32_t k = 0;
        while (k < pl_n && pl_key[k] != nk[i]) k++;
        if (k == pl_n && pl_n < PL_N) { pl_key[pl_n++] = nk[i]; pl_ver++; }
    }
    memcpy(ph_key, nk, nn * 4); memcpy(ph_tz, nt, nn * 4); memcpy(ph_cnt, nc, nn * 4); ph_n = nn;
    cz_n = 0;
    { extern void car_near_frame(void); car_near_frame(); }
}

MODEL_HOT static void model_native(R3K *c)
{
    Gte g;
    gte_load(&g, c);
    uint32_t gen = mc_next();
    {
        extern int car_near_tz(int32_t);
        if (__builtin_expect(car_near_tz(g.tz), 0)) { int32_t n_ = (int32_t)c->r[6]; c->r[2] = c->r[4] + (n_ > 0 ? (uint32_t)n_ * 32u : 0); return; }
    }

    uint32_t s0 = c->r[4], w = c->r[5];
    int32_t n = (int32_t)c->r[6];
    uint8_t *Wp = PTR(w);
    uint32_t vbase = WR(0);
    #define VTX(i, dst) do { const uint8_t *p_ = RP(vbase + ((uint32_t)(i) << 3)); WW(dst, *(const uint32_t *)p_); WW((dst) + 4, *(const uint32_t *)(p_ + 4)); } while (0)
    {
        uint32_t a = RR(s0), b = RR(s0 + 4);
        VTX(a & 0xFFFF, 40); VTX((int32_t)a >> 16, 48); VTX(b & 0xFFFF, 56); VTX((int32_t)b >> 16, 64);
    }
    uint32_t s1 = 0xE6000000u, s4 = R32(0x800F2CA8) | s1;
    uint32_t t3 = R32(0x1F800000);
    int sh = (int)(R32(0x1F800060) & 31);
    int vs = (int16_t)mr16_i(R32(0x800AC9FC) + 6) == 240 ? 6 : 7;

    for (; n > 0; n--, s0 += 32) {
        uint32_t a3 = t3 + 108;
        uint32_t x0, z0, x1, z1, x2, z2, x3, z3;
        x0 = WR(40); z0 = WR(44); x1 = WR(48); z1 = WR(52);
        x2 = WR(56); z2 = WR(60); x3 = WR(64); z3 = WR(68);
        uint32_t sz0, sz1, sz2, sz3;
        uint32_t ra = RR(s0), rb = RR(s0 + 4);
        uint32_t p0 = vrtp(&g, gen, ra & 0xFFFF, x0, z0, &sz0), p1 = vrtp(&g, gen, (uint32_t)((int32_t)ra >> 16), x1, z1, &sz1);
        uint32_t p2 = vrtp(&g, gen, rb & 0xFFFF, x2, z2, &sz2);

        uint32_t na = RR(s0 + 32), nb = RR(s0 + 36);
        VTX(na & 0xFFFF, 40);
        WW(28, (uint32_t)nclip(p0, p1, p2));
        WW(80, p0); WW(84, p1); WW(88, p2);
        VTX((int32_t)na >> 16, 48);
        uint32_t p3 = vrtp(&g, gen, (uint32_t)((int32_t)rb >> 16), x3, z3, &sz3);
        VTX(nb & 0xFFFF, 56);
        int32_t otz = clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (sz0 + sz1 + sz2 + sz3)) >> 12), 0, 0xFFFF);
        VTX((int32_t)nb >> 16, 64);
        WW(24, (uint32_t)otz);
        if (otz <= 0) continue;
        otz >>= sh;
        WW(24, (uint32_t)otz);
        if (otz >= 448) continue;
        int32_t nc2 = nclip(p1, p2, p3);
        RW(a3 - 96, p0); RW(a3 - 40, p0); RW(a3 - 84, p1); RW(a3 - 28, p1);
        RW(a3 - 72, p2); RW(a3 - 16, p2);
        WW(32, (uint32_t)nc2);
        if (!((int32_t)WR(28) > 0) && nc2 >= 0) continue;
        WW(92, p3); RW(a3 - 60, p3); RW(a3 - 4, p3);
        {
            int32_t xa = LO(p0), xb = LO(p1), xc = LO(p2), xd = LO(p3);
            if (xa < 0 && xb < 0 && xc < 0 && xd < 0) continue;
            if (xa >= 320 && xb >= 320 && xc >= 320 && xd >= 320) continue;
            int32_t ya = HI(p0), yb = HI(p1), yc = HI(p2), yd = HI(p3);
            if (ya < 0 && yb < 0 && yc < 0 && yd < 0) continue;
            if (ya >= 480 && yb >= 480 && yc >= 480 && yd >= 480) continue;
        }

        uint32_t nw0 = RR(s0 + 8), nw1 = RR(s0 + 12), nbase = WR(4);
        uint32_t q0 = nbase + ((nw0 & 0xFFFF) << 3), q1 = nbase + ((uint32_t)((int32_t)nw0 >> 16) << 3);
        uint32_t q2 = nbase + ((nw1 & 0xFFFF) << 3), q3 = nbase + ((uint32_t)((int32_t)nw1 >> 16) << 3);
        uint32_t n0x = RR(q0), n0z = RR(q0 + 4), n1x = RR(q1), n1z = RR(q1 + 4);
        uint32_t n2x = RR(q2), n2z = RR(q2 + 4);
        uint32_t o0 = nw0 & 0xFFFF, o1 = (uint32_t)((int32_t)nw0 >> 16);
        uint32_t o2 = nw1 & 0xFFFF, o3 = (uint32_t)((int32_t)nw1 >> 16);
        uint32_t c0 = nlight(&g, gen, o0, n0x, n0z);
        WW(72, RR(q3)); WW(76, RR(q3 + 4));
        uint32_t uw0 = RR(s0 + 16), uw1 = RR(s0 + 20);
        tex_model_mark(uw1 >> 16, uw0 >> 16, g.tz, 0);
#ifdef TP_STAT
        { extern volatile uint32_t tp_stat[8]; tp_stat[(flags_peek(s0) & 3) ? 5 : 2] |= 1u << ((uw1 >> 16) & 31); }
#endif
        RW(a3 - 92, uw0 + WR(8)); RW(a3 - 80, uw1);
        uint32_t c1 = nlight(&g, gen, o1, n1x, n1z);
        uint32_t uw2 = RR(s0 + 24);
        RW(a3 - 68, uw2); RW(a3 - 56, (uint32_t)((int32_t)uw2 >> 16));
        uint32_t c2 = nlight(&g, gen, o2, n2x, n2z);
        RW(t3 + 8, c0); RW(t3 + 20, c1); RW(t3 + 32, c2);
        uint32_t ot = WR(20) + ((uint32_t)otz << 2) + ((uint32_t)(int32_t)*(int8_t *)RP(s0 + 29) << 2);
        uint32_t flags = *(uint16_t *)RP(s0 + 30);
        uint32_t n3x = WR(72), n3z = WR(76);
        uint32_t c3 = nlight(&g, gen, o3, n3x, n3z);
        if ((flags & 3) == 0) {
            RW8(a3 - 97, flags >> 1);
            RW(a3 - 104, RR(ot));
            RW8(a3 - 101, 12);
            RW(ot, t3 + 4); RW8(ot + 3, 0);
            RW(t3 + 44, c3);
            t3 += 56;
            continue;
        }
        RW(a3 - 104, s1);
        if (ENV_OFF) {
            RW(t3, RR(ot)); RW8(a3 - 105, 13);
            RW(ot, t3); RW8(ot + 3, 0);
            RW(t3 + 44, c3);
            t3 += 56; env_stat[2]++;
            continue;
        }
        RW(a3 - 48, s1 | (*(uint16_t *)RP(s0 + 30) & 3));
        RW(t3 + 64, c0); RW(t3 + 76, c1); RW(t3 + 88, c2);
        RW8(a3 - 41, 62);
        uint32_t e0 = nenv(&g, gen, o0, n0x, n0z, vs);
        if (mr8_i(RR(ot) + 4) != 230) {
            RW(a3 + 8, s4);
            RW(a3 + 4, RR(ot));
            RW8(a3 + 7, 1);
            RW(ot, t3 + 112); RW8(ot + 3, 0);
        }
        RW(a3 - 52, RR(ot)); RW8(a3 - 49, 13);
        RW(ot, t3 + 56); RW8(ot + 3, 0);
        RW(t3, RR(ot)); RW8(a3 - 105, 13);
        RW(ot, t3); RW8(ot + 3, 0);
        RW(a3 - 36, e0 | WR(12));
        RW(t3 + 44, c3); RW(t3 + 100, c3);
        RW(a3 - 24, nenv(&g, gen, o1, n1x, n1z, vs) | WR(16));
        RW(a3 - 12, nenv(&g, gen, o2, n2x, n2z, vs));
        RW(a3 + 0, nenv(&g, gen, o3, n3x, n3z, vs));
        t3 += 120;
    }
    #undef VTX
    c->r[2] = s0;
    W32(0x1F800000, t3);
}

ARM_CODE static void model2_native(R3K *c)
{
    Gte g;
    gte_load(&g, c);
    uint32_t rec = c->r[4], w = c->r[5];
    int32_t n = (int32_t)c->r[6];
    uint8_t *Wp = PTR(w);
    uint32_t vbase = WR(0);
    #define VTX(i, dst) do { const uint8_t *p_ = RP(vbase + ((uint32_t)(i) << 3)); WW(dst, *(const uint32_t *)p_); WW((dst) + 4, *(const uint32_t *)(p_ + 4)); } while (0)
    {
        uint32_t a = RR(rec), b = RR(rec + 4);
        VTX(a & 0xFFFF, 40); VTX((int32_t)a >> 16, 48); VTX(b & 0xFFFF, 56); VTX((int32_t)b >> 16, 64);
    }
    uint32_t t6 = R32(0x1F800000);
    int sh = (int)(R32(0x1F800060) & 31);
    uint32_t last_rgbc = c->gte_d[6];
    uint32_t gen = mc_next();
    for (; n > 0; n--, rec += 24) {
        uint32_t t3 = t6 + 32;
        uint32_t x0 = WR(40), z0 = WR(44), x1 = WR(48), z1 = WR(52);
        uint32_t x2 = WR(56), z2 = WR(60), x3 = WR(64), z3 = WR(68);
        uint32_t sz0, sz1, sz2, sz3;
        uint32_t ra = RR(rec), rb = RR(rec + 4);
        uint32_t p0 = vrtp(&g, gen, ra & 0xFFFF, x0, z0, &sz0), p1 = vrtp(&g, gen, (uint32_t)((int32_t)ra >> 16), x1, z1, &sz1);
        uint32_t p2 = vrtp(&g, gen, rb & 0xFFFF, x2, z2, &sz2);
        uint32_t na = RR(rec + 24), nb = RR(rec + 28);
        VTX(na & 0xFFFF, 40);
        WW(28, (uint32_t)nclip(p0, p1, p2));
        WW(80, p0); WW(84, p1); WW(88, p2);
        VTX((int32_t)na >> 16, 48);
        uint32_t p3 = vrtp(&g, gen, (uint32_t)((int32_t)rb >> 16), x3, z3, &sz3);
        VTX(nb & 0xFFFF, 56);
        int32_t otz = clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (sz0 + sz1 + sz2 + sz3)) >> 12), 0, 0xFFFF);
        VTX((int32_t)nb >> 16, 64);
        WW(24, (uint32_t)otz);
        if (otz <= 0) continue;
        otz >>= sh;
        WW(24, (uint32_t)otz);
        if (otz >= 448) continue;
        int32_t nc2 = nclip(p1, p2, p3);
        RW(t3 - 20, p0); RW(t3 - 12, p1); RW(t3 - 4, p2);
        WW(32, (uint32_t)nc2);
        if (!((int32_t)WR(28) > 0) && nc2 >= 0) continue;
        WW(92, p3); RW(t3 + 4, p3);
        {
            int32_t xa = LO(p0), xb = LO(p1), xc = LO(p2), xd = LO(p3);
            if (xa < 0 && xb < 0 && xc < 0 && xd < 0) continue;
            if (xa >= 320 && xb >= 320 && xc >= 320 && xd >= 320) continue;
            int32_t ya = HI(p0), yb = HI(p1), yc = HI(p2), yd = HI(p3);
            if (ya < 0 && yb < 0 && yc < 0 && yd < 0) continue;
            if (ya >= 480 && yb >= 480 && yc >= 480 && yd >= 480) continue;
        }
        uint32_t nw0 = RR(rec + 8), nw1 = RR(rec + 12), nbase = WR(4);
        uint32_t q0 = nbase + ((nw0 & 0xFFFF) << 3), q1 = nbase + ((uint32_t)((int32_t)nw0 >> 16) << 3);
        uint32_t q2 = nbase + ((nw1 & 0xFFFF) << 3), q3 = nbase + ((uint32_t)((int32_t)nw1 >> 16) << 3);
        g.rgbc = RR(rec + 16);
        last_rgbc = g.rgbc;
        uint32_t rgbc = g.rgbc;
        uint32_t c0 = nlight2(&g, gen, nw0 & 0xFFFF, RR(q0), RR(q0 + 4), rgbc);
        WW(72, RR(q3)); WW(76, RR(q3 + 4));
        uint32_t c1 = nlight2(&g, gen, (uint32_t)((int32_t)nw0 >> 16), RR(q1), RR(q1 + 4), rgbc);
        uint32_t ot = WR(20) + ((uint32_t)otz << 2) + ((uint32_t)(int32_t)*(int8_t *)RP(rec + 21) << 2);
        RW(t6, RR(ot));
        RW8(t3 - 29, 10);
        RW(ot, t6); RW8(ot + 3, 0);
        RW(t3 - 28, 0xE6000001u);
        RW(t3 + 8, 0xE6000000u | RR(0x800F2CA8));
        uint32_t c2 = nlight2(&g, gen, nw1 & 0xFFFF, RR(q2), RR(q2 + 4), rgbc);
        RW(t6 + 8, c0); RW(t6 + 16, c1); RW(t6 + 24, c2);
        uint32_t c3 = nlight2(&g, gen, (uint32_t)((int32_t)nw1 >> 16), WR(72), WR(76), rgbc);
        RW(t3, c3);
        t6 += 44;
    }
    #undef VTX
    c->gte_d[6] = last_rgbc;
    c->r[2] = rec;
    W32(0x1F800000, t6);
}

static inline __attribute__((always_inline)) int32_t intpl(int32_t ir, int32_t ir0)
{
    int32_t t = clampi(-ir, -0x8000, 0x7FFF);
    return clampi((int32_t)(((int64_t)t * ir0 + ((int64_t)ir << 12)) >> 12), -0x8000, 0x7FFF);
}

#define VEL(v, dst) do { uint32_t xy_ = R32(v); W32(w + (dst), (uint32_t)LO(xy_)); W32(w + (dst) + 4, (uint32_t)HI(xy_)); \
        W32(w + (dst) + 8, (uint32_t)(int32_t)*(int16_t *)PTR((v) + 4)); } while (0)

static inline __attribute__((always_inline)) uint32_t move(uint32_t p, int32_t i0, int32_t i1, int32_t i2, int32_t ir0, int32_t *zo)
{
    uint32_t xy = R32(p);
    int32_t x = LO(xy) + intpl(i0, ir0), y = HI(xy) + 12 + intpl(i1, ir0);
    int32_t z = *(int16_t *)PTR(p + 4) + intpl(i2, ir0);
    *zo = z;
    return ((uint32_t)x & 0xFFFF) | (uint32_t)y << 16;
}

#define PW(p, o) (*(uint32_t *)((p) + (o)))
#define PH(p, o) (*(int16_t *)((p) + (o)))
#define VELP(v, dst) do { uint32_t xy_ = PW(v, 0); PW(W, dst) = (uint32_t)LO(xy_); PW(W, (dst) + 4) = (uint32_t)HI(xy_); \
        PW(W, (dst) + 8) = (uint32_t)(int32_t)PH(v, 4); } while (0)
MODEL_HOT static void road_native(R3K *c)
{
    Gte g;
    gte_load(&g, c);
    uint32_t w = c->r[4], pk = c->r[5], s = c->r[6], cur = c->r[6] + c->r[7];
    uint8_t *W = PTR(w);
    static const uint8_t saved[12] = { 16, 17, 18, 19, 20, 21, 22, 23, 28, 29, 30, 31 };
    for (int i = 0; i < 12; i++) PW(W, 124 + 4 * i) = c->r[saved[i]];
    PW(W, 180) = R32(s + 12);
    int b0 = (int32_t)R32(s + 20) < (int32_t)(R32(s + 40) + 15), b1 = 0 < (int32_t)R32(s + 48);
    uint32_t f3 = R32(s + 32), f4 = R32(s + 36);
    PW(W, 172) = 4096 - f3; PW(W, 176) = 4096 - f4;
    if (b1) {
        f3 -= (f3 >> 5) + (f3 >> 6); W32(s + 32, f3);
        if (!b0) { f4 -= (f4 >> 5) + (f4 >> 6); W32(s + 36, f4); }
    }
    uint32_t t0 = R32(s);
    int32_t n = (int32_t)R32(s + 8), t2 = 0;
    uint32_t col0 = c->r[2], col1 = c->r[3];
    uint8_t *P = PTR(pk);
    if (n > 0) {
        uint8_t *T = PTR(t0);
        if (b1) {
            c->gte_c[RFC] = c->gte_c[GFC] = c->gte_c[BFC] = 0;
            VELP(T + 16, 184); VELP(T + 52, 200); VELP(T + 88, 216);
        }
        for (;;) {
            uint32_t a[3], az[3];
            if (b1) {
                int32_t ir0 = LO(PW(W, 172));
                for (int j = 0; j < 3; j++) {
                    uint8_t *v = T + 36 * j;
                    uint32_t xy = PW(v, 0);
                    int32_t x = LO(xy) + intpl(LO(PW(W, 184 + 16 * j)), ir0), y = HI(xy) + 12 + intpl(LO(PW(W, 188 + 16 * j)), ir0);
                    int32_t z = PH(v, 4) + intpl(LO(PW(W, 192 + 16 * j)), ir0);
                    xy = ((uint32_t)x & 0xFFFF) | (uint32_t)y << 16;
                    PW(v, 0) = xy; *(uint16_t *)(v + 4) = (uint16_t)z;
                    a[j] = xy; az[j] = (uint32_t)z;
                }
            } else {
                for (int j = 0; j < 3; j++) { a[j] = PW(T, 36 * j); az[j] = PW(T, 36 * j + 4); }
            }
            if (b1 && !b0) {
                int32_t ir0 = LO(PW(W, 176));
                for (int j = 0; j < 3; j++) {
                    uint8_t *v = T + 24 + 36 * j, *p = T + 8 + 36 * j;
                    uint32_t vxy = PW(v, 0), xy = PW(p, 0);
                    int32_t x = LO(xy) + intpl(LO(vxy), ir0), y = HI(xy) + 12 + intpl(HI(vxy), ir0);
                    int32_t z = PH(p, 4) + intpl(PH(v, 4), ir0);
                    xy = ((uint32_t)x & 0xFFFF) | (uint32_t)y << 16;
                    PW(W, 232 + 8 * j) = xy; *(uint16_t *)(W + 236 + 8 * j) = (uint16_t)z;
                    PW(p, 0) = xy; *(uint16_t *)(p + 4) = (uint16_t)z;
                }
            } else {
                for (int j = 0; j < 3; j++) {
                    PW(W, 232 + 8 * j) = PW(T, 8 + 36 * j);
                    *(uint16_t *)(W + 236 + 8 * j) = *(uint16_t *)(T + 12 + 36 * j);
                }
            }
            if (t2 <= 0) {
                col0 = R32(cur + 72); col1 = R32(cur + 136);
                cur -= 4;
                if (cur < s) cur = s + 60;
                t2 = (int32_t)PW(W, 180);
            }
            uint32_t sz;
            uint32_t p0 = rtp(&g, a[0], az[0], &sz), p1 = rtp(&g, a[1], az[1], &sz), p2 = rtp(&g, a[2], az[2], &sz);
            VELP(T + 124, 184); VELP(T + 160, 200);
            PW(P, 8) = p0; PW(P, 28) = p1; PW(P, 48) = p2;
            uint32_t q0 = rtp(&g, PW(W, 232), PW(W, 236), &sz), q1 = rtp(&g, PW(W, 240), PW(W, 244), &sz);
            uint32_t q2 = rtp(&g, PW(W, 248), PW(W, 252), &sz);
            VELP(T + 196, 216);
            PW(P, 4) = col0; PW(P, 24) = col0; PW(P, 44) = col0;
            PW(P, 16) = q0; PW(P, 36) = q1; PW(P, 56) = q2;
            PW(P, 12) = col1; PW(P, 32) = col1; PW(P, 52) = col1;
            n -= 3; pk += 60; P += 60;
            if (n <= 0) break;
            T += 108; t2--;
        }
    }
    c->r[2] = pk;
}
#undef VELP
#undef PW
#undef PH
#undef VEL

static inline __attribute__((always_inline)) int32_t interp1(int64_t m, int32_t fc, int32_t ir0)
{
    int32_t t = clampi((int32_t)((((int64_t)fc << 12) - m) >> 12), -0x8000, 0x7FFF);
    return (int32_t)(((int64_t)t * ir0 + m) >> 12);
}
static inline __attribute__((always_inline)) uint32_t colour(int32_t a, int32_t b, int32_t e, uint32_t rgbc)
{
    return (uint32_t)clampi(a >> 4, 0, 255) | (uint32_t)clampi(b >> 4, 0, 255) << 8 |
           (uint32_t)clampi(e >> 4, 0, 255) << 16 | (rgbc & 0xFF000000u);
}

static inline __attribute__((always_inline)) uint32_t dpcs(uint32_t rgbc, const int32_t fc[3], int32_t ir0)
{
    return colour(interp1((int64_t)(rgbc & 0xFF) << 16, fc[0], ir0), interp1((int64_t)((rgbc >> 8) & 0xFF) << 16, fc[1], ir0),
                  interp1((int64_t)((rgbc >> 16) & 0xFF) << 16, fc[2], ir0), rgbc);
}
#define LH(a) ((uint32_t)(int32_t)*(int16_t *)PTR(a))
#define LBU(a) ((uint32_t)*PTR(a))

ARM_CODE static void seg_native(R3K *c)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    uint32_t a2 = r[6], s2 = r[18], a3 = r[7], t0 = r[8], s6 = r[22];
    uint32_t t2, t3 = r[11], t4 = r[12], t5 = r[13], t6 = r[14], t7 = r[15], t8 = r[24], t9 = r[25], at = r[1];
    a2 -= s2;
    t2 = LH(a3);
    if (a2 != 0) {
        uint32_t rgbc = d[6], ci = 0, c1 = 0, c2 = 0;
        int32_t fc[3];
        t3 = LH(a3 + 2); t4 = LH(a3 + 4); t5 = LH(t0); t6 = LH(t0 + 2); t7 = LH(t0 + 4);
        for (;;) {
            int32_t ir0 = LO(a2);
            int32_t m1 = interp1((int64_t)LO(t2) << 12, (int32_t)t5, ir0), m2 = interp1((int64_t)LO(t3) << 12, (int32_t)t6, ir0);
            int32_t m3 = interp1((int64_t)LO(t4) << 12, (int32_t)t7, ir0);
            ci = colour(m1, m2, m3, rgbc);
            uint32_t bfc = t7;
            t2 = LH(a3 + 6); t3 = LBU(t0 + 6) << 4; t4 = LBU(t0 + 7) << 4;
            t5 = (uint32_t)clampi(m1, -0x8000, 0x7FFF); t6 = (uint32_t)clampi(m2, -0x8000, 0x7FFF); t7 = (uint32_t)clampi(m3, -0x8000, 0x7FFF);
            rgbc = t2;
            fc[0] = (int32_t)t3; fc[1] = (int32_t)t4; fc[2] = (int32_t)bfc;
            *(uint16_t *)PTR(s6) = (uint16_t)t5; *(uint16_t *)PTR(s6 + 2) = (uint16_t)t6;
            c1 = dpcs(rgbc, fc, ir0);
            *(uint16_t *)PTR(s6 + 4) = (uint16_t)t7;
            fc[0] = (int32_t)(LBU(t0 + 8) << 4); fc[1] = (int32_t)(LBU(t0 + 9) << 4); fc[2] = (int32_t)(LBU(t0 + 10) << 4);
            t2 = (uint32_t)fc[0]; t3 = (uint32_t)fc[1]; t4 = (uint32_t)fc[2];
            t5 = c1;
            rgbc = R32(a3 + 8);
            *(uint16_t *)PTR(s6 + 6) = (uint16_t)t5;
            t2 = LH(a3);
            c2 = dpcs(rgbc, fc, ir0);
            t3 = LH(a3 + 2); t4 = LH(a3 + 4); t5 = LH(t0); t6 = LH(t0 + 2);
            a2 -= s2;
            t7 = LH(t0 + 4);
            t8 = c2;
            W32(s6 + 8, t8);
            if (a2 == 0) break;
            s6 += 12;
        }
        d[6] = rgbc; d[20] = ci; d[21] = c1; d[22] = c2;
        k[RFC] = (uint32_t)fc[0]; k[GFC] = (uint32_t)fc[1]; k[BFC] = (uint32_t)fc[2];
    }

    Gte g;
    gte_load(&g, c);
    s6 = t0;
    for (;;) {
        uint32_t v0 = R32(s6), v1 = R32(s6 + 12), v2 = R32(s6 + 24);
        t2 = LH(s6 + 4); t3 = LH(s6 + 16); t4 = LH(s6 + 28);
        s6 += 36;
        uint32_t p0, p1, p2, z0, z1, z2;
        if (s6 < a3) {
            p0 = rtp(&g, v0, t2, &z0); p1 = rtp(&g, v1, t3, &z1); p2 = rtp(&g, v2, t4, &z2);
        } else {
            d[0] = v0; d[1] = t2; d[2] = v1; d[3] = t3; d[4] = v2; d[5] = t4;
            if (s6 - 36 != t0) d[19] = at;
            gte_cmd(c, 0x280030);
            p0 = d[12]; p1 = d[13]; p2 = d[14]; z0 = d[17] & 0xFFFF; z1 = d[18] & 0xFFFF; z2 = d[19] & 0xFFFF;
        }
        W32(s6 - 36, p0); W32(s6 - 24, p1); W32(s6 - 12, p2);
        *(uint16_t *)PTR(s6 - 32) = (uint16_t)z0; *(uint16_t *)PTR(s6 - 20) = (uint16_t)z1; *(uint16_t *)PTR(s6 - 8) = (uint16_t)z2;
        if (s6 < a3) { t8 = z0; t9 = z1; at = z2; continue; }
        t2 = z0; t3 = z1; t4 = z2;
        break;
    }
    r[6] = a2; r[22] = s6; r[10] = t2; r[11] = t3; r[12] = t4; r[13] = t5; r[14] = t6; r[15] = t7;
    r[24] = t8; r[25] = t9; r[1] = at;
}
#undef LH
#undef LBU

void F_8006D004(R3K *c);
void F_8006C2B0(R3K *c);
static int track_d004;

#define rtpe(g, k, xy, zw, sz, err, dq) rtpe_(g, k, xy, zw, sz, err, dq, NULL)

static inline __attribute__((always_inline)) uint32_t rtpe_(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq, int32_t *ir0o);

static inline __attribute__((always_inline)) uint32_t rtpn_(const Gte *g, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, uint32_t *no)
{
    int32_t m1, m2, m3;
    rot3(g, xy, zw, &m1, &m2, &m3);
    int e = m1 < -0x8000 || m1 > 0x7FFF || m2 < -0x8000 || m2 > 0x7FFF || m3 < 0 || m3 > 0xFFFF;
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    uint32_t z = (uint32_t)clampi(m3, 0, 0xFFFF);
    *sz = z;
    uint32_t n;
    if (g->h >= z * 2) { n = 0x1FFFF; e = 1; }
    else {
        int s = __builtin_clz(z) - 16;
        uint64_t nn = (uint64_t)g->h << s;
        uint32_t d = z << s;
        uint32_t u = unr[(d - 0x7FC0) >> 7] + 0x101;
        d = (uint32_t)((0x2000080 - (uint64_t)d * u) >> 8);
        d = (uint32_t)((0x0000080 + (uint64_t)d * u) >> 8);
        uint64_t r = (nn * d + 0x8000) >> 16;
        if (r > 0x1FFFF) { r = 0x1FFFF; e = 1; }
        n = (uint32_t)r;
    }
    int64_t x = (int64_t)n * i1 + g->ofx, y = (int64_t)n * i2 + g->ofy;
    if (x > 0x7FFFFFFFLL || x < -0x80000000LL || y > 0x7FFFFFFFLL || y < -0x80000000LL) e = 1;
    int64_t sx = x >> 16, sy = y >> 16;
    if (sx < -0x400 || sx > 0x3FF || sy < -0x400 || sy > 0x3FF) e = 1;
    sx = sx < -0x400 ? -0x400 : sx > 0x3FF ? 0x3FF : sx;
    sy = sy < -0x400 ? -0x400 : sy > 0x3FF ? 0x3FF : sy;
    *err = e; *no = n;
    return (uint32_t)(sx & 0xFFFF) | (uint32_t)sy << 16;
}

static inline __attribute__((always_inline)) uint32_t rtpc_(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq, int32_t *ir0o)
{
    zw &= 0xFFFF;
    VtxC *v = &tvc[(xy ^ (xy >> 13) ^ (zw * 0x9E37u) ^ (zw >> 7)) & (VC_N - 1)];
    if (v->gen != vc_gen || v->xy != xy || v->zw != zw) {
        v->p = rtpn_(g, xy, zw, &v->sz, &v->e, &v->n);
        v->xy = xy; v->zw = zw; v->gen = vc_gen;
#ifdef DISP_TIME
        vc_miss++;
    } else { vc_hit++;
#endif
    }
    int e = v->e;
    *sz = v->sz;
    if (dq) {
        int64_t q = (int64_t)v->n * LO(k[DQA]) + (int32_t)k[DQB];
        if (q > 0x7FFFFFFFLL || q < -0x80000000LL) e = 1;
        if (ir0o) { int64_t i0 = q >> 12; *ir0o = i0 < 0 ? 0 : i0 > 0x1000 ? 0x1000 : (int32_t)i0; }
    }
    *err |= e;
    return v->p;
}
#ifndef T_VC
#define T_VC 0
#endif
#ifndef T_NI
#define T_NI 0
#endif
#if T_VC
#define TRK_RTP rtpc_
#elif T_NI
#define TRK_RTP rtpe_ni
#else
#define TRK_RTP rtpe_
#endif

static inline __attribute__((always_inline)) uint32_t rtpm_(const Gte *g, const uint32_t *k, int32_t m1, int32_t m2, int32_t m3, uint32_t *sz, int *err, int dq, int32_t *ir0o)
{
#ifndef RTPE_OLD

    int e = ((uint32_t)m1 + 0x8000u > 0xFFFFu) | ((uint32_t)m2 + 0x8000u > 0xFFFFu) | ((uint32_t)m3 > 0xFFFFu);
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    uint32_t z = (uint32_t)clampi(m3, 0, 0xFFFF);
    *sz = z;
    uint32_t n;
    if (g->h >= z * 2) { n = 0x1FFFF; e = 1; }
    else {
        int s = __builtin_clz(z) - 16;
        uint32_t d = z << s;
        uint32_t u = unr[(d - 0x7FC0) >> 7] + 0x101;
        d = (0x2000080u - d * u) >> 8;
        d = (0x0000080u + d * u) >> 8;
        uint64_t r = ((uint64_t)(g->h << s) * d + 0x8000) >> 16;
        if (r > 0x1FFFF) { r = 0x1FFFF; e = 1; }
        n = (uint32_t)r;
    }
    int64_t sx = ((int64_t)n * i1 + g->ofx) >> 16, sy = ((int64_t)n * i2 + g->ofy) >> 16;
    if ((uint64_t)(sx + 0x400) > 0x7FF) { e = 1; sx = sx < 0 ? -0x400 : 0x3FF; }
    if ((uint64_t)(sy + 0x400) > 0x7FF) { e = 1; sy = sy < 0 ? -0x400 : 0x3FF; }
#else
    int e = m1 < -0x8000 || m1 > 0x7FFF || m2 < -0x8000 || m2 > 0x7FFF || m3 < 0 || m3 > 0xFFFF;
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    uint32_t z = (uint32_t)clampi(m3, 0, 0xFFFF);
    *sz = z;
    uint32_t n;
    if (g->h >= z * 2) { n = 0x1FFFF; e = 1; }
    else {
        int s = __builtin_clz(z) - 16;
        uint64_t nn = (uint64_t)g->h << s;
        uint32_t d = z << s;
        uint32_t u = unr[(d - 0x7FC0) >> 7] + 0x101;
        d = (uint32_t)((0x2000080 - (uint64_t)d * u) >> 8);
        d = (uint32_t)((0x0000080 + (uint64_t)d * u) >> 8);
        uint64_t r = (nn * d + 0x8000) >> 16;
        if (r > 0x1FFFF) { r = 0x1FFFF; e = 1; }
        n = (uint32_t)r;
    }
    int64_t x = (int64_t)n * i1 + g->ofx, y = (int64_t)n * i2 + g->ofy;
    if (x > 0x7FFFFFFFLL || x < -0x80000000LL || y > 0x7FFFFFFFLL || y < -0x80000000LL) e = 1;
    int64_t sx = x >> 16, sy = y >> 16;
    if (sx < -0x400 || sx > 0x3FF || sy < -0x400 || sy > 0x3FF) e = 1;
    sx = sx < -0x400 ? -0x400 : sx > 0x3FF ? 0x3FF : sx;
    sy = sy < -0x400 ? -0x400 : sy > 0x3FF ? 0x3FF : sy;
#endif
    if (dq) {
        int64_t q = (int64_t)n * LO(k[DQA]) + (int32_t)k[DQB];
        if (q > 0x7FFFFFFFLL || q < -0x80000000LL) e = 1;
        if (ir0o) { int64_t i0 = q >> 12; *ir0o = i0 < 0 ? 0 : i0 > 0x1000 ? 0x1000 : (int32_t)i0; }
    }
    *err |= e;
    return (uint32_t)(sx & 0xFFFF) | (uint32_t)sy << 16;
}
static inline __attribute__((always_inline)) uint32_t rtpe_(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq, int32_t *ir0o)
{
    int32_t m1, m2, m3;
    rot3(g, xy, zw, &m1, &m2, &m3);
    return rtpm_(g, k, m1, m2, m3, sz, err, dq, ir0o);
}

#ifdef T_ITCM
MODEL_HOT
#else
ARM_CODE
#endif
__attribute__((noinline)) static uint32_t rtpe_ni(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq, int32_t *ir0o)
{
    return rtpe_(g, k, xy, zw, sz, err, dq, ir0o);
}

static inline __attribute__((always_inline)) uint32_t ncs(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc)
{
    int32_t ir[3], lv[3], a[3];
    llm3(g, xy, zw, lv);
    for (int i = 0; i < 3; i++) ir[i] = clampi(lv[i], 0, 0x7FFF);
    cc3(g, ir, a);
    uint32_t out = rgbc & 0xFF000000u;
    for (int i = 0; i < 3; i++) out |= (uint32_t)clampi(a[i] >> 4, 0, 255) << (8 * i);
    return out;
}

#ifndef BF_PRE
#define BF_PRE 1
#endif
typedef struct { int32_t ex, ey, ez; int sd, on, sh; const Gte *g; } BfPre;
static void bf_setup(BfPre *b, const Gte *g)
{
    const int32_t *r = g->r;
    int64_t i00 = (int64_t)r[4] * r[8] - (int64_t)r[5] * r[7], i01 = (int64_t)r[2] * r[7] - (int64_t)r[1] * r[8], i02 = (int64_t)r[1] * r[5] - (int64_t)r[2] * r[4];
    int64_t i10 = (int64_t)r[5] * r[6] - (int64_t)r[3] * r[8], i11 = (int64_t)r[0] * r[8] - (int64_t)r[2] * r[6], i12 = (int64_t)r[2] * r[3] - (int64_t)r[0] * r[5];
    int64_t i20 = (int64_t)r[3] * r[7] - (int64_t)r[4] * r[6], i21 = (int64_t)r[1] * r[6] - (int64_t)r[0] * r[7], i22 = (int64_t)r[0] * r[4] - (int64_t)r[1] * r[3];
    int64_t det = r[0] * i00 + r[1] * i10 + r[2] * i20;
    b->on = 0; b->g = g;
    if (!BF_PRE || det == 0) return;
    double s = -4096.0 / (double)det, tx = g->tx, ty = g->ty, tz = g->tz;
    double ex = s * ((double)i00 * tx + (double)i01 * ty + (double)i02 * tz);
    double ey = s * ((double)i10 * tx + (double)i11 * ty + (double)i12 * tz);
    double ez = s * ((double)i20 * tx + (double)i21 * ty + (double)i22 * tz);
    if (ex > 0x1000000 || ex < -0x1000000 || ey > 0x1000000 || ey < -0x1000000 || ez > 0x1000000 || ez < -0x1000000) return;
    b->ex = (int32_t)ex; b->ey = (int32_t)ey; b->ez = (int32_t)ez; b->sd = det > 0 ? 1 : -1; b->on = 1;
}
static inline __attribute__((always_inline)) int64_t bf_tri(const BfPre *b, uint32_t axy, uint32_t az, uint32_t bxy, uint32_t bz, uint32_t cxy, uint32_t cz, int64_t *tol)
{
    int32_t ax = (int16_t)axy, ay = (int16_t)(axy >> 16), a_z = (int16_t)az;
    int32_t ux = (int16_t)bxy - ax, uy = (int16_t)(bxy >> 16) - ay, uz = (int16_t)bz - a_z;
    int32_t vx = (int16_t)cxy - ax, vy = (int16_t)(cxy >> 16) - ay, vz = (int16_t)cz - a_z;
    int64_t nx = (int64_t)uy * vz - (int64_t)uz * vy, ny = (int64_t)uz * vx - (int64_t)ux * vz, nz = (int64_t)ux * vy - (int64_t)uy * vx;
    int32_t wx = ax - b->ex, wy = ay - b->ey, wz = a_z - b->ez;

    int64_t an = (nx < 0 ? -nx : nx) + (ny < 0 ? -ny : ny) + (nz < 0 ? -nz : nz);
    *tol = (an >> 6) * (int64_t)((wx < 0 ? -wx : wx) + (wy < 0 ? -wy : wy) + (wz < 0 ? -wz : wz));
    int64_t s = nx * wx + ny * wy + nz * wz;
    return b->sd < 0 ? -s : s;
}

#ifndef BF_NEAR
#define BF_NEAR 64
#endif
static inline __attribute__((always_inline)) int bf_back(const BfPre *b, uint32_t at, uint32_t x0, uint32_t z0, uint32_t x1, uint32_t z1, uint32_t x2, uint32_t z2, uint32_t x3, uint32_t z3)
{
    int64_t t1, t2;
    int64_t s1 = bf_tri(b, x0, z0, x1, z1, x2, z2, &t1);
    int f = 0 < (int32_t)at;
    if (f ? s1 <= t1 : s1 >= -t1) return 0;
    int64_t s2 = bf_tri(b, x1, z1, x2, z2, x3, z3, &t2);
    if (f ? s2 >= -t2 : s2 <= t2) return 0;
    const Gte *g = b->g;
    const uint32_t vxy[4] = { x0, x1, x2, x3 }, vz[4] = { z0, z1, z2, z3 };
    int32_t zn = 0x7FFFFFFF;
    for (int i = 0; i < 4; i++) {
        int32_t x = (int16_t)vxy[i], y = (int16_t)(vxy[i] >> 16), z = (int16_t)vz[i];
        int32_t zv = g->tz + ((g->r[6] * x + g->r[7] * y + g->r[8] * z) >> 12);
        if (zv < zn) zn = zv;
    }
    int32_t est = (int32_t)(((int64_t)(int32_t)g->zsf4 * 4 * zn) >> 12) >> b->sh;
    return est >= BF_NEAR;
}
volatile uint32_t bf_chk[8] = { 0x48434642u, 0x314B4345u };
#if BF_PRE == 2

volatile uint32_t bf_why[14] = { 0x57484642u, 0x31303059u };
static inline __attribute__((always_inline)) int bf_reason(const BfPre *b, uint32_t at, uint32_t x0, uint32_t z0, uint32_t x1, uint32_t z1, uint32_t x2, uint32_t z2, uint32_t x3, uint32_t z3)
{
    int64_t t1, t2;
    int64_t s1 = bf_tri(b, x0, z0, x1, z1, x2, z2, &t1);
    int f = 0 < (int32_t)at;
    if (f ? s1 <= 0 : s1 >= 0) return 1;
    if (f ? s1 <= t1 : s1 >= -t1) return 2;
    int64_t s2 = bf_tri(b, x1, z1, x2, z2, x3, z3, &t2);
    if (f ? s2 >= 0 : s2 <= 0) return 3;
    if (f ? s2 >= -t2 : s2 <= t2) return 4;
    return bf_back(b, at, x0, z0, x1, z1, x2, z2, x3, z3) ? 0 : 5;
}
#define BF_Q(T2, T3, T4, T5, T6, T7, T8, T9) bf.sh = (int)(WR(96) & 31); int bfp_ = bf.on && bf_back(&bf, WR(100), T2, T3, T4, T5, T6, T7, T8, T9); \
    int bfr_ = bf.on ? bf_reason(&bf, WR(100), T2, T3, T4, T5, T6, T7, T8, T9) : 0;
#define BF_C(RA, ERR) { bf_chk[2]++; bf_chk[bfp_ ? (RA ? ((ERR) ? 7 : 4) : 3) : (RA ? 6 : 5)]++; bf_why[(RA ? 8 : 2) + bfr_]++; }
#else
#define BF_Q(T2, T3, T4, T5, T6, T7, T8, T9) bf.sh = (int)(WR(96) & 31); if (bf.on && bf_back(&bf, WR(100), T2, T3, T4, T5, T6, T7, T8, T9)) continue;
#define BF_C(RA, ERR)
#endif

typedef struct {
    uint32_t v[8];
    int light;
    uint32_t n[8];
    uint32_t rgb[3], rgbc;
    int valid;
} TrackLast;

static void track_replay(R3K *c, const TrackLast *q)
{
    uint32_t *d = c->gte_d;
    d[6] = q->rgbc; d[20] = q->rgb[0]; d[21] = q->rgb[1]; d[22] = q->rgb[2];
    for (int i = 0; i < 6; i++) d[i] = q->v[i];
    gte_cmd(c, 0x280030); gte_cmd(c, 0x1400006);
    d[0] = q->v[6]; d[1] = q->v[7];
    gte_cmd(c, 0x180001); gte_cmd(c, 0x1400006); gte_cmd(c, 0x168002E);
    if (q->light == 6) { d[6] = q->n[0]; gte_cmd(c, 0x780010); }
    else if (q->light == 1) { d[0] = q->n[0]; d[1] = q->n[1]; d[6] = 0x2C000000; gte_cmd(c, 0xC8041E); }
    else if (q->light >= 4) {
        d[0] = q->n[0]; d[1] = q->n[1]; d[6] = 0x2C000000; gte_cmd(c, 0xC8041E);
        if (q->light == 5) { d[6] = q->n[2]; d[8] = 0; d[9] = q->n[3]; d[10] = q->n[4]; d[11] = q->n[5]; gte_cmd(c, 0x680029); }
    }
    else if (q->light >= 2) {
        for (int i = 0; i < 6; i++) d[i] = q->n[i];
        d[6] = 0x3C000000; gte_cmd(c, 0xD80420);
        if (q->light == 2) { d[0] = q->n[6]; d[1] = q->n[7]; gte_cmd(c, 0xC8041E); }
    }
}

#define LHS(a) ((uint32_t)(int32_t)*(int16_t *)PTR(a))
ARM_CODE RR_PIN __attribute__((noinline)) static void track_run(R3K *c, int v2)
{

    const uint32_t stride = v2 ? 68 : 72;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;

    S1 = 0; S2 = R32(A1);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + (v2 ? 60 : 64)); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(v2 ? 0x800F4A58 : 0x800ABCA0);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int e1 = 0, e2 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = rtpe(&g, k, T2, T3, &z0, &e1, 0), p1 = rtpe(&g, k, T4, T5, &z1, &e1, 0), p2 = rtpe(&g, k, T6, T7, &z2, &e1, 1);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8); WW(344, T9);
            S4 = RR(T0 + 24); S5 = RR(T0 + 28); S6 = RR(T0 + 32); S7 = RR(T0 + 40);
            T2 = p0; T3 = p1; T4 = p2;
            S3 = e1 ? 0x80000000u : 0;
            WW(352, S4); WW(356, S5);
            int32_t nc1 = nclip(p0, p1, p2);
            S5 >>= 16; WW(364, S5); WW(360, S6); WW(368, S7);
            S7 >>= 16; WW(376, S7);
            A2 = *(uint16_t *)RP(T0 + 60);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            WW(244, T2);
            uint32_t p3 = rtpe(&g, k, T8, T9, &z3, &e2, 1);
            WW(248, T3); WW(252, T4);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250); T8 = WH(254);
            S6 = RR(T0 + 64);
            A3 = (uint32_t)((int32_t)A2 >> 8); WW(104, A3);
            A2 &= 1;
            T5 = p3;
            S5 = e2 ? 0x80000000u : 0;
            WW(260, S6); WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T9 = WH(258);
            S6 = (S6 >> 31) << 1;
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            S5 = (uint32_t)nc2;
            AT = 0 < (int32_t)AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            RA = S4 ^ AT;
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V0 = WR(96);
            if (RA == 0) continue;
            V1 = WH(92);
            RA = v2 ? 0x8006BCB0 : 0x8006C900;
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            S7 = WH(94);
            S4 = (int32_t)V1 < (int32_t)S6;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S5 = S4 & A2;
                if (AT != 0) continue;
            } else {
                S7 = RHS(T0 + 62);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) { S6 = WR(104); continue; }
            }
            S6 = WR(104);
            AT = WR(4);
            V0 = ((V0 + S6) << 2) + 512 + AT;
            T2 = RR(T0 + 48); T4 = RR(T0 + 56); T3 = RR(T0 + 52);
            T5 = T4 >> 16;
            if (S4 != 0 && v2) {
                uint32_t nx = WR(352), nz = WR(356);
                q.light = 1; q.n[0] = nx; q.n[1] = nz;
                rgbc = 0x2C000000;
                T6 = rgbc;
                T8 = 0xFFFF0000;
                uint32_t col = ncs(&g, nx, nz, rgbc);
                rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
                T6 = T2 & T8;
                if (S5 != 0) {
                    T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & T8; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
                RW(S0 + 12, T2); RW(S0 + 20, T3);
                *(uint16_t *)RP(S0 + 28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 36) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                RW(S0 + 4, col);
                RW(S0 + 8, T2); RW(S0 + 16, T3); RW(S0 + 24, T4); RW(S0 + 32, T5);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                AT = 0x09000000;
                T2 |= AT;
                RW(V0, T3); RW(S0, T2);
                S0 += 40;
                continue;
            }
            if (S4 != 0) {
                uint32_t nx = WR(352), nz = WR(356);
                q.light = 1; q.n[0] = nx; q.n[1] = nz;
                rgbc = 0x2C000000;
                T6 = rgbc;
                T7 = RR(T0 + 68);
                uint32_t col = ncs(&g, nx, nz, rgbc);
                rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
                AT = 0xE2000000;
                if (S5 != 0) {
                    T8 = 0x0007BDEF;
                    T7 = ((T7 >> 1) & T8) | AT;
                    T8 = 0xFFFF0000;
                    T6 = T2 & T8; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & T8; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
                RW(S0 + 24, T2); RW(S0 + 32, T3);
                *(uint16_t *)RP(S0 + 40) = (uint16_t)T4; *(uint16_t *)RP(S0 + 48) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                RW(S0 + 16, col);
                RW(S0 + 20, T2); RW(S0 + 28, T3); RW(S0 + 36, T4); RW(S0 + 44, T5);
                RW(S0 + 4, AT); RW(S0 + 8, 0); RW(S0 + 56, AT); RW(S0 + 60, T7);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                T4 = T3 + 12; T5 = T4 + 40;
                T6 = 0x02000000;
                T2 |= T6; T4 |= T6;
                T6 = 0x09000000; T3 |= T6;
                RW(V0, T5); RW(S0, T2); RW(S0 + 12, T3); RW(S0 + 52, T4);
                S0 += 64;
                continue;
            }

            uint32_t n0x = WR(352), n0z = WR(356), n1x = WR(360), n1z = WR(364);
            uint32_t n2x = RR(T0 + 36), n2z = WR(368);
            q.light = 2;
            q.n[0] = n0x; q.n[1] = n0z; q.n[2] = n1x; q.n[3] = n1z; q.n[4] = n2x; q.n[5] = n2z;
            rgbc = 0x3C000000;
            T6 = rgbc;
            rgb[0] = ncs(&g, n0x, n0z, rgbc); rgb[1] = ncs(&g, n1x, n1z, rgbc); rgb[2] = ncs(&g, n2x, n2z, rgbc);
            T6 = RR(T0 + 44);
            WW(372, T6);
            q.n[6] = WR(372); q.n[7] = WR(376);
            if (S7 != 0 && v2) {
                T6 = T2 >> 16; T7 = T3 >> 16;
                *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0);
                RA = 0x8006BEF8;
                WW(192, T1);
                q.light = 3;
                track_replay(c, &q);
                q.valid = 0;
                memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                track_d004 = 1;
                F_8006C2B0(c);
                RR_AFTER_CALL(0x8006BEF8);
                rr_fn_pc = 0x8006BAFC;
                memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                gte_load(&g, c);
                rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                w = A0; Wp = PTR(w);
                T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                continue;
            }
            if (S7 == 0 && v2) {
                RW(S0 + 12, T2); RW(S0 + 24, T3);
                *(uint16_t *)RP(S0 + 36) = (uint16_t)T4; *(uint16_t *)RP(S0 + 48) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                RW(S0 + 8, T2); RW(S0 + 20, T3); RW(S0 + 32, T4); RW(S0 + 44, T5);
                T2 = RR(V0);
                RW(S0 + 4, rgb[0]); RW(S0 + 16, rgb[1]); RW(S0 + 28, rgb[2]);
                {
                    uint32_t col = ncs(&g, q.n[6], q.n[7], rgbc);
                    rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
                }
                T3 = (S0 << 8) >> 8;
                AT = 0x0C000000;
                T2 |= AT;
                RW(V0, T3); RW(S0, T2);
                RW(S0 + 40, rgb[2]);
                S0 += 52;
                continue;
            }
            if (S7 != 0) {
                T6 = T2 >> 16; T7 = T3 >> 16;
                *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                T6 = 0xE2000000;
                RW(S0 + 8, 0); RW(S0 + 4, T6);
                T6 = RR(V0);
                T7 = (S0 << 8) >> 8;
                T8 = 0x02000000;
                T6 |= T8;
                RW(V0, T7); RW(S0, T6);
                S0 += 12;
                WW(176, A1); WW(180, S1);
                WW(312, rgb[0]); WW(324, rgb[1]); WW(336, rgb[2]);
                uint32_t col = ncs(&g, q.n[6], q.n[7], rgbc);
                rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
                T6 = (uint32_t)*(Wp + 312) << 5; T7 = (uint32_t)*(Wp + 313) << 5; T8 = (uint32_t)*(Wp + 314) << 5;
                WW(184, S2); WW(188, T0);
                RA = 0x8006CBEC;
                WW(192, T1);
                track_replay(c, &q);
                q.valid = 0;
                memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                track_d004 = 1;
                F_8006D004(c);
                RR_AFTER_CALL(0x8006CBEC);
                rr_fn_pc = 0x8006C74C;
                memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                gte_load(&g, c);
                rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                w = A0; Wp = PTR(w);
                T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                T2 = RR(T0 + 68);
                RW(S0 + 8, 0); RW(S0 + 4, T2);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                T4 = 0x02000000;
                T2 |= T4;
                RW(V0, T3); RW(S0, T2);
                S0 += 12;
                continue;
            }
            RW(S0 + 24, T2); RW(S0 + 36, T3);
            *(uint16_t *)RP(S0 + 48) = (uint16_t)T4; *(uint16_t *)RP(S0 + 60) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            RW(S0 + 20, T2); RW(S0 + 32, T3); RW(S0 + 44, T4); RW(S0 + 56, T5);
            T3 = RR(T0 + 68);
            RW(S0 + 16, rgb[0]); RW(S0 + 28, rgb[1]); RW(S0 + 40, rgb[2]);
            {
                uint32_t col = ncs(&g, q.n[6], q.n[7], rgbc);
                rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            }
            T2 = 0xE2000000;
            RW(S0 + 4, T2); RW(S0 + 8, 0); RW(S0 + 68, T2); RW(S0 + 72, T3);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            RW(S0 + 52, rgb[2]);
            T4 = T3 + 12; T5 = T4 + 52;
            T6 = 0x02000000;
            T2 |= T6; T4 |= T6;
            T6 = 0x0C000000; T3 |= T6;
            RW(V0, T5); RW(S0, T2); RW(S0 + 12, T3); RW(S0 + 64, T4);
            S0 += 76;
        }
    }

    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}

void F_8006ABD0(R3K *c);
void F_8006B73C(R3K *c);

ARM_CODE RR_PIN __attribute__((noinline)) static void track3_run(R3K *c, int e2)
{
    const uint32_t stride = e2 ? 56 : 52;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;
    S1 = 0; S2 = R32(A1);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + (e2 ? 72 : 68)); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(e2 ? 0x800ABC9C : 0x800F4A4C);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int er1 = 0, er2 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = TRK_RTP(&g, k, T2, T3, &z0, &er1, 0, NULL), p1 = TRK_RTP(&g, k, T4, T5, &z1, &er1, 0, NULL), p2 = TRK_RTP(&g, k, T6, T7, &z2, &er1, 1, NULL);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8);
            S4 = RR(T0 + 24);
            WW(344, T9); WW(352, S4);
            A2 = *(uint16_t *)RP(T0 + 44);
            S6 = RR(T0 + 48);
            A3 = (uint32_t)((int32_t)A2 >> 8); WW(104, A3);
            A2 &= 1;
            T2 = p0; T3 = p1; T4 = p2;
            S3 = er1 ? 0x80000000u : 0;
            WW(244, T2); WW(248, T3);
            int32_t nc1 = nclip(p0, p1, p2);
            WW(252, T4); WW(260, S6);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            S6 >>= 31;
            uint32_t p3 = rtpe(&g, k, T8, T9, &z3, &er2, 1);
            S6 <<= 1;
            T8 = RR(T0 + 32); T9 = RR(T0 + 36);
            WW(176, T8);
            T8 = RR(T0 + 40);
            WW(180, T9); WW(184, T8);
            T5 = p3;
            S5 = er2 ? 0x80000000u : 0;
            WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T8 = WH(254); T9 = WH(258);
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            AT = 0 < (int32_t)AT;
            S5 = (uint32_t)nc2;
            RA = S4 ^ AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            V0 = WR(96);
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V1 = WH(92);
            if (RA == 0) continue;
            RA = e2 ? 0x8006B13C : 0x8006A678;
            S7 = WH(94);
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            T2 = 0x2C000000;
            S4 = (int32_t)V1 < (int32_t)S6;
            uint32_t nx = WR(352), nz = RR(T0 + 28);
            rgbc = T2;
            q.light = 4; q.n[0] = nx; q.n[1] = nz;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            uint32_t col = ncs(&g, nx, nz, rgbc);
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S5 = S4 & A2;
                if (AT != 0) continue;
            } else {
                S7 = RHS(T0 + 46);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) { S6 = WR(104); continue; }
            }
            S6 = WR(104);
            AT = WR(4);
            WW(312, col);
            V0 = ((V0 + S6) << 2) + 512 + AT;
            T2 = WR(176); T3 = WR(180); T4 = WR(184);
            if (e2) T7 = RR(T0 + 52);
            T5 = T4 >> 16;
            if (S4 != 0 && e2) {
                AT = 0x00070000;
                if (S5 != 0) {
                    AT = 0x0007BDEF;
                    T7 = ((T7 >> 1) & AT) | 0xE2000000u;
                    AT = 0xFFFF0000;
                    T6 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
            } else if (S4 != 0) {
                AT = 0xFFFF0000;
                if (S5 != 0) {
                    T6 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
            } else {
                T6 = *(Wp + 312);
                if (S7 != 0) {
                    T7 = (uint32_t)*(Wp + 313) << 5; T8 = (uint32_t)*(Wp + 314) << 5;
                    T6 <<= 5;
                    q.light = 5; q.n[2] = WR(260); q.n[3] = T6; q.n[4] = T7; q.n[5] = T8;
                    T6 = T2 >> 16; T7 = T3 >> 16;
                    *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                    if (e2) {
                        track_replay(c, &q);
                        q.valid = 0;
                        T6 = 0xE2000000;
                        RW(S0 + 8, 0); RW(S0 + 4, T6);
                        T6 = RR(V0);
                        WW(260, c->gte_d[22]);
                        T7 = (S0 << 8) >> 8;
                        T8 = 0x02000000;
                        T6 |= T8;
                        RW(V0, T7); RW(S0, T6);
                        S0 += 12;
                    }
                    WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0);
                    RA = e2 ? 0x8006B37C : 0x8006A86C;
                    WW(192, T1);
                    if (!e2) { track_replay(c, &q); q.valid = 0; }
                    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                    track_d004 = 1;
                    if (e2) { F_8006B73C(c); RR_AFTER_CALL(0x8006B37C); rr_fn_pc = 0x8006AF94; }
                    else { F_8006ABD0(c); RR_AFTER_CALL(0x8006A86C); rr_fn_pc = 0x8006A4D0; }
                    memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                    gte_load(&g, c);
                    rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                    w = A0; Wp = PTR(w);
                    T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                    if (e2) {
                        T2 = RR(T0 + 52);
                        RW(S0 + 8, 0); RW(S0 + 4, T2);
                        T2 = RR(V0);
                        T3 = (S0 << 8) >> 8;
                        T4 = 0x02000000;
                        T2 |= T4;
                        RW(V0, T3); RW(S0, T2);
                        S0 += 12;
                    }
                    continue;
                }
            }
            if (e2) {
                RW(S0 + 24, T2); RW(S0 + 32, T3);
                *(uint16_t *)RP(S0 + 40) = (uint16_t)T4; *(uint16_t *)RP(S0 + 48) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                T6 = WR(312);
                RW(S0 + 20, T2); RW(S0 + 28, T3); RW(S0 + 36, T4); RW(S0 + 44, T5);
                RW(S0 + 16, T6);
                T2 = 0xE2000000;
                RW(S0 + 4, T2); RW(S0 + 8, 0); RW(S0 + 56, T2); RW(S0 + 60, T7);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                T4 = T3 + 12; T5 = T4 + 40;
                T6 = 0x02000000;
                T2 |= T6; T4 |= T6;
                T6 = 0x09000000; T3 |= T6;
                RW(V0, T5); RW(S0, T2); RW(S0 + 12, T3); RW(S0 + 52, T4);
                S0 += 64;
                continue;
            }
            RW(S0 + 12, T2); RW(S0 + 20, T3);
            *(uint16_t *)RP(S0 + 28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 36) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            T6 = WR(312);
            RW(S0 + 8, T2); RW(S0 + 16, T3); RW(S0 + 24, T4); RW(S0 + 32, T5);
            RW(S0 + 4, T6);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            AT = 0x09000000;
            T2 |= AT;
            RW(V0, T3); RW(S0, T2);
            S0 += 40;
        }
    }
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}

#ifdef DISP_TIME
uint32_t subt_t[10], subt_n[10];
#define SUBT_BEGIN() uint32_t subt0_ = hw_sysclk()
#define SUBT_END(i) (subt_t[i] += hw_sysclk() - subt0_, subt_n[i]++)
#define SUBT_CNT(i) (subt_n[i]++)
#define SUBT_ADD(i, v) (subt_n[i] += (v) & 0xFFFF)
#ifdef T5_NOIRQ
#define SUBT_Q0() uint32_t ime_ = REG_IME; REG_IME = 0; uint32_t tq_ = hw_sysclk()
#define SUBT_T5() (subt_t[5] += hw_sysclk() - tq_, REG_IME = ime_)
#else
#define SUBT_Q0() uint32_t tq_ = hw_sysclk()
#define SUBT_T5() SUBT_T(5, tq_)
#endif
#define SUBT_Q0_UNUSED
#define SUBT_Q1(v) uint32_t v = hw_sysclk()
#define SUBT_T(i, t0) (subt_t[i] += hw_sysclk() - (t0))
#else
#define SUBT_Q0() do { } while (0)
#define SUBT_T5() do { } while (0)
#define SUBT_Q1(v) do { } while (0)
#define SUBT_T(i, t0) do { } while (0)
#define SUBT_ADD(i, v) do { } while (0)
#define SUBT_BEGIN() do { } while (0)
#define SUBT_END(i) do { } while (0)
#define SUBT_CNT(i) do { } while (0)
#endif
void F_800659D0(R3K *c);
#ifdef T5_DIRECT

extern volatile int t5_3d;
extern void gpu_t5_obj(const int32_t *r, int32_t tx, int32_t ty, int32_t tz, uint32_t h, int32_t ofx, int32_t ofy);
extern int gpu_t5_quad3(uint32_t ot, uint32_t col, const uint32_t *xy, const uint32_t *zz, const uint32_t *uv, int flip, const uint32_t *gc, uint32_t texwin);
static int32_t t3_ir0;
static int t3_skip;
#ifndef T3_NEAR
#define T3_NEAR 64
#endif

ARM_CODE static __attribute__((noinline)) uint32_t t3_prep(Gte *g, const uint32_t *k, const int32_t *fc, uint32_t T0,
    const uint32_t *mxy, const uint32_t *mz, uint32_t foff, uint32_t noff, uint32_t *col, int *far, const uint8_t *Wp)
{
    int32_t sz[4], vmin = 0x7FFFFFFF;
    for (int i = 0; i < 4; i++) {
        int32_t x = (int16_t)mxy[i], y = (int16_t)(mxy[i] >> 16), zm = (int16_t)mz[i];
        int32_t vz = g->tz + (int32_t)(((int64_t)g->r[6] * x + (int64_t)g->r[7] * y + (int64_t)g->r[8] * zm) >> 12);
        vmin = vz < vmin ? vz : vmin;
        sz[i] = vz < 0 ? 0 : vz > 0xFFFF ? 0xFFFF : vz;
    }
    t3_skip = 0;
    if (vmin < T3_NEAR) return 0;

    uint32_t o3 = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g->zsf4 * (sz[0] + sz[1] + sz[2] + sz[3])) >> 12), 0, 0xFFFF);
    uint32_t v0 = (uint32_t)((int32_t)o3 >> (WR(96) & 31));
    t3_skip = 1;
    if (v0 >= 448) return 0;
    if (v0 == 0 && !(sz[0] > 290 || sz[1] > 290 || sz[2] > 290 || sz[3] > 290)) return 0;
    t3_skip = 0;
    *far = (int32_t)WH(92) < (int32_t)o3;
    uint32_t s6 = *(uint16_t *)RP(T0 + 36) >> 8;
    int er = 0; uint32_t z_; t3_ir0 = 0;
    (void)TRK_RTP(g, k, mxy[3], mz[3], &z_, &er, 1, &t3_ir0);
    *col = dpcs(RR(T0 + (*far ? foff : noff)), fc, t3_ir0);
    return ((v0 + s6) << 2) + 512 + WR(4);
}

static inline void t3_uv(uint32_t T0, int far, uint32_t *uv3)
{
    uint32_t u0 = RR(T0 + 24), u1 = RR(T0 + 28), u23 = RR(T0 + 32);
    uv3[0] = u0; uv3[1] = u1; uv3[2] = u23 & 0xFFFF; uv3[3] = u23 >> 16;
    if (far && (*(uint16_t *)RP(T0 + 36) & 1)) {
        uv3[0] = ((u0 >> 1) & 0x7F7F) | (u0 & 0xFFFF0000u); uv3[1] = ((u1 >> 1) & 0x7F7F) | (u1 & 0xFFFF0000u);
        uv3[2] = (uv3[2] >> 1) & 0x7F7F; uv3[3] = (uv3[3] >> 1) & 0x7F7F;
    }
}

#define T3_QUAD(FOFF, NOFF, GOUR, E2OFF) \
    if (t5_3d_on) { \
        const uint32_t mxy_[4] = { T2, T4, T6, T8 }, mz_[4] = { T3, T5, T7, T9 }; \
        uint32_t col3_ = 0; int far3_ = 0; \
        uint32_t ot3_ = t3_prep(&g, k, fc, T0, mxy_, mz_, FOFF, NOFF, &col3_, &far3_, Wp); \
        if (!ot3_) { if (t3_skip) continue; goto t3_pk; } \
        uint32_t uv3_[4], gc3_[4], tw_ = 0; \
        t3_uv(T0, far3_, uv3_); \
        if (E2OFF) { tw_ = RR(T0 + (E2OFF)); if (far3_ && (*(uint16_t *)RP(T0 + 36) & 1)) tw_ = (tw_ >> 1) & 0x7BDEF; } \
        uint32_t rgbc3_ = RR(T0 + (far3_ ? (FOFF) : (NOFF))); \
        int gour_ = (GOUR) && !far3_; \
        if (gour_) { \
            uint32_t code_ = rgbc3_ & 0xFF000000u; \
            gc3_[0] = col3_; \
            gc3_[1] = dpcs((RR(T0 + 52) & 0xFFFFFF) | code_, fc, t3_ir0); \
            gc3_[2] = dpcs((RR(T0 + 56) & 0xFFFFFF) | code_, fc, t3_ir0); \
            gc3_[3] = dpcs((RR(T0 + 60) & 0xFFFFFF) | code_, fc, t3_ir0); \
        } \
        if (gpu_t5_quad3(ot3_, col3_, mxy_, mz_, uv3_, WR(100) != 0, gour_ ? gc3_ : NULL, tw_)) { \
            q.valid = 1; q.light = 6; q.n[0] = rgbc3_;     \
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9; \
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc; \
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col3_; rgbc = rgbc3_; \
            if (gour_) { \
                q.light = 7; q.n[1] = RR(T0 + 52); q.n[2] = RR(T0 + 56); q.n[3] = RR(T0 + 60); \
                rgb[0] = gc3_[1]; rgb[1] = gc3_[2]; rgb[2] = gc3_[3]; \
            } \
            WW(312, col3_); \
            continue; \
        } \
    } \
    t3_pk:;
#ifndef T3_MASK
#define T3_MASK 0x1E0
#endif
#define T3_OBJ(N) int t5_3d_on = t5_3d && (T3_MASK >> (N) & 1); if (t5_3d_on) gpu_t5_obj(g.r, g.tx, g.ty, g.tz, g.h, g.ofx, g.ofy)
#else
#define T3_QUAD(FOFF, NOFF, GOUR, E2OFF)
#define T3_OBJ(N)
#endif
#ifdef FARCAP
extern volatile int32_t far_cap;
#endif

#ifndef T5_PRE
#define T5_PRE 0
#endif
#if T5_PRE
volatile uint32_t t5p_chk[12] = { 0x52503554u, 0x314B4345u };

static inline __attribute__((always_inline)) int32_t rot_z(const Gte *g, uint32_t xy, uint32_t zw)
{
    if (g->small) {
        const uint32_t *rk = g->rk;
        int32_t s3 = __smlabb((int32_t)rk[4], (int32_t)zw, __smlatt((int32_t)rk[3], (int32_t)xy, __smulbb((int32_t)rk[3], (int32_t)xy)));
        return (int32_t)((uint32_t)g->tz + (uint32_t)(s3 >> 12));
    }
    int32_t vx = LO(xy), vy = HI(xy), vz = LO(zw);
    return (int32_t)((((int64_t)g->tz << 12) + (int64_t)g->r[6] * vx + (int64_t)g->r[7] * vy + (int64_t)g->r[8] * vz) >> 12);
}
static inline __attribute__((always_inline)) void rot_xy(const Gte *g, uint32_t xy, uint32_t zw, int32_t *m1, int32_t *m2)
{
    if (g->small) {
        const uint32_t *rk = g->rk;
        int32_t s1 = __smlabb((int32_t)rk[1], (int32_t)zw, __smlatt((int32_t)rk[0], (int32_t)xy, __smulbb((int32_t)rk[0], (int32_t)xy)));
        int32_t s2 = __smlatb((int32_t)rk[2], (int32_t)zw, __smlabt((int32_t)rk[2], (int32_t)xy, __smultb((int32_t)rk[1], (int32_t)xy)));
        *m1 = (int32_t)((uint32_t)g->tx + (uint32_t)(s1 >> 12));
        *m2 = (int32_t)((uint32_t)g->ty + (uint32_t)(s2 >> 12));
        return;
    }
    int32_t vx = LO(xy), vy = HI(xy), vz = LO(zw);
    *m1 = (int32_t)((((int64_t)g->tx << 12) + (int64_t)g->r[0] * vx + (int64_t)g->r[1] * vy + (int64_t)g->r[2] * vz) >> 12);
    *m2 = (int32_t)((((int64_t)g->ty << 12) + (int64_t)g->r[3] * vx + (int64_t)g->r[4] * vy + (int64_t)g->r[5] * vz) >> 12);
}

static inline __attribute__((always_inline)) uint32_t t5_side(const Gte *g, int32_t m1, int32_t m2, int32_t m3, const int32_t *bd)
{
    uint32_t sz = (uint32_t)clampi(m3, 0, 0xFFFF);
    if (sz * 2 <= g->h + 4) return 0;
    int32_t i1 = clampi(m1, -0x8000, 0x7FFF), i2 = clampi(m2, -0x8000, 0x7FFF);
    int64_t nx = ((int64_t)g->h * i1) << 16, ny = ((int64_t)g->h * i2) << 16;
    uint32_t o = 0;
    if (bd[1] < 0x3FF - 4 && nx > ((((int64_t)bd[1] + 3) << 16) - g->ofx) * (int64_t)sz) o |= 1;
    if (bd[0] > -0x400 + 4 && nx < ((((int64_t)bd[0] - 3) << 16) - g->ofx) * (int64_t)sz) o |= 2;
    if (bd[3] < 0x3FF - 4 && ny > ((((int64_t)bd[3] + 3) << 16) - g->ofy) * (int64_t)sz) o |= 4;
    if (bd[2] > -0x400 + 4 && ny < ((((int64_t)bd[2] - 3) << 16) - g->ofy) * (int64_t)sz) o |= 8;
    return o;
}
static inline __attribute__((always_inline)) int tq_pre(const Gte *g, int32_t m[4][3], uint8_t *Wp, int cap, uint32_t x0, uint32_t z0, uint32_t x1, uint32_t z1, uint32_t x2, uint32_t z2, uint32_t x3, uint32_t z3)
{
    const uint32_t vxy[4] = { x0, x1, x2, x3 }, vzw[4] = { z0, z1, z2, z3 };
    uint32_t z[4], zm = 0xFFFF, zs = 0;
    for (int i = 0; i < 4; i++) { m[i][2] = rot_z(g, vxy[i], vzw[i]); z[i] = (uint32_t)clampi(m[i][2], 0, 0xFFFF); zs += z[i]; if (z[i] < zm) zm = z[i]; }
    uint32_t sw = WR(96);
    int r = 0;
#ifdef FARCAP
    if (cap && far_cap < 448 && (int32_t)sw >= 0 && ((int32_t)(((int64_t)(int32_t)g->zsf4 * 4 * zm) >> 12) >> (sw & 31)) >= far_cap) r = 1;
#else
    (void)cap; (void)zm;
#endif
    if (!r) {
        uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g->zsf4 * zs) >> 12), 0, 0xFFFF);
        uint32_t v0 = (uint32_t)((int32_t)otz >> (sw & 31));
        if (v0 >= 448) r = 2;
        else if (v0 == 0 && z[0] <= 290 && z[1] <= 290 && z[2] <= 290 && z[3] <= 290) r = 3;
    }
    if (r && T5_PRE != 2) return r;
    for (int i = 0; i < 4; i++) rot_xy(g, vxy[i], vzw[i], &m[i][0], &m[i][1]);
    if (r) return r;
    int32_t bd[4] = { (int32_t)WH(108), (int32_t)WH(112), (int32_t)WH(110), (int32_t)WH(114) };
    uint32_t o = t5_side(g, m[0][0], m[0][1], m[0][2], bd);
    for (int i = 1; o && i < 4; i++) o &= t5_side(g, m[i][0], m[i][1], m[i][2], bd);
    return o ? 4 : 0;
}
#if T5_PRE == 2
static inline __attribute__((always_inline)) void tq_verify(const Gte *g, const int32_t *m, uint32_t xy, uint32_t zw)
{
    int32_t a, b, c3; rot3(g, xy, zw, &a, &b, &c3);
    if (a != m[0] || b != m[1] || c3 != m[2]) t5p_chk[8]++;
}
#define TQ_PRE(CAP) int32_t pm[4][3]; int tqp_ = tq_pre(&g, pm, Wp, CAP, T2, T3, T4, T5, T6, T7, T8, T9); \
    t5p_chk[2]++; if (tqp_) t5p_chk[2 + tqp_]++;
#define TQ_RTP(I, XY, ZW, SZ, ERR, DQ, IR) (tq_verify(&g, pm[I], (XY), (ZW)), TRK_RTP(&g, k, (XY), (ZW), SZ, ERR, DQ, IR))
#define TQ_DRAWN() if (tqp_) t5p_chk[7]++;
#elif defined(TQ_AB)
volatile uint32_t tq_ab[8] = { 0x42415154u, 0x314B4C42u };
static int tq_cur;
#define TQ_PRE(CAP) int32_t pm[4][3]; tq_ab[3 + 2 * tq_cur]++; if (tq_cur && tq_pre(&g, pm, Wp, CAP, T2, T3, T4, T5, T6, T7, T8, T9)) continue;
#define TQ_RTP(I, XY, ZW, SZ, ERR, DQ, IR) (tq_cur ? rtpm_(&g, k, pm[I][0], pm[I][1], pm[I][2], SZ, ERR, DQ, IR) : TRK_RTP(&g, k, (XY), (ZW), SZ, ERR, DQ, IR))
#define TQ_DRAWN()
#define TQ_WRAP(X) { extern uint32_t hw_sysclk(void), hw_frames(void); tq_cur = (hw_frames() / 60) & 1; uint32_t t0_ = hw_sysclk(); X; tq_ab[2 + 2 * tq_cur] += (hw_sysclk() - t0_) / 33; }
#else
#define TQ_PRE(CAP) int32_t pm[4][3]; if (tq_pre(&g, pm, Wp, CAP, T2, T3, T4, T5, T6, T7, T8, T9)) { SUBT_CNT(9); continue; }
#define TQ_RTP(I, XY, ZW, SZ, ERR, DQ, IR) rtpm_(&g, k, pm[I][0], pm[I][1], pm[I][2], SZ, ERR, DQ, IR)
#define TQ_DRAWN()
#endif
#else
#define TQ_PRE(CAP)
#define TQ_RTP(I, XY, ZW, SZ, ERR, DQ, IR) TRK_RTP(&g, k, (XY), (ZW), SZ, ERR, DQ, IR)
#define TQ_DRAWN()
#endif
#ifndef TQ_WRAP
#define TQ_WRAP(X) X;
#endif
ARM_CODE RR_PIN __attribute__((noinline)) static void track5_run(R3K *c)
{
    const uint32_t stride = 48;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;
    S1 = 0; S2 = R32(A1);
    T4 = WR(216); T5 = WR(220); T6 = WR(224);
    c->gte_c[RFC] = T4; c->gte_c[GFC] = T5; c->gte_c[BFC] = T6;
    int32_t fc[3] = { (int32_t)T4, (int32_t)T5, (int32_t)T6 };
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
#ifdef FARCAP
    extern volatile int32_t fade_on, fade_pct;
    int32_t fade_len = far_cap * fade_pct / 100; if (fade_len < 8) fade_len = 8;
    const int fade_go = fade_on && far_cap < 448;
    const int32_t fade_k = (13 << 16) / fade_len;
    uint32_t fade_lv = 0;
#endif
#ifdef T5_DIRECT
    T3_OBJ(5);
#endif
    BfPre bf; bf_setup(&bf, &g);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + 40); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(0x800F4A00);
        SUBT_ADD(5, T1);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
#ifdef T5_RTPT
            { uint32_t t0_ = hw_sysclk(), zz; int ee = 0; int32_t i0;
              volatile uint32_t sink = TRK_RTP(&g, k, T2, T3, &zz, &ee, 0, NULL) + TRK_RTP(&g, k, T4, T5, &zz, &ee, 0, NULL)
                  + TRK_RTP(&g, k, T6, T7, &zz, &ee, 1, NULL) + TRK_RTP(&g, k, T8, T9, &zz, &ee, 1, &i0) + (uint32_t)ee + (uint32_t)i0; (void)sink;
              subt_t[8] += hw_sysclk() - t0_; subt_n[8]++;
              t0_ = hw_sysclk();
              volatile int32_t s2 = nclip(T2, T4, T6) + nclip(T4, T6, T8); (void)s2;
              subt_t[9] += hw_sysclk() - t0_; subt_n[9]++; }
#endif
#if T5_PRE
            TQ_PRE(1)
#elif defined(FARCAP)

            if (far_cap < 448) {
                const uint32_t vxy[4] = { T2, T4, T6, T8 }, vz[4] = { T3, T5, T7, T9 };
                int32_t zn = 0x7FFFFFFF;
                for (int i = 0; i < 4; i++) {
                    int32_t x = (int16_t)vxy[i], y = (int16_t)(vxy[i] >> 16), z = (int16_t)vz[i];
                    int32_t zv = g.tz + ((g.r[6] * x + g.r[7] * y + g.r[8] * z) >> 12);
                    if (zv < zn) zn = zv;
                }
                int32_t est = (int32_t)(((int64_t)(int32_t)g.zsf4 * 4 * zn) >> 12) >> (WR(96) & 31);
                if (est >= far_cap) { SUBT_CNT(9); continue; }
            }
#endif
            BF_Q(T2, T3, T4, T5, T6, T7, T8, T9)
#ifdef T5_DIRECT
            T3_QUAD(44, 44, 0, 0)
#endif
            SUBT_Q0();
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int er1 = 0, er2 = 0;
            int32_t ir0 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = TQ_RTP(0, T2, T3, &z0, &er1, 0, NULL), p1 = TQ_RTP(1, T4, T5, &z1, &er1, 0, NULL), p2 = TQ_RTP(2, T6, T7, &z2, &er1, 1, NULL);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8);
            S4 = RR(T0 + 44);
            WW(344, T9); WW(312, S4);
            A2 = *(uint16_t *)RP(T0 + 36);
            S6 = RR(T0 + 40);
            A3 = A2 >> 8; WW(104, A3);
            A2 &= 1;
            T2 = p0; T3 = p1; T4 = p2;
            S3 = er1 ? 0x80000000u : 0;
            WW(244, T2); WW(248, T3);
            int32_t nc1 = nclip(p0, p1, p2);
            WW(252, T4); WW(260, S6);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            S6 >>= 31;
            uint32_t p3 = TQ_RTP(3, T8, T9, &z3, &er2, 1, &ir0);
            S6 <<= 1;
            T8 = RR(T0 + 24); T9 = RR(T0 + 28);
            WW(176, T8);
            T8 = RR(T0 + 32);
            WW(180, T9); WW(184, T8);
            T5 = p3;
            S5 = er2 ? 0x80000000u : 0;
            WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T8 = WH(254); T9 = WH(258);
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            AT = 0 < (int32_t)AT;
            S5 = (uint32_t)nc2;
            RA = S4 ^ AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            V0 = WR(96);
#ifdef FARCAP

            fade_lv = 0;
            if (far_cap < 448 && (int32_t)V0 >= 0) {
                uint32_t zm = z0 < z1 ? z0 : z1, zm2 = z2 < z3 ? z2 : z3;
                if (zm2 < zm) zm = zm2;
                int32_t dn = (int32_t)(((int64_t)(int32_t)g.zsf4 * 4 * zm) >> 12) >> (V0 & 31);
                if (dn >= far_cap) { SUBT_T5(); continue; }
                int32_t d = far_cap - dn;
                if (fade_go && d < fade_len) fade_lv = 1 + (uint32_t)((d * fade_k) >> 16);
            }
#endif
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V1 = WH(92);
            SUBT_T5();
            BF_C(RA, er1 | er2) if (RA == 0) continue;
            SUBT_CNT(6); SUBT_Q1(tb_);
            RA = 0x800654AC;
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            S7 = WH(94);
            S4 = (int32_t)V1 < (int32_t)S6;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S5 = S4 & A2;
                if (AT != 0) continue;
            } else {
                S7 = RHS(T0 + 38);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) { S6 = WR(104); continue; }
            }
            TQ_DRAWN()
            S6 = WR(104);
            rgbc = WR(312);
            AT = WR(4);
            V0 += S6;
            q.light = 6; q.n[0] = rgbc;
            uint32_t col = dpcs(rgbc, fc, ir0);
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            V0 <<= 2; V0 += 512; V0 += AT;
            T2 = WR(176); T3 = WR(180); T4 = WR(184);
            T5 = T4 >> 16;
            WW(312, col);
            if (S4 != 0) {
                AT = 0xFFFF0000;
                if (S5 != 0) {
                    T6 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
            } else {
                T6 = T2 >> 16;
                if (S7 != 0) {
                    T7 = T3 >> 16;
                    *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                    WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0);
                    RA = 0x8006566C;
                    WW(192, T1);
                    track_replay(c, &q);
                    q.valid = 0;
                    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                    track_d004 = 1;
                    SUBT_BEGIN(); F_800659D0(c); SUBT_END(0);
                    RR_AFTER_CALL(0x8006566C);
                    rr_fn_pc = 0x800652EC;
                    memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                    gte_load(&g, c);
                    rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                    fc[0] = (int32_t)c->gte_c[RFC]; fc[1] = (int32_t)c->gte_c[GFC]; fc[2] = (int32_t)c->gte_c[BFC];
                    w = A0; Wp = PTR(w);
                    T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                    continue;
                }
            }
            SUBT_T(6, tb_);
            SUBT_Q1(tc_);
#ifdef T5_DIRECT
            {   extern volatile int t5_direct; extern int gpu_t5_quad(uint32_t ot, uint32_t col, const uint32_t *xy, const uint32_t *uv);
                if (t5_direct) {
                    uint32_t xy[4] = { WR(244), WR(248), WR(252), WR(256) }, uv[4] = { T2, T3, T4 & 0xFFFF, T5 & 0xFFFF };
                    if (gpu_t5_quad(V0, WR(312), xy, uv)) { SUBT_T(7, tc_); continue; }
                }
            }
#endif
#ifdef FARCAP
            T3 |= fade_lv << 28;
#endif
            RW(S0 + 12, T2); RW(S0 + 20, T3);
            *(uint16_t *)RP(S0 + 28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 36) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            T6 = WR(312);
            RW(S0 + 8, T2); RW(S0 + 16, T3); RW(S0 + 24, T4); RW(S0 + 32, T5);
            RW(S0 + 4, T6);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            AT = 0x09000000;
            T2 |= AT;
            RW(V0, T3); RW(S0, T2);
            S0 += 40;
            SUBT_T(7, tc_); SUBT_CNT(7);
        }
    }
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}
#undef LHS
ARM_CODE static void track5_native(R3K *c) { SUBT_BEGIN(); TQ_WRAP(track5_run(c)) SUBT_END(4); }

void F_800641A4(R3K *c);
static void track6_replay(R3K *c, const TrackLast *q)
{
    TrackLast p = *q;
    if (p.light == 7) p.light = 6;
    track_replay(c, &p);
    if (q->light == 7) {
        uint32_t *d = c->gte_d;
        d[20] = q->n[1]; d[21] = q->n[2]; d[22] = q->n[3];
        gte_cmd(c, 0xF8002A);
    }
}
ARM_CODE RR_PIN __attribute__((noinline)) static void track6_run(R3K *c)
{
    const uint32_t stride = 64;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;
    S1 = 0; S2 = R32(A1);
    T4 = WR(216); T5 = WR(220); T6 = WR(224);
    c->gte_c[RFC] = T4; c->gte_c[GFC] = T5; c->gte_c[BFC] = T6;
    int32_t fc[3] = { (int32_t)T4, (int32_t)T5, (int32_t)T6 };
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
    T3_OBJ(6);
    BfPre bf; bf_setup(&bf, &g);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + 32); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(0x800F4A40);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
            TQ_PRE(0)
            BF_Q(T2, T3, T4, T5, T6, T7, T8, T9)
            T3_QUAD(40, 48, 1, 0)
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int er1 = 0, er2 = 0;
            int32_t ir0 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = TQ_RTP(0, T2, T3, &z0, &er1, 0, NULL), p1 = TQ_RTP(1, T4, T5, &z1, &er1, 0, NULL), p2 = TQ_RTP(2, T6, T7, &z2, &er1, 1, NULL);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8); WW(344, T9);
            S4 = RR(T0 + 48); S5 = RR(T0 + 52); S6 = RR(T0 + 56); S7 = RR(T0 + 60);
            T2 = p0; T3 = p1; T4 = p2;
            S3 = er1 ? 0x80000000u : 0;
            WW(312, S4);
            int32_t nc1 = nclip(p0, p1, p2);
            WW(324, S5); WW(336, S6); WW(348, S7);
            A2 = *(uint16_t *)RP(T0 + 36);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            WW(244, T2);
            uint32_t p3 = TQ_RTP(3, T8, T9, &z3, &er2, 1, &ir0);
            WW(248, T3); WW(252, T4);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250); T8 = WH(254);
            S6 = RR(T0 + 44);
            A3 = A2 >> 8; WW(104, A3);
            A2 &= 1;
            T5 = p3;
            S5 = er2 ? 0x80000000u : 0;
            WW(260, S6); WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T9 = WH(258);
            S6 >>= 31; S6 <<= 1;
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            S5 = (uint32_t)nc2;
            AT = 0 < (int32_t)AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            RA = S4 ^ AT;
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V0 = WR(96);
            BF_C(RA, er1 | er2) if (RA == 0) continue;
            V1 = WH(92);
            RA = 0x80063BCC;
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            S7 = WH(94);
            S4 = (int32_t)V1 < (int32_t)S6;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S7 = RR(T0 + 40);
                if (AT != 0) continue;
                S5 = S4 & A2;
                WW(312, S7);
            } else {
                S7 = RHS(T0 + 38);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) { S6 = WR(104); continue; }
            }
            TQ_DRAWN()
            S6 = WR(104);
            rgbc = WR(312);
            AT = WR(4);
            V0 += S6;
            q.light = 6; q.n[0] = rgbc;
            uint32_t col = dpcs(rgbc, fc, ir0);
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            V0 <<= 2; V0 += 512; V0 += AT;
            T2 = RR(T0 + 24); T4 = RR(T0 + 32); T3 = RR(T0 + 28);
            T5 = T4 >> 16;
            if (S4 != 0) {
                RW(S0 + 4, col);
                AT = 0xFFFF0000;
                if (S5 != 0) {
                    T6 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
                RW(S0 + 12, T2); RW(S0 + 20, T3);
                *(uint16_t *)RP(S0 + 28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 36) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                RW(S0 + 8, T2); RW(S0 + 16, T3); RW(S0 + 24, T4); RW(S0 + 32, T5);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                AT = 0x09000000;
                T2 |= AT;
                RW(V0, T3); RW(S0, T2);
                S0 += 40;
                continue;
            }
            WW(312, col);
            rgb[0] = WR(324); rgb[1] = WR(336); rgb[2] = WR(348);
            q.light = 7; q.n[1] = rgb[0]; q.n[2] = rgb[1]; q.n[3] = rgb[2];
            T6 = T2 >> 16;
            {
                uint32_t code = rgbc & 0xFF000000u;
                uint32_t d0 = dpcs((rgb[0] & 0xFFFFFF) | code, fc, ir0);
                uint32_t d1 = dpcs((rgb[1] & 0xFFFFFF) | code, fc, ir0);
                uint32_t d2 = dpcs((rgb[2] & 0xFFFFFF) | code, fc, ir0);
                rgb[0] = d0; rgb[1] = d1; rgb[2] = d2;
            }
            if (S7 != 0) {
                T7 = T3 >> 16;
                *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0); WW(192, T1);
                RA = 0x80063DF0;
#ifndef T6_LIGHT
#define T6_LIGHT 1
#endif
                if (T6_LIGHT) {
                    c->gte_d[20] = rgb[0]; c->gte_d[21] = rgb[1]; c->gte_d[22] = rgb[2];
                } else track6_replay(c, &q);
                q.valid = 0;
                memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                track_d004 = 1;
                SUBT_BEGIN(); F_800641A4(c); SUBT_END(1);
                RR_AFTER_CALL(0x80063DF0);
                rr_fn_pc = 0x80063A0C;
                memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                gte_load(&g, c);
                rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                fc[0] = (int32_t)c->gte_c[RFC]; fc[1] = (int32_t)c->gte_c[GFC]; fc[2] = (int32_t)c->gte_c[BFC];
                w = A0; Wp = PTR(w);
                T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                continue;
            }
            RW(S0 + 12, T2); RW(S0 + 24, T3);
            *(uint16_t *)RP(S0 + 36) = (uint16_t)T4; *(uint16_t *)RP(S0 + 48) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            RW(S0 + 8, T2); RW(S0 + 20, T3); RW(S0 + 32, T4); RW(S0 + 44, T5);
            T2 = WR(312);
            RW(S0 + 16, rgb[0]); RW(S0 + 28, rgb[1]); RW(S0 + 40, rgb[2]);
            RW(S0 + 4, T2);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            AT = 0x0C000000;
            T2 |= AT;
            RW(V0, T3); RW(S0, T2);
            S0 += 52;
        }
    }
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track6_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}
ARM_CODE static void track6_native(R3K *c) { TQ_WRAP(track6_run(c)) }

void F_8006652C(R3K *c);
ARM_CODE RR_PIN __attribute__((noinline)) static void track7_run(R3K *c)
{
    const uint32_t stride = 52;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;
    S1 = 0; S2 = R32(A1);
    T4 = WR(216); T5 = WR(220); T6 = WR(224);
    c->gte_c[RFC] = T4; c->gte_c[GFC] = T5; c->gte_c[BFC] = T6;
    int32_t fc[3] = { (int32_t)T4, (int32_t)T5, (int32_t)T6 };
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
    T3_OBJ(7);
    BfPre bf; bf_setup(&bf, &g);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + 44); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(0x800ABC84);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
            TQ_PRE(0)
            BF_Q(T2, T3, T4, T5, T6, T7, T8, T9)
            T3_QUAD(44, 44, 0, 48)
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int er1 = 0, er2 = 0;
            int32_t ir0 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = TQ_RTP(0, T2, T3, &z0, &er1, 0, NULL), p1 = TQ_RTP(1, T4, T5, &z1, &er1, 0, NULL), p2 = TQ_RTP(2, T6, T7, &z2, &er1, 1, NULL);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8);
            S4 = RR(T0 + 44);
            WW(344, T9); WW(312, S4);
            A2 = *(uint16_t *)RP(T0 + 36);
            S6 = RR(T0 + 40);
            A3 = A2 >> 8; WW(104, A3);
            A2 &= 1;
            T2 = p0; T3 = p1; T4 = p2;
            S3 = er1 ? 0x80000000u : 0;
            WW(244, T2); WW(248, T3);
            int32_t nc1 = nclip(p0, p1, p2);
            WW(252, T4); WW(260, S6);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            S6 >>= 31;
            uint32_t p3 = TQ_RTP(3, T8, T9, &z3, &er2, 1, &ir0);
            S6 <<= 1;
            T8 = RR(T0 + 24); T9 = RR(T0 + 28);
            WW(176, T8);
            T8 = RR(T0 + 32);
            WW(180, T9); WW(184, T8);
            T5 = p3;
            S5 = er2 ? 0x80000000u : 0;
            WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T8 = WH(254); T9 = WH(258);
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            AT = 0 < (int32_t)AT;
            S5 = (uint32_t)nc2;
            RA = S4 ^ AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            V0 = WR(96);
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V1 = WH(92);
            BF_C(RA, er1 | er2) if (RA == 0) continue;
            RA = 0x80065F64;
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            S7 = WH(94);
            S4 = (int32_t)V1 < (int32_t)S6;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S5 = S4 & A2;
                if (AT != 0) continue;
            } else {
                S7 = RHS(T0 + 38);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) { S6 = WR(104); continue; }
            }
            TQ_DRAWN()
            S6 = WR(104);
            rgbc = WR(312);
            AT = WR(4);
            V0 += S6;
            q.light = 6; q.n[0] = rgbc;
            uint32_t col = dpcs(rgbc, fc, ir0);
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            V0 <<= 2; V0 += 512; V0 += AT;
            T2 = WR(176); T3 = WR(180); T4 = WR(184);
            T7 = RR(T0 + 48);
            T5 = T4 >> 16;
            WW(312, col);
            if (S4 != 0) {
                AT = 0x70000;
                if (S5 != 0) {
                    AT = 0x7BDEF;
                    T7 = ((T7 >> 1) & AT) | 0xE2000000u;
                    AT = 0xFFFF0000;
                    T6 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T6;
                    T6 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T6;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
            } else {
                T6 = T2 >> 16;
                if (S7 != 0) {
                    T7 = T3 >> 16;
                    *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                    T6 = 0xE2000000u;
                    RW(S0 + 8, 0); RW(S0 + 4, T6);
                    T6 = RR(V0); T7 = (S0 << 8) >> 8; T8 = 0x2000000; T6 |= T8;
                    RW(V0, T7); RW(S0, T6);
                    S0 += 12;
                    WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0); WW(192, T1);
                    RA = 0x8006616C;
                    if (!T6_LIGHT) track_replay(c, &q);
                    q.valid = 0;
                    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                    track_d004 = 1;
                    SUBT_BEGIN(); F_8006652C(c); SUBT_END(2);
                    RR_AFTER_CALL(0x8006616C);
                    rr_fn_pc = 0x80065DA4;
                    memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                    gte_load(&g, c);
                    rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                    fc[0] = (int32_t)c->gte_c[RFC]; fc[1] = (int32_t)c->gte_c[GFC]; fc[2] = (int32_t)c->gte_c[BFC];
                    w = A0; Wp = PTR(w);
                    T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                    T2 = RR(T0 + 48);
                    RW(S0 + 8, 0); RW(S0 + 4, T2);
                    T2 = RR(V0); T3 = (S0 << 8) >> 8; T4 = 0x2000000; T2 |= T4;
                    RW(V0, T3); RW(S0, T2);
                    S0 += 12;
                    continue;
                }
            }
            RW(S0 + 0x18, T2); RW(S0 + 0x20, T3);
            *(uint16_t *)RP(S0 + 0x28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 0x30) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            T6 = WR(312);
            RW(S0 + 0x14, T2); RW(S0 + 0x1C, T3); RW(S0 + 0x24, T4); RW(S0 + 0x2C, T5);
            RW(S0 + 0x10, T6);
            T2 = 0xE2000000u;
            RW(S0 + 4, T2); RW(S0 + 8, 0); RW(S0 + 0x38, T2); RW(S0 + 0x3C, T7);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            T4 = T3 + 12; T5 = T4 + 0x28;
            T6 = 0x2000000; T2 |= T6; T4 |= T6;
            T6 = 0x9000000; T3 |= T6;
            RW(V0, T5); RW(S0, T2); RW(S0 + 0xC, T3); RW(S0 + 0x34, T4);
            S0 += 0x40;
        }
    }
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}
ARM_CODE static void track7_native(R3K *c) { TQ_WRAP(track7_run(c)) }

void F_80064E8C(R3K *c);
ARM_CODE RR_PIN __attribute__((noinline)) static void track8_run(R3K *c)
{
    const uint32_t stride = 68;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S3 R[19]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define S7 R[23]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    uint32_t lo = c->lo, hi = c->hi;
    S1 = 0; S2 = R32(A1);
    T4 = WR(216); T5 = WR(220); T6 = WR(224);
    c->gte_c[RFC] = T4; c->gte_c[GFC] = T5; c->gte_c[BFC] = T6;
    int32_t fc[3] = { (int32_t)T4, (int32_t)T5, (int32_t)T6 };
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    uint32_t rgb[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] }, rgbc = c->gte_d[6];
    TrackLast q; q.valid = 0;
    T3_OBJ(8);
    BfPre bf; bf_setup(&bf, &g);
    for (;;) {
        S1 += 1;
        T2 = S1 - S2;
        if ((int32_t)T2 > 0) break;
        T2 = (S1 << 2) + A1; T2 = R32(T2);
        T1 = R32(T2 + 36); T2 = stride;
        T0 = T1 >> 16; T1 &= 0xFFFF;
        lo = T0 * stride; hi = 0;
        T2 = R32(0x800ABC90);
        T0 = lo + T2;
        T0 -= stride;
        if (T1 == 0) continue;
        for (;;) {
            T0 += stride;
            if (T1 == 0) break;
            T1 -= 1;
            T2 = RR(T0); T3 = RR(T0 + 4); T4 = RR(T0 + 8);
            T5 = T3 >> 16; T3 &= 0xFFFF;
            T6 = RR(T0 + 12); T7 = RR(T0 + 16); T8 = RR(T0 + 20);
            T9 = T7 >> 16; T7 &= 0xFFFF;
            TQ_PRE(0)
            BF_Q(T2, T3, T4, T5, T6, T7, T8, T9)
            T3_QUAD(40, 48, 1, 64)
            q.valid = 1; q.light = 0;
            q.v[0] = T2; q.v[1] = T3; q.v[2] = T4; q.v[3] = T5; q.v[4] = T6; q.v[5] = T7; q.v[6] = T8; q.v[7] = T9;
            q.rgb[0] = rgb[0]; q.rgb[1] = rgb[1]; q.rgb[2] = rgb[2]; q.rgbc = rgbc;
            int er1 = 0, er2 = 0;
            int32_t ir0 = 0;
            uint32_t z0, z1, z2, z3;
            uint32_t p0 = TQ_RTP(0, T2, T3, &z0, &er1, 0, NULL), p1 = TQ_RTP(1, T4, T5, &z1, &er1, 0, NULL), p2 = TQ_RTP(2, T6, T7, &z2, &er1, 1, NULL);
            WW(304, T2); WW(308, T3); WW(316, T4); WW(320, T5);
            WW(328, T6); WW(332, T7); WW(340, T8); WW(344, T9);
            S4 = RR(T0 + 48); S5 = RR(T0 + 52); S6 = RR(T0 + 56); S7 = RR(T0 + 60);
            T2 = p0; T3 = p1; T4 = p2;
            S3 = er1 ? 0x80000000u : 0;
            WW(312, S4);
            int32_t nc1 = nclip(p0, p1, p2);
            WW(324, S5); WW(336, S6); WW(348, S7);
            A2 = *(uint16_t *)RP(T0 + 36);
            AT = WR(100);
            S4 = (uint32_t)nc1;
            WW(244, T2);
            uint32_t p3 = TQ_RTP(3, T8, T9, &z3, &er2, 1, &ir0);
            WW(248, T3); WW(252, T4);
            T2 = WH(244); T3 = WH(248); T4 = WH(252);
            T6 = WH(246); T7 = WH(250); T8 = WH(254);
            S6 = RR(T0 + 44);
            A3 = A2 >> 8; WW(104, A3);
            A2 &= 1;
            T5 = p3;
            S5 = er2 ? 0x80000000u : 0;
            WW(260, S6); WW(256, T5);
            int32_t nc2 = nclip(p1, p2, p3);
            T5 = WH(256); T9 = WH(258);
            S6 >>= 31; S6 <<= 1;
            S3 |= S5;
            S7 = S3 >> 31;
            S3 = S7 | S6;
            S4 = 0 < (int32_t)S4;
            S5 = (uint32_t)nc2;
            AT = 0 < (int32_t)AT;
            uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
            RA = S4 ^ AT;
            S5 = (int32_t)S5 < 0;
            S5 ^= AT;
            RA |= S5;
            V0 = WR(96);
            BF_C(RA, er1 | er2) if (RA == 0) continue;
            V1 = WH(92);
            RA = 0x800647D0;
            {
                int off = 0;
                S4 = WH(112); S5 = WH(108);
                if ((int32_t)S4 < (int32_t)T2 && (int32_t)S4 < (int32_t)T3 && (int32_t)S4 < (int32_t)T4 && (int32_t)S4 < (int32_t)T5) off = 1;
                S4 = WH(114);
                if (!off) {
                    if ((int32_t)T2 < (int32_t)S5 && (int32_t)T3 < (int32_t)S5 && (int32_t)T4 < (int32_t)S5 && (int32_t)T5 < (int32_t)S5) off = 1;
                    S5 = WH(110);
                    if (!off && (int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    if (!off && (int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
                AT = off;
            }
            S6 = otz;
            S7 = WH(94);
            S4 = (int32_t)V1 < (int32_t)S6;
            V0 = (uint32_t)((int32_t)S6 >> (V0 & 31));
            T2 = V0 < 448;
            if (!T2) continue;
            if (V0 == 0) {
                T2 = 290;
                T3 = z0; T4 = z1;
                T5 = 290 < (int32_t)T3;
                int go = 0;
                if (T5) { T5 = 290 < (int32_t)T4; go = 1; }
                else {
                    T5 = 290 < (int32_t)T4;
                    T3 = z2;
                    if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                    else {
                        T5 = 290 < (int32_t)T3;
                        T3 = z3;
                        if (T5) { T5 = 290 < (int32_t)T3; go = 1; }
                        else { T5 = 290 < (int32_t)T3; if (T5) go = 1; }
                    }
                }
                if (!go) continue;
            } else T2 = 290;
            {
                int32_t z = (int32_t)S6;
                if (S7 == 0) S7 = z >= 1008 ? 4 : z >= 816 ? 3 : z >= 608 ? 2 : z >= 384 ? 1 : 0;
                else S7 = z >= 908 ? 4 : z >= 716 ? 3 : z >= 508 ? 2 : z >= 284 ? 1 : 0;
            }
            S6 = S7;
            if (S4 != 0) {
                S5 = S4 & A2;
                if (AT != 0) continue;
                S7 = RR(T0 + 40);
                WW(312, S7);
            } else {
                S7 = RHS(T0 + 38);
                S5 = S4 & A2;
                S7 &= 0x3FF;
                A3 = S7 >> 5; A2 = S7 & 0x1F;
                A2 -= S6;
                A3 -= S6;
                if ((int32_t)A2 < 0) A2 = 0;
                if ((int32_t)A3 < 0) A3 = 0;
                S7 = (A2 | A3) != 0;
                if (AT != 0) continue;
            }
            TQ_DRAWN()
            S6 = WR(104);
            rgbc = WR(312);
            AT = WR(4);
            V0 += S6;
            q.light = 6; q.n[0] = rgbc;
            uint32_t col = dpcs(rgbc, fc, ir0);
            rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
            V0 <<= 2; V0 += 512; V0 += AT;
            T2 = RR(T0 + 24); T4 = RR(T0 + 32); T3 = RR(T0 + 28);
            T5 = T4 >> 16;
            if (S4 != 0) {
                RW(S0 + 0x10, col);
                T6 = RR(T0 + 64);
                if (S5 != 0) {
                    AT = 0x7BDEF;
                    T6 = ((T6 >> 1) & AT) | 0xE2000000u;
                    AT = 0xFFFF0000;
                    T7 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | T7;
                    T7 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | T7;
                    T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
                }
                RW(S0 + 0x18, T2); RW(S0 + 0x20, T3);
                *(uint16_t *)RP(S0 + 0x28) = (uint16_t)T4; *(uint16_t *)RP(S0 + 0x30) = (uint16_t)T5;
                T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
                RW(S0 + 0x14, T2); RW(S0 + 0x1C, T3); RW(S0 + 0x24, T4); RW(S0 + 0x2C, T5);
                T2 = 0xE2000000u;
                RW(S0 + 4, T2); RW(S0 + 8, 0); RW(S0 + 0x38, T2); RW(S0 + 0x3C, T6);
                T2 = RR(V0);
                T3 = (S0 << 8) >> 8;
                T4 = T3 + 12; T5 = T4 + 0x28;
                T6 = 0x2000000; T2 |= T6; T4 |= T6;
                T6 = 0x9000000; T3 |= T6;
                RW(V0, T5); RW(S0, T2); RW(S0 + 0xC, T3); RW(S0 + 0x34, T4);
                S0 += 0x40;
                continue;
            }
            WW(312, col);
            rgb[0] = WR(324); rgb[1] = WR(336); rgb[2] = WR(348);
            q.light = 7; q.n[1] = rgb[0]; q.n[2] = rgb[1]; q.n[3] = rgb[2];
            T6 = T2 >> 16;
            {
                uint32_t code = rgbc & 0xFF000000u;
                uint32_t d0 = dpcs((rgb[0] & 0xFFFFFF) | code, fc, ir0);
                uint32_t d1 = dpcs((rgb[1] & 0xFFFFFF) | code, fc, ir0);
                uint32_t d2 = dpcs((rgb[2] & 0xFFFFFF) | code, fc, ir0);
                rgb[0] = d0; rgb[1] = d1; rgb[2] = d2;
            }
            if (S7 != 0) {
                T7 = T3 >> 16;
                *(uint16_t *)(Wp + 212) = (uint16_t)T6; *(uint16_t *)(Wp + 214) = (uint16_t)T7;
                T6 = 0xE2000000u;
                RW(S0 + 8, 0); RW(S0 + 4, T6);
                T6 = RR(V0); T7 = (S0 << 8) >> 8; T8 = 0x2000000; T6 |= T8;
                RW(V0, T7); RW(S0, T6);
                S0 += 12;
                WW(324, rgb[0]); WW(336, rgb[1]); WW(348, rgb[2]);
                WW(176, A1); WW(180, S1); WW(184, S2); WW(188, T0); WW(192, T1);
                RA = 0x80064A78;
                if (!T6_LIGHT) track6_replay(c, &q);
                q.valid = 0;
                memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
                track_d004 = 1;
                SUBT_BEGIN(); F_80064E8C(c); SUBT_END(3);
                RR_AFTER_CALL(0x80064A78);
                rr_fn_pc = 0x80064610;
                memcpy(R, c->r, sizeof R); lo = c->lo; hi = c->hi;
                gte_load(&g, c);
                rgb[0] = c->gte_d[20]; rgb[1] = c->gte_d[21]; rgb[2] = c->gte_d[22]; rgbc = c->gte_d[6];
                fc[0] = (int32_t)c->gte_c[RFC]; fc[1] = (int32_t)c->gte_c[GFC]; fc[2] = (int32_t)c->gte_c[BFC];
                w = A0; Wp = PTR(w);
                T1 = WR(192); T0 = WR(188); S2 = WR(184); S1 = WR(180); A1 = WR(176);
                T2 = RR(T0 + 64);
                RW(S0 + 8, 0); RW(S0 + 4, T2);
                T2 = RR(V0); T3 = (S0 << 8) >> 8; T4 = 0x2000000; T2 |= T4;
                RW(V0, T3); RW(S0, T2);
                S0 += 12;
                continue;
            }
            RW(S0 + 0x18, T2); RW(S0 + 0x24, T3);
            *(uint16_t *)RP(S0 + 0x30) = (uint16_t)T4; *(uint16_t *)RP(S0 + 0x3C) = (uint16_t)T5;
            T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
            RW(S0 + 0x14, T2); RW(S0 + 0x20, T3); RW(S0 + 0x2C, T4); RW(S0 + 0x38, T5);
            T2 = WR(312);
            RW(S0 + 0x1C, rgb[0]); RW(S0 + 0x28, rgb[1]); RW(S0 + 0x34, rgb[2]);
            RW(S0 + 0x10, T2);
            T2 = 0xE2000000u;
            T3 = RR(T0 + 64);
            RW(S0 + 4, T2); RW(S0 + 8, 0); RW(S0 + 0x44, T2); RW(S0 + 0x48, T3);
            T2 = RR(V0);
            T3 = (S0 << 8) >> 8;
            T4 = T3 + 12; T5 = T4 + 0x34;
            T6 = 0x2000000; T2 |= T6; T4 |= T6;
            T6 = 0xC000000; T3 |= T6;
            RW(V0, T5); RW(S0, T2); RW(S0 + 0xC, T3); RW(S0 + 0x40, T4);
            S0 += 0x4C;
        }
    }
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    if (q.valid) track6_replay(c, &q);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S3
    #undef S4
    #undef S5
    #undef S6
    #undef S7
    #undef T8
    #undef T9
    #undef RA
}
ARM_CODE static void track8_native(R3K *c) { TQ_WRAP(track8_run(c)) }

typedef struct { uint32_t v[8], n[8], sz[4], rgb[3], idx, rgbc; int stage; } M3Q;
__attribute__((noinline)) static void m3_replay(R3K *c, const M3Q *q)
{
    uint32_t *d = c->gte_d;
    for (int i = 0; i < 4; i++) d[16 + i] = q->sz[i];
    d[20] = q->rgb[0]; d[21] = q->rgb[1]; d[22] = q->rgb[2];
    for (int i = 0; i < 6; i++) d[i] = q->v[i];
    gte_cmd(c, 0x280030); gte_cmd(c, 0x1400006);
    if (q->stage < 2) return;
    d[0] = q->v[6]; d[1] = q->v[7];
    gte_cmd(c, 0x180001); gte_cmd(c, 0x168002E);
    if (q->stage < 3) return;
    for (int i = 0; i < 6; i++) d[i] = q->n[i];
    d[6] = q->stage >= 5 ? q->rgbc : 0x3C808080u;
    if (q->stage == 5) {
        gte_cmd(c, 0x118043Fu);
        d[0] = q->n[6]; d[1] = q->n[7];
        gte_cmd(c, 0x108041Bu);
        return;
    }
    if (q->stage == 4 || q->stage == 6) {
        static const uint32_t mv[3] = { 0x4A6412u, 0x4AE412u, 0x4B6412u };
        for (int i = 0; i < 3; i++) { gte_cmd(c, mv[i]); gte_cmd(c, 0xA80428u); gte_cmd(c, 0xA80428u); gte_cmd(c, 0x138041Cu); }
        d[0] = q->n[6]; d[1] = q->n[7];
        gte_cmd(c, 0x4A6412u); gte_cmd(c, 0xA80428u); gte_cmd(c, 0xA80428u); gte_cmd(c, 0x138041Cu);
        return;
    }
    gte_cmd(c, 0xD80420);
    d[0] = q->n[6]; d[1] = q->n[7];
    gte_cmd(c, 0xC8041E);
}

static inline __attribute__((always_inline)) uint32_t cc7c(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc)
{
    int32_t lv[3], ir[3], a[3];
    llm3(g, xy, zw, lv);
    for (int i = 0; i < 3; i++) {
        int32_t v = clampi(lv[i], 0, 0x7FFF);
        v = (v * v) >> 12;
        ir[i] = (v * v) >> 12;
    }
    cc3(g, ir, a);
    uint32_t out = rgbc & 0xFF000000u;
    for (int i = 0; i < 3; i++) {
        int32_t m = (int32_t)((((rgbc >> (8 * i)) & 0xFF) * (uint32_t)clampi(a[i], 0, 0x7FFF)) << 4) >> 12;
        out |= (uint32_t)clampi(m >> 4, 0, 255) << (8 * i);
    }
    return out;
}

static inline __attribute__((always_inline)) uint32_t ncc(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc)
{
    int32_t lv[3], ir[3], a[3];
    llm3(g, xy, zw, lv);
    for (int i = 0; i < 3; i++) ir[i] = clampi(lv[i], 0, 0x7FFF);
    cc3(g, ir, a);
    uint32_t out = rgbc & 0xFF000000u;
    for (int i = 0; i < 3; i++) {
        int32_t m = (int32_t)((((rgbc >> (8 * i)) & 0xFF) * (uint32_t)clampi(a[i], 0, 0x7FFF)) << 4) >> 12;
        out |= (uint32_t)clampi(m >> 4, 0, 255) << (8 * i);
    }
    return out;
}
__attribute__((noinline)) static void m3_flush(R3K *c, const M3Q *a, const M3Q *b, const M3Q *e)
{
    const M3Q *l[3] = { e, b, a };
    uint32_t done = 0;
    for (int i = 0; i < 3; i++) if (l[i]->idx && l[i]->idx > done) { m3_replay(c, l[i]); done = l[i]->idx; }
}

#ifndef M3_SMALL
#define M3_SMALL 1
#endif
#ifdef LITE
#ifndef M3_FAR0
#define M3_FAR0 32
#endif
volatile int32_t m3_far = M3_FAR0;
static volatile int32_t *m3_far_p;
static inline int32_t m3_far_u(void) { if (!m3_far_p) m3_far_p = (volatile int32_t *)memUncached((void *)&m3_far); return *m3_far_p; }
#endif
#if M3_SMALL
#ifdef M3_ITCM
#define M3_HELP MODEL_HOT __attribute__((noinline))
#else
#define M3_HELP ARM_CODE __attribute__((noinline))
#endif
#ifndef RTP_MEMO
#define RTP_MEMO 0
#endif
#if RTP_MEMO
static uint32_t m3_pgen = 1;
static struct { uint32_t xy, zw, gen, out, sz; int err; } rtpm[256];
volatile uint32_t rtp_hit, rtp_miss;
M3_HELP static uint32_t m3_rtpe(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq)
{
    uint32_t gen = m3_pgen * 2 + (dq != 0);
    unsigned h = ((xy * 2654435761u) ^ (zw * 40503u)) >> 24;
    if (rtpm[h].gen == gen && rtpm[h].xy == xy && rtpm[h].zw == zw) { *sz = rtpm[h].sz; *err = rtpm[h].err; rtp_hit++; return rtpm[h].out; }
    uint32_t o = rtpe_(g, k, xy, zw, sz, err, dq, NULL);
    rtpm[h].xy = xy; rtpm[h].zw = zw; rtpm[h].gen = gen; rtpm[h].out = o; rtpm[h].sz = *sz; rtpm[h].err = *err; rtp_miss++;
    return o;
}
#else
volatile uint32_t rtp_hit, rtp_miss;
M3_HELP static uint32_t m3_rtpe(const Gte *g, const uint32_t *k, uint32_t xy, uint32_t zw, uint32_t *sz, int *err, int dq) { return rtpe_(g, k, xy, zw, sz, err, dq, NULL); }
#endif
#ifndef CAR_LOD
#define CAR_LOD 1
#endif
volatile int car_lod = CAR_LOD;
static uint32_t m3_gen = 1;

#ifndef FLAT_LIGHT
#define FLAT_LIGHT 1
#endif
volatile int flat_light = FLAT_LIGHT;
#define FL_UP_XY 0xF0000000u
static struct { uint32_t gen, rgbc, out; int kind; } flm[4];
ARM_CODE __attribute__((noinline)) static uint32_t m3_flat(const Gte *g, uint32_t rgbc, int kind)
{
    for (int i = 0; i < 4; i++) if (flm[i].gen == m3_gen && flm[i].rgbc == rgbc && flm[i].kind == kind) return flm[i].out;
    uint32_t o = kind == 0 ? ncs(g, FL_UP_XY, 0, rgbc) : kind == 1 ? cc7c(g, FL_UP_XY, 0, rgbc) : ncc(g, FL_UP_XY, 0, rgbc);
    static unsigned r; unsigned s = r++ & 3;
    flm[s].gen = m3_gen; flm[s].rgbc = rgbc; flm[s].kind = kind; flm[s].out = o;
    return o;
}
M3_HELP static uint32_t m3_ncs(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc) { if (flat_light) return m3_flat(g, rgbc, 0); return ncs(g, xy, zw, rgbc); }

#ifndef CC7_MEMO
#define CC7_MEMO 1
#endif
volatile uint32_t cc7_hit, cc7_miss;
#if CC7_MEMO
static struct { uint32_t xy, zw, rgbc, gen, out; } cc7m[256];
M3_HELP static uint32_t m3_cc7c(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc)
{
    if (flat_light) return m3_flat(g, rgbc, 1);
    unsigned h = ((xy * 2654435761u) ^ (zw * 40503u) ^ rgbc) >> 24;
    if (cc7m[h].gen == m3_gen && cc7m[h].xy == xy && cc7m[h].zw == zw && cc7m[h].rgbc == rgbc) { cc7_hit++; return cc7m[h].out; }
    uint32_t o = cc7c(g, xy, zw, rgbc);
    cc7m[h].xy = xy; cc7m[h].zw = zw; cc7m[h].rgbc = rgbc; cc7m[h].gen = m3_gen; cc7m[h].out = o; cc7_miss++;
    return o;
}
#else
M3_HELP static uint32_t m3_cc7c(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc) { if (flat_light) return m3_flat(g, rgbc, 1); return cc7c(g, xy, zw, rgbc); }
#endif
M3_HELP static uint32_t m3_ncc(const Gte *g, uint32_t xy, uint32_t zw, uint32_t rgbc) { if (flat_light) return m3_flat(g, rgbc, 2); return ncc(g, xy, zw, rgbc); }
#undef rtpe
#define rtpe(g, k, xy, zw, sz, err, dq) m3_rtpe(g, k, xy, zw, sz, err, dq)
#define ncs m3_ncs
#define cc7c m3_cc7c
#define ncc m3_ncc
#endif
#ifdef M3_ITCM
MODEL_HOT __attribute__((noinline)) void model3_fast(R3K *c)
#else
ARM_CODE RR_PIN __attribute__((noinline)) void model3_fast(R3K *c)
#endif
{
    uint32_t t; int b; (void)t; (void)b;
    const uint32_t ra0 = c->r[31]; (void)ra0;
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    Gte g;
    gte_load(&g, c);
#if M3_SMALL
    m3_gen++;
#endif
#if M3_SMALL && RTP_MEMO
    m3_pgen++;
#endif
    const uint32_t *k = c->gte_c;
    uint32_t szf[4] = { c->gte_d[16], c->gte_d[17], c->gte_d[18], c->gte_d[19] }, rgbf[3] = { c->gte_d[20], c->gte_d[21], c->gte_d[22] };
    M3Q q, q1, q2, q3;
    q.idx = q1.idx = q2.idx = q3.idx = 0; q.stage = 0;
    uint32_t m3n = 0, p0 = 0, p1 = 0, p2 = 0, p3 = 0, z0 = 0, z1 = 0, z2 = 0, z3 = 0, otz = 0, v3x = 0, v3z = 0;
    uint32_t n0x = 0, n0z = 0, n1x = 0, n1z = 0, n2x = 0, n2z = 0, n3x = 0, n3z = 0;
    int32_t mac0 = 0;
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
    { uint32_t v0x = MR32(R[14]), v0z = MR32(R[14] + 4), v1x = MR32(R[15]), v1z = MR32(R[15] + 4), v2x = MR32(R[24]), v2z = MR32(R[24] + 4);
      q.idx = ++m3n; q.stage = 1; q.v[0] = v0x; q.v[1] = v0z; q.v[2] = v1x; q.v[3] = v1z; q.v[4] = v2x; q.v[5] = v2z;
      memcpy(q.sz, szf, sizeof szf); memcpy(q.rgb, rgbf, sizeof rgbf);
      int er = 0; p0 = rtpe(&g, k, v0x, v0z, &z0, &er, 0); p1 = rtpe(&g, k, v1x, v1z, &z1, &er, 0); p2 = rtpe(&g, k, v2x, v2z, &z2, &er, 1);
      szf[0] = szf[3]; szf[1] = z0; szf[2] = z1; szf[3] = z2; q1 = q; }
    R[25] = R[25] << 3;
    R[3] = MR32((R[4] + 0x64u));
    R[25] = R[25] + R[9];
    mac0 = nclip(p0, p1, p2);
    b = R[3] != 0u;
    R[2] = (uint32_t)mac0;
    if (b) { goto L_8005F180; }
    b = (int32_t)R[2] > 0;
    if (b) { goto L_8005F188; }
    goto L_8005F280;
L_8005F180:;
    b = (int32_t)R[2] >= 0;
    MW32((R[4] + 0x88u), p0);
    if (b) { goto L_8005F280; }
    goto L_8005F18C;
L_8005F188:;
    MW32((R[4] + 0x88u), p0);
L_8005F18C:;
    MW32((R[4] + 0x8Cu), p1);
    MW32((R[4] + 0x90u), p2);
    v3x = MR32(R[25]); v3z = MR32(R[25] + 4);
    R[2] = (uint32_t)MR16S((R[4] + 0x70u));
    { int er = 0; p3 = rtpe(&g, k, v3x, v3z, &z3, &er, 1); }
    szf[0] = z0; szf[1] = z1; szf[2] = z2; szf[3] = z3; q.stage = 2; q.v[6] = v3x; q.v[7] = v3z; q1 = q2 = q;
    R[3] = (uint32_t)MR16S((R[4] + 0x6Cu));
    R[14] = (uint32_t)MR16S((R[4] + 0x88u));
    R[15] = (uint32_t)MR16S((R[4] + 0x8Cu));
    MW32((R[4] + 0x94u), p3);
    R[24] = (uint32_t)MR16S((R[4] + 0x90u));
    otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
    R[25] = (uint32_t)MR16S((R[4] + 0x94u));
    R[7] = otz;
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
#ifdef LITE
    if ((int32_t)R[7] >= m3_far_u()) b = 1;
#endif
    R[14] = MR32((R[4] + 0x88u));
    if (b) { goto L_8005F280; }
    R[15] = MR32((R[4] + 0x8Cu));
    R[24] = MR32((R[4] + 0x90u));
    t = R[10];
    R[25] = MR32((R[4] + 0x94u));
    if (t == 0x8005F50Cu) goto L_8005F50C;
    if (t == 0x8005F390u) goto L_8005F390;
    m3_flush(c, &q1, &q2, &q3);
    memcpy(c->r, R, sizeof R); rr_jump(c, t); return;
L_8005F280:;
    R[5] = R[5] + 0xFFFFFFFFu;
    b = R[5] != 0u;
    R[8] = R[8] + R[11];
    if (b) { RR_LOOP_CHECK(0x8005F284u); goto L_8005F10C; }
    MW32((R[4] + 0x74u), R[8]);
    MW32((R[4] + 0x0u), R[6]);
    t = R[31];
    m3_flush(c, &q1, &q2, &q3);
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
    n0x = MR32(R[14]); n0z = MR32(R[14] + 4); n1x = MR32(R[15]); n1z = MR32(R[15] + 4); n2x = MR32(R[24]); n2z = MR32(R[24] + 4);
    b = R[3] != 0u;
#ifdef TP_STAT
    { extern volatile uint32_t tp_stat[8]; tp_stat[3] |= 1u << ((MR32(R[8] + 0x14u) >> 16) & 31); }
#endif
    tex_model_mark(MR32(R[8] + 0x14u) >> 16, MR32(R[8] + 0x10u) >> 16, g.tz, 1);
    R[14] = MR32((R[8] + 0x10u));
    if (b) { goto L_8005F618; }
    rgbf[0] = ncs(&g, n0x, n0z, 0x3C808080u); rgbf[1] = ncs(&g, n1x, n1z, 0x3C808080u); rgbf[2] = ncs(&g, n2x, n2z, 0x3C808080u);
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
    R[14] = rgbf[0];
    MW32((R[6] + 0x10u), rgbf[1]);
    MW32((R[6] + 0x1Cu), rgbf[2]);
    n3x = MR32(R[25]); n3z = MR32(R[25] + 4);
    MW32((R[6] + 0x0u), R[2]);
    { uint32_t c3 = ncs(&g, n3x, n3z, 0x3C808080u); rgbf[0] = rgbf[1]; rgbf[1] = rgbf[2]; rgbf[2] = c3; }
    q.stage = 3; q.n[0] = n0x; q.n[1] = n0z; q.n[2] = n1x; q.n[3] = n1z; q.n[4] = n2x; q.n[5] = n2z; q.n[6] = n3x; q.n[7] = n3z; q1 = q2 = q3 = q;
    R[14] = R[14] << 8;
    R[14] = R[14] >> 8;
    R[15] = 0x3C000000u;
    R[14] = R[14] | R[15];
    MW32((R[6] + 0x4u), R[14]);
    MW32((R[6] + 0x28u), rgbf[2]);
    goto L_8005F6D8;
L_8005F618:;
    { uint32_t c0 = cc7c(&g, n0x, n0z, 0x3C808080u), c1 = cc7c(&g, n1x, n1z, 0x3C808080u), c2 = cc7c(&g, n2x, n2z, 0x3C808080u);
      MW32((R[6] + 0x4u), c0);
      MW32((R[6] + 0x10u), c1);
      MW32((R[6] + 0x1Cu), c2);
      n3x = MR32(R[25]); n3z = MR32(R[25] + 4);
      uint32_t c3 = cc7c(&g, n3x, n3z, 0x3C808080u);
      rgbf[0] = c1; rgbf[1] = c2; rgbf[2] = c3;
      MW32((R[6] + 0x28u), c3);
      q.stage = 4; q.n[0] = n0x; q.n[1] = n0z; q.n[2] = n1x; q.n[3] = n1z; q.n[4] = n2x; q.n[5] = n2z; q.n[6] = n3x; q.n[7] = n3z; q1 = q2 = q3 = q; }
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
    m3_flush(c, &q1, &q2, &q3);
    memcpy(c->r, R, sizeof R);
    if (t != ra0) c->ret_to = t; return;
L_8005F390:;

    MW32((R[6] + 0x8u), R[14]);
    MW32((R[6] + 0x10u), R[15]);
    MW32((R[6] + 0x18u), R[24]);
    MW32((R[6] + 0x20u), R[25]);
    R[2] = MR32((R[4] + 0x58u));
    R[14] = MR32((R[8] + 0x8u));
    R[24] = MR32((R[8] + 0xCu));
    R[15] = R[14] >> 16;
    R[14] = R[14] & 0xFFFFu;
    R[25] = R[24] >> 16;
    R[24] = R[24] & 0xFFFFu;
    R[14] = (R[14] << 3) + R[2];
    R[15] = (R[15] << 3) + R[2];
    R[24] = (R[24] << 3) + R[2];
    R[25] = (R[25] << 3) + R[2];
    R[2] = MR32((R[8] + 0x10u));
    R[3] = MR32((R[4] + 0x7Cu));
    n0x = MR32(R[14]); n0z = MR32(R[14] + 4); n1x = MR32(R[15]); n1z = MR32(R[15] + 4); n2x = MR32(R[24]); n2z = MR32(R[24] + 4);
    R[15] = (uint32_t)MR8S((R[8] + 0x15u));
    { uint32_t rgbc = R[2], c0, c1, c2, c3;
      int chain = R[3] != 0u;
      if (chain) { c0 = cc7c(&g, n0x, n0z, rgbc); c1 = cc7c(&g, n1x, n1z, rgbc); c2 = cc7c(&g, n2x, n2z, rgbc); }
      else { c0 = ncc(&g, n0x, n0z, rgbc); c1 = ncc(&g, n1x, n1z, rgbc); c2 = ncc(&g, n2x, n2z, rgbc); }
      R[1] = 0x8000000u;
      R[7] = R[7] + R[15];
      R[7] = R[7] << 2;
      R[7] = R[7] + R[13];
      R[14] = R[6] << 8;
      R[15] = MR32((R[7] + 0x0u));
      R[14] = R[14] >> 8;
      R[15] = R[15] | R[1];
      MW32((R[7] + 0x0u), R[14]);
      MW32((R[6] + 0x0u), R[15]);
      MW32((R[6] + 0x4u), c0);
      MW32((R[6] + 0xCu), c1);
      MW32((R[6] + 0x14u), c2);
      n3x = MR32(R[25]); n3z = MR32(R[25] + 4);
      c3 = chain ? cc7c(&g, n3x, n3z, rgbc) : ncc(&g, n3x, n3z, rgbc);
      MW32((R[6] + 0x1Cu), c3);
      rgbf[0] = c1; rgbf[1] = c2; rgbf[2] = c3;
      q.stage = chain ? 6 : 5; q.rgbc = rgbc;
      q.n[0] = n0x; q.n[1] = n0z; q.n[2] = n1x; q.n[3] = n1z; q.n[4] = n2x; q.n[5] = n2z; q.n[6] = n3x; q.n[7] = n3z; q1 = q2 = q3 = q; }
    R[6] = R[6] + 0x24u;
    R[5] = R[5] + 0xFFFFFFFFu;
    b = R[5] != 0u;
    R[8] = R[8] + 0x18u;
    if (b) { RR_LOOP_CHECK(0x8005F4F4u); goto L_8005F10C; }
    MW32((R[4] + 0x74u), R[8]);
    MW32((R[4] + 0x0u), R[6]);
    t = R[31];
    m3_flush(c, &q1, &q2, &q3);
    memcpy(c->r, R, sizeof R);
    if (t != ra0) c->ret_to = t; return;
}

#if M3_SMALL
#undef rtpe
#define rtpe(g, k, xy, zw, sz, err, dq) rtpe_(g, k, xy, zw, sz, err, dq, NULL)
#undef ncs
#undef cc7c
#undef ncc
#endif

void F_8006CCF0(R3K *c);
void F_8006CEC4(R3K *c);
void F_8006CF04(R3K *c);
void F_8006CFA8(R3K *c);
#define SUBCALL(fn, ret) do { c->r[31] = (ret); fn(c); RR_AFTER_CALL(ret); rr_fn_pc = 0x8006D004u; } while (0)
static int row_defer;
#ifndef ROW_DEFER2
#define ROW_DEFER2 1
#endif
ARM_CODE RR_PIN __attribute__((noinline)) static void sub_native(R3K *c)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    const uint32_t ra0 = r[31];
    const uint32_t w = r[4];
    uint8_t *Wp = PTR(w);
    #define WP(a) (Wp + ((a) - w))
    #define WHS(o) ((uint32_t)(int32_t)*(int16_t *)(Wp + (o)))
    #define WHU(o) ((uint32_t)*(uint16_t *)(Wp + (o)))
    #define WB(o) ((uint32_t)Wp[o])
    #define WS16(o, v) (*(uint16_t *)(Wp + (o)) = (uint16_t)(v))
    #define AW32(a, v) (*(uint32_t *)WP(a) = (v))
    #define AS16(a, v) (*(uint16_t *)WP(a) = (uint16_t)(v))
    WW(0xC4, r[31]);
    WS16(0x136, r[10]); WS16(0x142, r[11]); WS16(0x14E, r[12]); WS16(0x15A, r[13]);
    WW(0x15C, d[22]);
    d[6] = WR(0x104); d[8] = 0; d[9] = r[14]; d[10] = r[15]; d[11] = r[24];
    r[10] = 0x1000; r[11] = 1;
    gte_cmd(c, 0x680029u);
    r[17] = r[10] >> (r[6] & 31);
    r[18] = r[10] >> (r[7] & 31);
    r[7] = r[11] << (r[7] & 31);
    r[22] = r[7] << 3; r[23] = r[7] << 2; r[7] = r[22] + r[23];
    WW(0xC8, r[7]);
    r[8] = w + 0x178;
    WW(0x104, d[22]);
    r[9] = w + 0x25C;
    r[7] += r[8];
    r[22] = r[8] + 12;
    r[10] = WR(0x130); r[11] = WR(0x134); r[12] = WR(0x138);
    AW32(r[8], r[10]); AW32(r[8] + 4, r[11]); AW32(r[8] + 8, r[12]);
    r[10] = WR(0x148); r[11] = WR(0x14C); r[12] = WR(0x150);
    AW32(r[7], r[10]); AW32(r[7] + 4, r[11]); AW32(r[7] + 8, r[12]);
    r[6] = 0x1000;
    SUBCALL(F_8006CCF0, 0x8006D0A4u);
    r[10] = r[19] & 2;
    if (!r[10]) {
        r[10] = r[19] & 1;
        r[10] = WR(0xF4);
        if (!(r[19] & 1)) {
            r[11] = WR(0xF8); r[12] = WR(0x100);
            SUBCALL(F_8006CF04, 0x8006D0C4u);
            r[10] = WR(0xF4); r[11] = WR(0xFC); r[12] = WR(0x100);
            SUBCALL(F_8006CF04, 0x8006D0D4u);
        }
        r[14] = r[8] + 0x18; r[15] = r[7];
        SUBCALL(F_8006CFA8, 0x8006D0E0u);
    } else r[10] = r[19] & 1;
    r[5] = 0x1000;
    for (;;) {
        r[5] -= r[17];
        d[8] = r[5];
        r[10] = WHS(0x130); r[11] = WHS(0x132); r[12] = WHS(0x134);
        r[13] = WHS(0x13C); r[14] = WHS(0x13E); r[15] = WHS(0x140);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        r[10] = WHS(0x142);
        gte_cmd(c, 0x980011u);
        r[11] = WB(0x136) << 4; r[12] = WB(0x137) << 4;
        r[7] = WR(0xC8);
        r[23] = r[8]; r[8] = r[9]; r[9] = r[23];
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[8], r[13]); AS16(r[8] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[8] + 4, r[15]);
        r[10] = WB(0x138) << 4; r[11] = WB(0x139) << 4; r[12] = WB(0x13A) << 4;
        r[13] = d[22];
        d[6] = WR(0x144);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        AS16(r[8] + 6, r[13]);
        r[10] = WHS(0x148);
        gte_cmd(c, 0x780010u);
        r[11] = WHS(0x14A); r[12] = WHS(0x14C);
        r[13] = WHS(0x154); r[14] = WHS(0x156); r[15] = WHS(0x158);
        r[7] += r[8];
        r[24] = d[22];
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        AW32(r[8] + 8, r[24]);
        gte_cmd(c, 0x980011u);
        r[10] = WHS(0x15A);
        r[11] = WB(0x14E) << 4; r[12] = WB(0x14F) << 4;
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[7], r[13]); AS16(r[7] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[7] + 4, r[15]);
        r[10] = WB(0x150) << 4; r[11] = WB(0x151) << 4; r[12] = WB(0x152) << 4;
        r[13] = d[22];
        d[6] = WR(0x15C);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        AS16(r[7] + 6, r[13]);
        r[22] = r[8] + 12;
        gte_cmd(c, 0x780010u);
        r[6] = 0x1000;
        r[10] = d[22];
        AW32(r[7] + 8, r[10]);
        SUBCALL(F_8006CCF0, 0x8006D264u);
        r[22] = r[8];
        r[10] = r[19] & 2;
        r[23] = r[9];
        if (!r[10]) {
            r[10] = *(uint32_t *)WP(r[22]); r[11] = *(uint32_t *)WP(r[23]);
            SUBCALL(F_8006CEC4, 0x8006D280u);
            r[10] = *(uint32_t *)WP(r[7]);
            r[11] = r[7] - r[8] + r[9];
            r[11] = *(uint32_t *)WP(r[11]);
            SUBCALL(F_8006CEC4, 0x8006D294u);
            r[14] = r[8] + 0x18;
            if (!r[5]) { r[15] = r[7]; SUBCALL(F_8006CFA8, 0x8006D2A4u); }
        }
        {
            uint32_t s6 = r[22], s7 = r[23], s0 = r[16], v0 = r[2], a3 = r[7];
            uint32_t at = r[1], ra, s4, s5, t2, t3, t4, t5, t6, t7, t8, t9;
            uint32_t x0, x1, x2;
            do {
                const uint8_t *p7 = WP(s7), *p6 = WP(s6);
                uint32_t sa = *(const uint32_t *)p7, sb = *(const uint32_t *)p6, se = *(const uint32_t *)(p7 + 12);
                x0 = sa; x1 = sb; x2 = se;
                int32_t m1 = nclip(sa, sb, se);
                t2 = (uint32_t)(int32_t)*(const int16_t *)p7; t3 = (uint32_t)(int32_t)*(const int16_t *)p6;
                t4 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 12); t5 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 12);
                t6 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 2); t7 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 2);
                t8 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 14); t9 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 14);
                ra = 0x8006D2D8u;
                {
                    int off = 0;
                    s4 = WHS(112); s5 = WHS(108);
                    if ((int32_t)s4 < (int32_t)t2 && (int32_t)s4 < (int32_t)t3 && (int32_t)s4 < (int32_t)t4 && (int32_t)s4 < (int32_t)t5) off = 1;
                    s4 = WHS(114);
                    if (!off) {
                        if ((int32_t)t2 < (int32_t)s5 && (int32_t)t3 < (int32_t)s5 && (int32_t)t4 < (int32_t)s5 && (int32_t)t5 < (int32_t)s5) off = 1;
                        s5 = WHS(110);
                        if (!off && (int32_t)s4 < (int32_t)t6 && (int32_t)s4 < (int32_t)t7 && (int32_t)s4 < (int32_t)t8 && (int32_t)s4 < (int32_t)t9) off = 1;
                        if (!off && (int32_t)t6 < (int32_t)s5 && (int32_t)t7 < (int32_t)s5 && (int32_t)t8 < (int32_t)s5 && (int32_t)t9 < (int32_t)s5) off = 1;
                    }
                    at = (uint32_t)off;
                }
                t3 = (uint32_t)m1;
                t2 = WR(100);
                if (!at) {
                    uint32_t sf = *(const uint32_t *)(p6 + 12);
                    x0 = sf;
                    t2 = 0 < (int32_t)t2; t3 = 0 < (int32_t)t3;
                    int32_t m2 = nclip(sf, sb, se);
                    s4 = sa; s5 = sb; at = se; ra = sf;
                    RW(s0 + 8, s4); RW(s0 + 20, s5);
                    t4 = (uint32_t)m2;
                    t3 ^= t2;
                    t4 = (int32_t)t4 < 0; t4 ^= t2;
                    t3 |= t4;
                    RW(s0 + 32, at);
                    if (t3) {
                        RW(s0 + 44, ra);
                        s4 = WHU(0xD4) << 16 | *(const uint16_t *)(p7 + 6);
                        s5 = WHU(0xD6) << 16 | *(const uint16_t *)(p6 + 6);
                        at = (uint32_t)(int32_t)*(const int16_t *)(p7 + 18); ra = (uint32_t)(int32_t)*(const int16_t *)(p6 + 18);
                        RW(s0 + 12, s4); RW(s0 + 24, s5);
                        *(uint16_t *)RP(s0 + 36) = (uint16_t)at; *(uint16_t *)RP(s0 + 48) = (uint16_t)ra;
                        s4 = *(const uint32_t *)(p7 + 8); s5 = *(const uint32_t *)(p6 + 8);
                        at = *(const uint32_t *)(p7 + 20); ra = *(const uint32_t *)(p6 + 20);
                        RW(s0 + 4, s4); RW(s0 + 16, s5); RW(s0 + 28, at); RW(s0 + 40, ra);
                        s4 = RR(v0);
                        s5 = (s0 << 8) >> 8;
                        at = 0x0C000000u;
                        s4 |= at;
                        RW(v0, s5); RW(s0, s4);
                        s0 += 52;
                    }
                }
                s6 += 12;
                s4 = s6 < a3;
                s7 += 12;
                if (s4) RR_LOOP_CHECK(0x8006D3ACu);
            } while (s4);
            r[1] = at; r[10] = t2; r[11] = t3; r[12] = t4; r[13] = t5; r[14] = t6; r[15] = t7;
            r[16] = s0; r[20] = s4; r[21] = s5; r[22] = s6; r[23] = s7; r[24] = t8; r[25] = t9; r[31] = ra;
            d[12] = x0; d[13] = x1; d[14] = x2;
            gte_cmd(c, 0x1400006u);
        }
        r[31] = WR(0xC4);
        if (!r[5]) break;
        RR_LOOP_CHECK(0x8006D3B4u);
    }
    if (r[31] != ra0) c->ret_to = r[31];
    #undef WP
    #undef WHS
    #undef WHU
    #undef WB
    #undef WS16
    #undef AW32
    #undef AS16
}
#undef SUBCALL

void F_80063E90(R3K *c);
void F_80064064(R3K *c);
void F_800640A4(R3K *c);
void F_80064148(R3K *c);

void F_80064B78(R3K *c); void F_80064D8C(R3K *c); void F_80064D4C(R3K *c); void F_80064E30(R3K *c);
#define F_80063E90_8 F_80064B78
#define F_800640A4_8 F_80064D8C
#define F_80064064_8 F_80064D4C
#define F_80064148_8 F_80064E30
#define B8A(a) (b8 ? (a) + 0xCDCu : (a))
#define SUBCALL(fn, ret) do { const uint32_t rt_ = B8A(ret); c->r[31] = rt_; if (b8) fn##_8(c); else fn(c); RR_AFTER_CALL(rt_); rr_fn_pc = b8 ? 0x80064E8Cu : 0x800641A4u; } while (0)
static inline __attribute__((always_inline)) void sub641_body(R3K *c, const int b8)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    const uint32_t ra0 = r[31];
    const uint32_t w = r[4];
    uint8_t *Wp = PTR(w);
    #define WP(a) (Wp + ((a) - w))
    #define WHS(o) ((uint32_t)(int32_t)*(int16_t *)(Wp + (o)))
    #define WHU(o) ((uint32_t)*(uint16_t *)(Wp + (o)))
    #define WB(o) ((uint32_t)Wp[o])
    #define WS16(o, v) (*(uint16_t *)(Wp + (o)) = (uint16_t)(v))
    #define AW32(a, v) (*(uint32_t *)WP(a) = (v))
    #define AS16(a, v) (*(uint16_t *)WP(a) = (uint16_t)(v))
    WW(0xC4, r[31]);
    WS16(0x136, r[10]); WS16(0x142, r[11]); WS16(0x14E, r[12]); WS16(0x15A, r[13]);
    if (subcut > 0)
        for (int i = 6; i <= 7; i++) { int mn = subcut >= 4 ? 0 : 1, l = (int)r[i] - subcut; r[i] = (uint32_t)(l < mn ? ((int)r[i] < mn ? (int)r[i] : mn) : l); }
    r[10] = 0x1000; r[11] = 1;
    r[17] = r[10] >> (r[6] & 31);
    r[18] = r[10] >> (r[7] & 31);
    r[7] = r[11] << (r[7] & 31);
    if (!b8) { WW(0x144, d[20]); WW(0x150, d[21]); WW(0x15C, d[22]); }
    r[22] = r[7] << 3; r[23] = r[7] << 2; r[7] = r[22] + r[23];
    WW(0xC8, r[7]);
    r[8] = w + 0x178;
    r[9] = w + 0x25C;
    r[7] += r[8];
    r[22] = r[8] + 12;
    r[10] = WR(0x130); r[11] = WR(0x134); r[12] = WR(0x138);
    AW32(r[8], r[10]); AW32(r[8] + 4, r[11]); AW32(r[8] + 8, r[12]);
    r[10] = WR(0x148); r[11] = WR(0x14C); r[12] = WR(0x150);
    AW32(r[7], r[10]); AW32(r[7] + 4, r[11]); AW32(r[7] + 8, r[12]);
    r[6] = 0x1000;
    row_defer = ROW_DEFER2;
    SUBCALL(F_80063E90, 0x80064230u);
    row_defer = 0;
    r[10] = r[19] & 2;
    if (!r[10]) {
        r[10] = r[19] & 1;
        r[10] = WR(0xF4);
        if (!(r[19] & 1)) {
            r[11] = WR(0xF8); r[12] = WR(0x100);
            SUBCALL(F_800640A4, 0x80064250u);
            r[10] = WR(0xF4); r[11] = WR(0xFC); r[12] = WR(0x100);
            SUBCALL(F_800640A4, 0x80064260u);
        }
        r[14] = r[8] + 0x18; r[15] = r[7];
        SUBCALL(F_80064148, 0x8006426Cu);
    } else r[10] = r[19] & 1;
    r[5] = 0x1000;
    for (;;) {
        r[5] -= r[17];
        d[8] = r[5];
        r[10] = WHS(0x130); r[11] = WHS(0x132); r[12] = WHS(0x134);
        r[13] = WHS(0x13C); r[14] = WHS(0x13E); r[15] = WHS(0x140);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        r[10] = WHS(0x142);
        gte_cmd(c, 0x980011u);
        r[11] = WB(0x136) << 4; r[12] = WB(0x137) << 4;
        r[7] = WR(0xC8);
        r[23] = r[8]; r[8] = r[9]; r[9] = r[23];
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[8], r[13]); AS16(r[8] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[8] + 4, r[15]);
        r[10] = WB(0x138) << 4; r[11] = WB(0x139) << 4; r[12] = WB(0x13A) << 4;
        r[13] = d[22];
        d[6] = WR(0x144);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        AS16(r[8] + 6, r[13]);
        r[10] = WHS(0x148);
        gte_cmd(c, 0x780010u);
        r[11] = WHS(0x14A); r[12] = WHS(0x14C);
        r[13] = WHS(0x154); r[14] = WHS(0x156); r[15] = WHS(0x158);
        r[7] += r[8];
        r[24] = d[22];
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        AW32(r[8] + 8, r[24]);
        gte_cmd(c, 0x980011u);
        r[10] = WHS(0x15A);
        r[11] = WB(0x14E) << 4; r[12] = WB(0x14F) << 4;
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[7], r[13]); AS16(r[7] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[7] + 4, r[15]);
        r[10] = WB(0x150) << 4; r[11] = WB(0x151) << 4; r[12] = WB(0x152) << 4;
        r[13] = d[22];
        d[6] = WR(0x15C);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        AS16(r[7] + 6, r[13]);
        r[22] = r[8] + 12;
        gte_cmd(c, 0x780010u);
        r[6] = 0x1000;
        r[10] = d[22];
        AW32(r[7] + 8, r[10]);
        row_defer = ROW_DEFER2 && r[5] != 0;
        SUBCALL(F_80063E90, 0x800643F0u);
        row_defer = 0;
        r[22] = r[8];
        r[10] = r[19] & 2;
        r[23] = r[9];
        if (!r[10]) {
            r[10] = *(uint32_t *)WP(r[22]); r[11] = *(uint32_t *)WP(r[23]);
            SUBCALL(F_80064064, 0x8006440Cu);
            r[10] = *(uint32_t *)WP(r[7]);
            r[11] = r[7] - r[8] + r[9];
            r[11] = *(uint32_t *)WP(r[11]);
            SUBCALL(F_80064064, 0x80064420u);
            r[14] = r[8] + 0x18;
            if (!r[5]) { r[15] = r[7]; SUBCALL(F_80064148, 0x80064430u); }
        }
        {
            uint32_t s6 = r[22], s7 = r[23], s0 = r[16], v0 = r[2], a3 = r[7];
            uint32_t at = r[1], ra, s4, s5, t2, t3, t4, t5, t6, t7, t8, t9;
            uint32_t x0, x1, x2;
            do {
                const uint8_t *p7 = WP(s7), *p6 = WP(s6);
                uint32_t sa = *(const uint32_t *)p7, sb = *(const uint32_t *)p6, se = *(const uint32_t *)(p7 + 12);
                x0 = sa; x1 = sb; x2 = se;
                int32_t m1 = nclip(sa, sb, se);
                t2 = (uint32_t)(int32_t)*(const int16_t *)p7; t3 = (uint32_t)(int32_t)*(const int16_t *)p6;
                t4 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 12); t5 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 12);
                t6 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 2); t7 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 2);
                t8 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 14); t9 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 14);
                ra = B8A(0x80064464u);
                {
                    int off = 0;
                    s4 = WHS(112); s5 = WHS(108);
                    if ((int32_t)s4 < (int32_t)t2 && (int32_t)s4 < (int32_t)t3 && (int32_t)s4 < (int32_t)t4 && (int32_t)s4 < (int32_t)t5) off = 1;
                    s4 = WHS(114);
                    if (!off) {
                        if ((int32_t)t2 < (int32_t)s5 && (int32_t)t3 < (int32_t)s5 && (int32_t)t4 < (int32_t)s5 && (int32_t)t5 < (int32_t)s5) off = 1;
                        s5 = WHS(110);
                        if (!off && (int32_t)s4 < (int32_t)t6 && (int32_t)s4 < (int32_t)t7 && (int32_t)s4 < (int32_t)t8 && (int32_t)s4 < (int32_t)t9) off = 1;
                        if (!off && (int32_t)t6 < (int32_t)s5 && (int32_t)t7 < (int32_t)s5 && (int32_t)t8 < (int32_t)s5 && (int32_t)t9 < (int32_t)s5) off = 1;
                    }
                    at = (uint32_t)off;
                }
                t3 = (uint32_t)m1;
                t2 = WR(100);
                if (!at) {
                    uint32_t sf = *(const uint32_t *)(p6 + 12);
                    x0 = sf;
                    t2 = 0 < (int32_t)t2; t3 = 0 < (int32_t)t3;
                    int32_t m2 = nclip(sf, sb, se);
                    s4 = sa; s5 = sb; at = se; ra = sf;
                    RW(s0 + 8, s4); RW(s0 + 20, s5);
                    t4 = (uint32_t)m2;
                    t3 ^= t2;
                    t4 = (int32_t)t4 < 0; t4 ^= t2;
                    t3 |= t4;
                    RW(s0 + 32, at);
                    if (t3) {
                        RW(s0 + 44, ra);
                        s4 = WHU(0xD4) << 16 | *(const uint16_t *)(p7 + 6);
                        s5 = WHU(0xD6) << 16 | *(const uint16_t *)(p6 + 6);
                        at = (uint32_t)(int32_t)*(const int16_t *)(p7 + 18); ra = (uint32_t)(int32_t)*(const int16_t *)(p6 + 18);
                        RW(s0 + 12, s4); RW(s0 + 24, s5);
                        *(uint16_t *)RP(s0 + 36) = (uint16_t)at; *(uint16_t *)RP(s0 + 48) = (uint16_t)ra;
                        s4 = *(const uint32_t *)(p7 + 8); s5 = *(const uint32_t *)(p6 + 8);
                        at = *(const uint32_t *)(p7 + 20); ra = *(const uint32_t *)(p6 + 20);
                        RW(s0 + 4, s4); RW(s0 + 16, s5); RW(s0 + 28, at); RW(s0 + 40, ra);
                        s4 = RR(v0);
                        s5 = (s0 << 8) >> 8;
                        at = 0x0C000000u;
                        s4 |= at;
                        RW(v0, s5); RW(s0, s4);
                        s0 += 52;
                    }
                }
                s6 += 12;
                s4 = s6 < a3;
                s7 += 12;
                if (s4) RR_LOOP_CHECK(B8A(0x80064538u));
            } while (s4);
            r[1] = at; r[10] = t2; r[11] = t3; r[12] = t4; r[13] = t5; r[14] = t6; r[15] = t7;
            r[16] = s0; r[20] = s4; r[21] = s5; r[22] = s6; r[23] = s7; r[24] = t8; r[25] = t9; r[31] = ra;
            d[12] = x0; d[13] = x1; d[14] = x2;
            gte_cmd(c, 0x1400006u);
        }
        r[31] = WR(0xC4);
        if (!r[5]) break;
        RR_LOOP_CHECK(B8A(0x80064540u));
    }
    r[10] = WR(0xD8); r[11] = WR(0xDC); r[12] = WR(0xE0);
    k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
    if (r[31] != ra0) c->ret_to = r[31];
    #undef WP
    #undef WHS
    #undef WHU
    #undef WB
    #undef WS16
    #undef AW32
    #undef AS16
}
#undef SUBCALL
#undef B8A
ARM_CODE RR_PIN __attribute__((noinline)) static void sub641_native(R3K *c) { sub641_body(c, 0); }
ARM_CODE RR_PIN __attribute__((noinline)) static void sub648_native(R3K *c) { sub641_body(c, 1); }

void F_80066258(R3K *c); void F_8006642C(R3K *c); void F_800663EC(R3K *c); void F_800664D0(R3K *c);
void F_8006A8FC(R3K *c); void F_8006AAD0(R3K *c); void F_8006AA90(R3K *c); void F_8006AB74(R3K *c);
#define SUBCALL(fn, ret) do { c->r[31] = (ret); fn(c); RR_AFTER_CALL(ret); rr_fn_pc = v ? 0x8006ABD0u : 0x8006652Cu; } while (0)
#define VA(a) ((a) + (v ? 0x46A8u : 0u))
#define F_ROW(c) (v ? F_8006A8FC(c) : F_80066258(c))
#define F_UV(c) (v ? F_8006AAD0(c) : F_8006642C(c))
#define F_UV2(c) (v ? F_8006AA90(c) : F_800663EC(c))
#define F_END(c) (v ? F_8006AB74(c) : F_800664D0(c))
#ifndef ROW_DEFER
#define ROW_DEFER 1
#endif
static int row_defer;
static inline __attribute__((always_inline)) void sub667_body(R3K *c, const int v)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    const uint32_t ra0 = r[31];
    const uint32_t w = r[4];
    uint8_t *Wp = PTR(w);
    #define WP(a) (Wp + ((a) - w))
    #define WHS(o) ((uint32_t)(int32_t)*(int16_t *)(Wp + (o)))
    #define WHU(o) ((uint32_t)*(uint16_t *)(Wp + (o)))
    #define WB(o) ((uint32_t)Wp[o])
    #define WS16(o, v) (*(uint16_t *)(Wp + (o)) = (uint16_t)(v))
    #define AW32(a, v) (*(uint32_t *)WP(a) = (v))
    #define AS16(a, v) (*(uint16_t *)WP(a) = (uint16_t)(v))
    if (v) WW(0x104, d[22]);
    WW(0xC4, r[31]);
    WS16(0x136, r[10]); WS16(0x142, r[11]); WS16(0x14E, r[12]); WS16(0x15A, r[13]);
    if (subcut > 0)
        for (int i = 6; i <= 7; i++) { int mn = subcut >= 4 ? 0 : 1, l = (int)r[i] - subcut; r[i] = (uint32_t)(l < mn ? ((int)r[i] < mn ? (int)r[i] : mn) : l); }
    r[10] = 0x1000; r[11] = 1;
    r[17] = r[10] >> (r[6] & 31);
    r[18] = r[10] >> (r[7] & 31);
    r[7] = r[11] << (r[7] & 31);
    r[22] = r[7] << 3; r[23] = r[7] << 2; r[7] = r[22] + r[23];
    WW(0xC8, r[7]);
    r[8] = w + 0x178;
    r[9] = w + 0x25C;
    r[7] += r[8];
    r[22] = r[8] + 12;
    r[10] = WR(0x130); r[11] = WR(0x134);
    AW32(r[8], r[10]); AW32(r[8] + 4, r[11]);
    r[10] = WR(0x148); r[11] = WR(0x14C);
    AW32(r[7], r[10]); AW32(r[7] + 4, r[11]);
    r[6] = 0x1000;
    row_defer = ROW_DEFER;
    SUBCALL(F_ROW, VA(0x8006659Cu));
    row_defer = 0;
    r[10] = r[19] & 2;
    if (!r[10]) {
        r[10] = WR(0xF4);
        if (!(r[19] & 1)) {
            r[11] = WR(0xF8); r[12] = WR(0x100);
            SUBCALL(F_UV, VA(0x800665BCu));
            r[10] = WR(0xF4); r[11] = WR(0xFC); r[12] = WR(0x100);
            SUBCALL(F_UV, VA(0x800665CCu));
        }
        r[14] = r[8] + 0x18; r[15] = r[7];
        SUBCALL(F_END, VA(0x800665D8u));
    } else r[10] = r[19] & 1;
    r[5] = 0x1000;
    for (;;) {
        r[5] -= r[17];
        d[8] = r[5];
        r[10] = WHS(0x130); r[11] = WHS(0x132); r[12] = WHS(0x134);
        r[13] = WHS(0x13C); r[14] = WHS(0x13E); r[15] = WHS(0x140);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        r[10] = WHS(0x142);
        gte_cmd(c, 0x980011u);
        r[11] = WB(0x136) << 4; r[12] = WB(0x137) << 4;
        r[7] = WR(0xC8);
        r[23] = r[8]; r[8] = r[9]; r[9] = r[23];
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[8], r[13]); AS16(r[8] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[8] + 4, r[15]);
        r[10] = WHS(0x148); r[11] = WHS(0x14A); r[12] = WHS(0x14C);
        r[13] = WHS(0x154); r[14] = WHS(0x156); r[15] = WHS(0x158);
        r[7] += r[8];
        r[24] = d[22];
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
        d[9] = r[13]; d[10] = r[14]; d[11] = r[15];
        AS16(r[8] + 6, r[24]);
        gte_cmd(c, 0x980011u);
        r[10] = WHS(0x15A);
        r[11] = WB(0x14E) << 4; r[12] = WB(0x14F) << 4;
        r[13] = (uint32_t)(int32_t)(int16_t)d[9]; r[14] = (uint32_t)(int32_t)(int16_t)d[10]; r[15] = (uint32_t)(int32_t)(int16_t)d[11];
        d[6] = r[10]; k[21] = r[11]; k[22] = r[12];
        AS16(r[7], r[13]); AS16(r[7] + 2, r[14]);
        gte_cmd(c, 0x780010u);
        AS16(r[7] + 4, r[15]);
        r[13] = d[22];
        AS16(r[7] + 6, r[13]);
        r[22] = r[8] + 12;
        r[6] = 0x1000;
        row_defer = ROW_DEFER && r[5] != 0;
        SUBCALL(F_ROW, VA(0x800666F8u));
        row_defer = 0;
        r[22] = r[8];
        r[10] = r[19] & 2;
        r[23] = r[9];
        if (!r[10]) {
            r[10] = *(uint32_t *)WP(r[22]); r[11] = *(uint32_t *)WP(r[23]);
            SUBCALL(F_UV2, VA(0x80066714u));
            r[10] = *(uint32_t *)WP(r[7]);
            r[11] = r[7] - r[8] + r[9];
            r[11] = *(uint32_t *)WP(r[11]);
            SUBCALL(F_UV2, VA(0x80066728u));
            r[14] = r[8] + 0x18;
            if (!r[5]) { r[15] = r[7]; SUBCALL(F_END, VA(0x80066738u)); }
        }
        {
            uint32_t s6 = r[22], s7 = r[23], s0 = r[16], v0 = r[2], a3 = r[7];
            uint32_t at = r[1], ra, s4, s5, t2, t3, t4, t5, t6, t7, t8, t9;
            uint32_t x0, x1, x2;
            do {
                const uint8_t *p7 = WP(s7), *p6 = WP(s6);
                uint32_t sa = *(const uint32_t *)p7, sb = *(const uint32_t *)p6, se = *(const uint32_t *)(p7 + 12);
                x0 = sa; x1 = sb; x2 = se;
                int32_t m1 = nclip(sa, sb, se);
                t2 = (uint32_t)(int32_t)*(const int16_t *)p7; t3 = (uint32_t)(int32_t)*(const int16_t *)p6;
                t4 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 12); t5 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 12);
                t6 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 2); t7 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 2);
                t8 = (uint32_t)(int32_t)*(const int16_t *)(p7 + 14); t9 = (uint32_t)(int32_t)*(const int16_t *)(p6 + 14);
                ra = VA(0x8006676Cu);
                {
                    int off = 0;
                    s4 = WHS(112); s5 = WHS(108);
                    if ((int32_t)s4 < (int32_t)t2 && (int32_t)s4 < (int32_t)t3 && (int32_t)s4 < (int32_t)t4 && (int32_t)s4 < (int32_t)t5) off = 1;
                    s4 = WHS(114);
                    if (!off) {
                        if ((int32_t)t2 < (int32_t)s5 && (int32_t)t3 < (int32_t)s5 && (int32_t)t4 < (int32_t)s5 && (int32_t)t5 < (int32_t)s5) off = 1;
                        s5 = WHS(110);
                        if (!off && (int32_t)s4 < (int32_t)t6 && (int32_t)s4 < (int32_t)t7 && (int32_t)s4 < (int32_t)t8 && (int32_t)s4 < (int32_t)t9) off = 1;
                        if (!off && (int32_t)t6 < (int32_t)s5 && (int32_t)t7 < (int32_t)s5 && (int32_t)t8 < (int32_t)s5 && (int32_t)t9 < (int32_t)s5) off = 1;
                    }
                    at = (uint32_t)off;
                }
                t3 = (uint32_t)m1;
                t2 = WR(100);
                if (!at) {
                    uint32_t sf = *(const uint32_t *)(p6 + 12);
                    x0 = sf;
                    t2 = 0 < (int32_t)t2; t3 = 0 < (int32_t)t3;
                    int32_t m2 = nclip(sf, sb, se);
                    s4 = sa; s5 = sb; at = se; ra = sf;
                    RW(s0 + 8, s4); RW(s0 + 16, s5);
                    t4 = (uint32_t)m2;
                    t3 ^= t2;
                    t4 = (int32_t)t4 < 0; t4 ^= t2;
                    t3 |= t4;
                    RW(s0 + 24, at);
                    if (t3) {
                        RW(s0 + 32, ra);
                        s4 = WHU(0xD4) << 16 | *(const uint16_t *)(p7 + 6);
                        s5 = WHU(0xD6) << 16 | *(const uint16_t *)(p6 + 6);
                        at = (uint32_t)(int32_t)*(const int16_t *)(p7 + 18); ra = (uint32_t)(int32_t)*(const int16_t *)(p6 + 18);
                        RW(s0 + 12, s4); RW(s0 + 20, s5);
                        *(uint16_t *)RP(s0 + 28) = (uint16_t)at;
                        s4 = WR(0x138);
                        *(uint16_t *)RP(s0 + 36) = (uint16_t)ra;
                        RW(s0 + 4, s4);
                        s4 = RR(v0);
                        s5 = (s0 << 8) >> 8;
                        at = 0x09000000u;
                        s4 |= at;
                        RW(v0, s5); RW(s0, s4);
                        s0 += 40;
                    }
                }
                s6 += 12;
                s4 = s6 < a3;
                s7 += 12;
                if (s4) RR_LOOP_CHECK(VA(0x80066828u));
            } while (s4);
            r[1] = at; r[10] = t2; r[11] = t3; r[12] = t4; r[13] = t5; r[14] = t6; r[15] = t7;
            r[16] = s0; r[20] = s4; r[21] = s5; r[22] = s6; r[23] = s7; r[24] = t8; r[25] = t9; r[31] = ra;
            d[12] = x0; d[13] = x1; d[14] = x2;
            gte_cmd(c, 0x1400006u);
        }
        r[31] = WR(0xC4);
        if (!r[5]) break;
        RR_LOOP_CHECK(VA(0x80066830u));
    }
    if (!v) {
        r[10] = WR(0xD8); r[11] = WR(0xDC); r[12] = WR(0xE0);
        k[21] = r[10]; k[22] = r[11]; k[23] = r[12];
    }
    if (r[31] != ra0) c->ret_to = r[31];
    #undef WP
    #undef WHS
    #undef WHU
    #undef WB
    #undef WS16
    #undef AW32
    #undef AS16
}
#undef SUBCALL
#undef VA
#undef F_ROW
#undef F_UV
#undef F_UV2
#undef F_END
ARM_CODE RR_PIN __attribute__((noinline)) static void sub667_native(R3K *c) { sub667_body(c, 0); }
ARM_CODE RR_PIN __attribute__((noinline)) static void sub6ab_native(R3K *c) { sub667_body(c, 1); }

static inline __attribute__((always_inline)) void row_native(R3K *c, const int gouraud)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    const uint32_t ra0 = r[31];
    #define HS(a) ((uint32_t)(int32_t)*(const int16_t *)PTR(a))
    #define BU(a) ((uint32_t)*(const uint8_t *)PTR(a))
    #define WD(a) (*(uint32_t *)PTR(a))
    #define WH16(a, v) (*(uint16_t *)PTR(a) = (uint16_t)(v))
    int pts = 0;
    uint32_t P_ir0 = 0, P_c1 = 0, P_f1[2] = { 0 }, P_b2 = 0, P_c2 = 0;
    uint32_t L_ir0 = 0, L_a[3] = { 0 }, L_b[3] = { 0 }, L_c1 = 0, L_f1[2] = { 0 }, L_c2 = 0, L_f2[3] = { 0 };
    r[6] -= r[18];
    r[10] = HS(r[7]);
    if (r[6] != 0) {
        r[11] = HS(r[7] + 2); r[12] = HS(r[7] + 4);
        r[13] = HS(r[8]); r[14] = HS(r[8] + 2); r[15] = HS(r[8] + 4);
        uint32_t rgb2 = 0;
        int first = 1;
        for (;;) {
            if (!first) {
                if (gouraud) { r[24] = rgb2; WD(r[22] + 8) = r[24]; }
                r[22] += 12;
            }
            first = 0;

            int32_t ir0 = (int32_t)r[6];
            int32_t a0 = (int32_t)r[10], a1 = (int32_t)r[11], a2 = (int32_t)r[12];
            int32_t b0 = (int32_t)r[13], b1 = (int32_t)r[14], b2 = (int32_t)r[15];
            P_ir0 = L_ir0; P_c1 = L_c1; P_f1[0] = L_f1[0]; P_f1[1] = L_f1[1]; P_b2 = L_b[2]; P_c2 = L_c2;
            L_ir0 = r[6]; L_a[0] = r[10]; L_a[1] = r[11]; L_a[2] = r[12]; L_b[0] = r[13]; L_b[1] = r[14]; L_b[2] = r[15];
            int32_t i1 = clampi(interp1((int64_t)a0 << 12, b0, ir0), -0x8000, 0x7FFF);
            int32_t i2 = clampi(interp1((int64_t)a1 << 12, b1, ir0), -0x8000, 0x7FFF);
            int32_t i3 = clampi(interp1((int64_t)a2 << 12, b2, ir0), -0x8000, 0x7FFF);
            r[10] = HS(r[7] + 6);
            r[11] = BU(r[8] + 6);
            r[12] = BU(r[8] + 7);
            r[11] <<= 4; r[12] <<= 4;
            r[13] = (uint32_t)i1; r[14] = (uint32_t)i2; r[15] = (uint32_t)i3;
            WH16(r[22], r[13]); WH16(r[22] + 2, r[14]);
            {
                int32_t fc[3] = { (int32_t)r[11], (int32_t)r[12], b2 };
                L_c1 = r[10]; L_f1[0] = r[11]; L_f1[1] = r[12];
                rgb2 = dpcs(r[10], fc, ir0);
            }
            WH16(r[22] + 4, r[15]);
            if (!gouraud) {
                r[10] = HS(r[7]); r[11] = HS(r[7] + 2); r[12] = HS(r[7] + 4);
                r[13] = HS(r[8]); r[14] = HS(r[8] + 2); r[15] = HS(r[8] + 4);
                r[6] -= r[18];
                r[24] = rgb2;
                WH16(r[22] + 6, r[24]);
                pts++;
                if (r[6] == 0) break;
                RR_LOOP_CHECK(0x80066324u);
                continue;
            }
            r[10] = BU(r[8] + 8) << 4; r[11] = BU(r[8] + 9) << 4; r[12] = BU(r[8] + 10) << 4;
            r[13] = rgb2;
            {
                int32_t fc[3] = { (int32_t)r[10], (int32_t)r[11], (int32_t)r[12] };
                L_c2 = WD(r[7] + 8); L_f2[0] = r[10]; L_f2[1] = r[11]; L_f2[2] = r[12];
                WH16(r[22] + 6, r[13]);
                rgb2 = dpcs(L_c2, fc, ir0);
            }
            r[10] = HS(r[7]); r[11] = HS(r[7] + 2); r[12] = HS(r[7] + 4);
            r[13] = HS(r[8]); r[14] = HS(r[8] + 2);
            r[6] -= r[18];
            r[15] = HS(r[8] + 4);
            pts++;
            if (r[6] == 0) break;
            RR_LOOP_CHECK(0x80063F90u);
        }
        if (gouraud) { r[24] = rgb2; WD(r[22] + 8) = r[24]; }
    }

    Gte g;
    gte_load(&g, c);
    uint32_t sz3 = d[19], last_sz3 = sz3, L_v[6] = { 0 };
    uint32_t sxy[3], sz[3];
    r[22] = r[8];
    r[10] = HS(r[22] + 4); r[11] = HS(r[22] + 0x10); r[12] = HS(r[22] + 0x1C);
    for (;;) {
        uint32_t x0 = WD(r[22]), x1 = WD(r[22] + 12), x2 = WD(r[22] + 24);
        L_v[0] = x0; L_v[1] = r[10]; L_v[2] = x1; L_v[3] = r[11]; L_v[4] = x2; L_v[5] = r[12];
        last_sz3 = sz3;
        int er = 0;
        sxy[0] = rtpe(&g, k, x0, r[10], &sz[0], &er, 0);
        sxy[1] = rtpe(&g, k, x1, r[11], &sz[1], &er, 0);
        sxy[2] = rtpe(&g, k, x2, r[12], &sz[2], &er, 1);
        sz3 = sz[2];
        r[22] += 0x24;
        r[10] = r[22] < r[7];
        int more = r[10] != 0;
        r[10] = HS(r[22] + 4);
        if (!more) break;
        r[11] = HS(r[22] + 0x10); r[12] = HS(r[22] + 0x1C);
        WD(r[22] - 0x24) = sxy[0]; WD(r[22] - 0x18) = sxy[1]; WD(r[22] - 0xC) = sxy[2];
        r[24] = sz[0]; r[25] = sz[1]; r[1] = sz[2];
        WH16(r[22] - 0x20, r[24]); WH16(r[22] - 0x14, r[25]); WH16(r[22] - 8, r[1]);
        RR_LOOP_CHECK(0x80064030u);
    }
    WD(r[22] - 0x24) = sxy[0]; WD(r[22] - 0x18) = sxy[1]; WD(r[22] - 0xC) = sxy[2];
    r[10] = sz[0]; r[11] = sz[1]; r[12] = sz[2];
    WH16(r[22] - 0x20, r[10]); WH16(r[22] - 0x14, r[11]); WH16(r[22] - 8, r[12]);
    if (row_defer) {

        d[16] = last_sz3; d[17] = sz[0]; d[18] = sz[1]; d[19] = sz[2];
        d[12] = sxy[0]; d[13] = sxy[1]; d[14] = sxy[2];
        for (int i = 0; i < 6; i++) d[i] = L_v[i];
        if (r[31] != ra0) c->ret_to = r[31];
        return;
    }

    if (pts) {
        if (pts > 1) {
            if (gouraud) d[6] = P_c2;
            else {
                d[8] = P_ir0; d[6] = P_c1; k[21] = P_f1[0]; k[22] = P_f1[1]; k[23] = P_b2;
                gte_cmd(c, 0x780010u);
            }
        }
        d[8] = L_ir0; d[9] = L_a[0]; d[10] = L_a[1]; d[11] = L_a[2];
        k[21] = L_b[0]; k[22] = L_b[1]; k[23] = L_b[2];
        gte_cmd(c, 0x980011u);
        d[6] = L_c1; k[21] = L_f1[0]; k[22] = L_f1[1];
        gte_cmd(c, 0x780010u);
        if (gouraud) { d[6] = L_c2; k[21] = L_f2[0]; k[22] = L_f2[1]; k[23] = L_f2[2]; gte_cmd(c, 0x780010u); }
    }
    d[19] = last_sz3;
    for (int i = 0; i < 6; i++) d[i] = L_v[i];
    gte_cmd(c, 0x280030u);
    if (r[31] != ra0) c->ret_to = r[31];
    #undef HS
    #undef BU
    #undef WD
    #undef WH16
}
ARM_CODE RR_PIN __attribute__((noinline)) static void row641_native(R3K *c) { row_native(c, 1); }
ARM_CODE RR_PIN __attribute__((noinline)) static void row667_native(R3K *c) { row_native(c, 0); }

ARM_CODE static void track3_native(R3K *c) { track3_run(c, 0); }
ARM_CODE static void track4_native(R3K *c) { track3_run(c, 1); }
ARM_CODE static void track_native(R3K *c) { track_run(c, 0); }
ARM_CODE static void track2_native(R3K *c) { track_run(c, 1); }

static inline __attribute__((always_inline)) void tri_body(R3K *c, const int tx)
{
    Gte g;
    gte_load(&g, c);
    const uint32_t *k = c->gte_c;
    int32_t zsf3 = LO(k[ZSF3]);
    int32_t fc[3] = { (int32_t)k[RFC], (int32_t)k[GFC], (int32_t)k[BFC] };
    uint32_t rec = c->r[4], w = c->r[5];
    int32_t n = (int32_t)c->r[6];
    uint8_t *Wp = PTR(w);
    uint32_t vbase = WR(12);
    {
        uint32_t a = RR(rec);
        WW(24, vbase + ((a & 0xFFFF) << 3)); WW(28, vbase + ((uint32_t)((int32_t)a >> 16) << 3));
        WW(32, vbase + ((uint32_t)(int32_t)*(int16_t *)RP(rec + 4) << 3));
    }
    uint32_t t2 = R32(0x1F800000);
    uint32_t last_rgbc = c->gte_d[6];
    int drew = 0;
    uint32_t lc[3] = { 0, 0, 0 };
    for (;;) {
      do {
        uint32_t va = WR(24), vb = WR(28), vc = WR(32);
        uint32_t z0, z1, z2;
        uint32_t p0 = rtp(&g, RR(va), RR(va + 4), &z0), p1 = rtp(&g, RR(vb), RR(vb + 4), &z1), p2 = rtp(&g, RR(vc), RR(vc + 4), &z2);
        {
            uint32_t a = RR(rec + (tx ? 32 : 20));
            WW(24, vbase + ((a & 0xFFFF) << 3)); WW(28, vbase + ((uint32_t)((int32_t)a >> 16) << 3));
            WW(32, vbase + ((uint32_t)(int32_t)*(int16_t *)RP(rec + (tx ? 36 : 24)) << 3));
        }
        if (tx) { RW(t2 + 12, RR(rec + 20)); RW(t2 + 24, RR(rec + 24)); RW(t2 + 36, RR(rec + 28)); }
        int32_t otz = clampi((int32_t)(((int64_t)zsf3 * (z0 + z1 + z2)) >> 12), 0, 0xFFFF);
        WW(4, (uint32_t)otz);
        if (otz <= 0) continue;
        WW(40, p0); WW(44, p1); WW(48, p2);
        if (tx) { RW(t2 + 8, p0); RW(t2 + 20, p1); RW(t2 + 32, p2); }
        else { RW(t2 + 8, p0); RW(t2 + 16, p1); RW(t2 + 24, p2); }
        {
            int32_t xa = LO(p0), xb = LO(p1), xc = LO(p2);
            if (xa < 0 && xb < 0 && xc < 0) continue;
            if (xa >= 320 && xb >= 320 && xc >= 320) continue;
            int32_t ya = HI(p0), yb = HI(p1), yc = HI(p2);
            if (ya < 0 && yb < 0 && yc < 0) continue;
            if (ya >= 240 && yb >= 240 && yc >= 240) continue;
        }
        uint32_t c0 = RR(rec + 8), c1 = RR(rec + 12), c2 = RR(rec + 16);
        int32_t ir0 = LO(WR(0));
        uint32_t code = c0 & 0xFF000000u;
        lc[0] = dpcs((c0 & 0xFFFFFF) | code, fc, ir0);
        lc[1] = dpcs((c1 & 0xFFFFFF) | code, fc, ir0);
        lc[2] = dpcs((c2 & 0xFFFFFF) | code, fc, ir0);
        last_rgbc = c0; drew = 1;
        if (tx) { RW(t2 + 4, lc[0]); RW(t2 + 16, lc[1]); RW(t2 + 28, lc[2]); }
        else { RW(t2 + 4, lc[0]); RW(t2 + 12, lc[1]); RW(t2 + 20, lc[2]); }
        uint32_t slot = R32(0x1F800004) + ((uint32_t)(int32_t)*(int8_t *)RP(rec + (tx ? 31 : 7)) << 2) + 2808;
        RW(t2, RR(slot));
        RW8(t2 + 3, tx ? 9 : 6);
        RW(slot, t2);
        RW8(slot + 3, 0);
        t2 += tx ? 40 : 28;
      } while (0);
        rec += tx ? 32 : 20;
        if (--n <= 0) break;
    }
    if (drew) { c->gte_d[6] = last_rgbc; c->gte_d[20] = lc[0]; c->gte_d[21] = lc[1]; c->gte_d[22] = lc[2]; }
    W32(0x1F800000, t2);
    c->r[2] = rec;
    c->r[4] = rec;
    c->r[6] = (uint32_t)n;
}
ARM_CODE static void tri_native(R3K *c) { tri_body(c, 0); }
ARM_CODE static void tri2_native(R3K *c) { tri_body(c, 1); }

typedef struct { uint32_t rec; int st; uint32_t rgb[3]; } Q669;
static void q669_replay(R3K *c, const Q669 *q)
{
    uint32_t *d = c->gte_d, *k = c->gte_c, r = q->rec;
    d[0] = RR(r + 40); d[1] = RHS(r + 38);
    gte_cmd(c, 0x4A2012);
    if (q->st < 2) return;
    k[TRX] = d[25] << 2; k[TRY] = d[26] << 2; k[TRZ] = d[27] << 2;
    d[0] = RR(r); d[1] = RHS(r + 4); d[2] = RR(r + 8); d[3] = RHS(r + 6); d[4] = RR(r + 12); d[5] = RHS(r + 16);
    gte_cmd(c, 0x280030);
    if (q->st < 3) return;
    d[0] = RR(r + 20); d[1] = RHS(r + 18);
    gte_cmd(c, 0x180001);
    if (q->st < 4) return;
    gte_cmd(c, 0x168002E);
    if (q->st < 5) return;
    d[20] = q->rgb[0]; d[21] = q->rgb[1]; d[22] = q->rgb[2];
    d[6] = RR(r + 44);
    gte_cmd(c, 0x780010);
}
ARM_CODE RR_PIN __attribute__((noinline)) static void obj669_run(R3K *c)
{
    uint32_t R[32];
    memcpy(R, c->r, sizeof R);
    #define AT R[1]
    #define V0 R[2]
    #define V1 R[3]
    #define A0 R[4]
    #define A1 R[5]
    #define A2 R[6]
    #define A3 R[7]
    #define T0 R[8]
    #define T1 R[9]
    #define T2 R[10]
    #define T3 R[11]
    #define T4 R[12]
    #define T5 R[13]
    #define T6 R[14]
    #define T7 R[15]
    #define S0 R[16]
    #define S1 R[17]
    #define S2 R[18]
    #define S4 R[20]
    #define S5 R[21]
    #define S6 R[22]
    #define T8 R[24]
    #define T9 R[25]
    #define RA R[31]
    uint32_t *d = c->gte_d, *k = c->gte_c;
    uint32_t lo = c->lo, hi = c->hi;
    uint32_t w = A0;
    uint8_t *Wp = PTR(w);
    S1 = 0; S2 = R32(A1); A2 = A0; A3 = 0;
    for (int i = 0; i < 8; i++) WW(336 + 4 * i, gte_read_ctrl(c, i));
    for (int i = 0; i < 5; i++) k[i] = R32(0x800FF498u + 4 * i);
    for (int i = 0; i < 8; i++) WW(368 + 4 * i, gte_read_ctrl(c, 8 + i));
    for (int i = 0; i < 8; i++) k[8 + i] = R32(0x800FF470u + 4 * i);
    S4 = 0x800FF470u;
    T2 = k[8]; T3 = k[9]; T4 = k[10]; T5 = k[11]; T6 = k[12]; T7 = k[13]; T8 = k[14]; T9 = k[15];
    Gte g;
    gte_load(&g, c);
    const int32_t fc[3] = { (int32_t)k[RFC], (int32_t)k[GFC], (int32_t)k[BFC] };
    const int32_t bk[3] = { (int32_t)k[RBK], (int32_t)k[GBK], (int32_t)k[BBK] };
    int big_bk = 0;
    for (int i = 0; i < 3; i++) if ((uint32_t)bk[i] + 0x40000000u >= 0x80000000u) big_bk = 1;
    uint32_t rgb[3] = { d[20], d[21], d[22] };
    Q669 cur, qs[6];
    uint32_t qseq[6] = { 0 }, seq = 0;
    int qv[6] = { 0 };
    int v0_set = 0;
    uint32_t cxy = 0, cz = 0;
    #define Q_SET(i) do { qs[i] = cur; qseq[i] = seq; qv[i] = 1; } while (0)
    #define COMMIT() do { if (cur.st >= 5) Q_SET(0); if (cur.st >= 4) Q_SET(1); if (cur.st >= 3) Q_SET(2); \
        if (cur.st >= 2) { qs[3] = qs[4]; qseq[3] = qseq[4]; qv[3] = qv[4]; Q_SET(4); } Q_SET(5); } while (0)
obj:
    S1 += 1;
    T2 = S1 - S2;
    if ((int32_t)T2 > 0) { T2 = S1 << 2; goto done; }
    T2 = (S1 << 2) + A1; T2 = R32(T2);
    T1 = R32(T2 + 48); T2 = 48;
    T0 = T1 >> 16; T1 &= 0xFFFF;
    { uint64_t p = (uint64_t)T0 * 48u; lo = (uint32_t)p; hi = (uint32_t)(p >> 32); }
    T2 = R32(0x800FFA20u);
    T0 = lo + T2;
    if (T1 == 0) goto obj;
    T2 = RR(T0 + 40); T3 = RHS(T0 + 38);
l_a58:
    WW(400, T2); WW(404, T3);
l_a60:
    T2 = RR(T0); T3 = RR(T0 + 8); T4 = RR(T0 + 12); T5 = RR(T0 + 20); T6 = RHS(T0 + 4);
    WW(304, T2); WW(312, T3); WW(320, T4);
l_a80:
    T7 = RHS(T0 + 6); T8 = RHS(T0 + 16); T9 = RHS(T0 + 18);
    WW(328, T5); WW(308, T6); WW(316, T7); WW(324, T8); WW(332, T9);
l_aa0:
    cxy = WR(400); cz = WR(404); v0_set = 1;
    T0 += 48;
    if (T1 == 0) goto obj;
    T1 -= 1;
    {
        seq++;
        cur.rec = T0 - 48; cur.st = 1; cur.rgb[0] = rgb[0]; cur.rgb[1] = rgb[1]; cur.rgb[2] = rgb[2];
        int32_t mac[3];
        int e;
        if (!big_bk) {
            int32_t lv[3];
            llm3(&g, cxy, cz, lv);
            for (int i = 0; i < 3; i++) mac[i] = bk[i] + lv[i];
            e = ((uint32_t)mac[0] + 0x8000u > 0xFFFFu) | ((uint32_t)mac[1] + 0x8000u > 0xFFFFu);
        } else {
            d[0] = cxy; d[1] = cz;
            gte_cmd(c, 0x4A2012);
            mac[0] = (int32_t)d[25]; mac[1] = (int32_t)d[26]; mac[2] = (int32_t)d[27];
            e = (int)(k[FLAG] >> 31);
        }
        T2 = RR(T0 + 40); T3 = RHS(T0 + 38);
        S6 = (uint32_t)e;
        T4 = (uint32_t)mac[0] << 2;
        if (S6) { COMMIT(); goto l_a58; }
        T5 = (uint32_t)mac[1] << 2; T6 = (uint32_t)mac[2] << 2;
        k[TRX] = T4; k[TRY] = T5; k[TRZ] = T6;
        g.tx = (int32_t)T4; g.ty = (int32_t)T5; g.tz = (int32_t)T6;
        int exact = ((uint32_t)T6 + 0x40000000u >= 0x80000000u) | ((uint32_t)T4 + 0x40000000u >= 0x80000000u) | ((uint32_t)T5 + 0x40000000u >= 0x80000000u);
        uint32_t vxy0 = WR(304), vz0 = WR(308), vxy1 = WR(312), vz1 = WR(316), vxy2 = WR(320), vz2 = WR(324);
        uint32_t vxy3 = WR(328), vz3 = WR(332);
        uint32_t p0, p1, p2, p3, z0, z1, z2, z3;
        int32_t ir0 = 0;
        e = 0;
        if (!exact) {
            p0 = rtpe_(&g, k, vxy0, vz0, &z0, &e, 0, NULL);
            p1 = rtpe_(&g, k, vxy1, vz1, &z1, &e, 0, NULL);
            p2 = rtpe_(&g, k, vxy2, vz2, &z2, &e, 1, NULL);
        } else {
            d[0] = vxy0; d[1] = vz0; d[2] = vxy1; d[3] = vz1; d[4] = vxy2; d[5] = vz2;
            gte_cmd(c, 0x280030);
            p0 = d[12]; p1 = d[13]; p2 = d[14]; z0 = d[17]; z1 = d[18]; z2 = d[19];
            e = (int)(k[FLAG] >> 31);
        }
        cur.st = 2;
        WW(400, T2); WW(404, T3);
        T2 = RR(T0); T3 = RR(T0 + 8); T4 = RR(T0 + 12); T5 = RR(T0 + 20); T6 = RHS(T0 + 4);
        WW(304, T2); WW(312, T3);
        S6 = (uint32_t)e;
        WW(244, p0);
        WW(320, T4);
        if (S6) { COMMIT(); goto l_a80; }
        WW(248, p1); WW(252, p2);
        WW(328, T5);
        e = 0;
        if (!exact) p3 = rtpe_(&g, k, vxy3, vz3, &z3, &e, 1, &ir0);
        else {
            d[0] = vxy3; d[1] = vz3;
            gte_cmd(c, 0x180001);
            p3 = d[14]; z3 = d[19]; ir0 = LO(d[8]);
            e = (int)(k[FLAG] >> 31);
        }
        cur.st = 3;
        T7 = RHS(T0 + 6); T8 = RHS(T0 + 16); T9 = RHS(T0 + 18);
        WW(308, T6); WW(316, T7); WW(324, T8);
        S6 = (uint32_t)e;
        WW(256, p3);
        WW(332, T9);
        if (S6) { COMMIT(); goto l_aa0; }
        uint32_t otz = (uint32_t)clampi((int32_t)(((int64_t)(int32_t)g.zsf4 * (int64_t)(z0 + z1 + z2 + z3)) >> 12), 0, 0xFFFF);
        cur.st = 4;
        RA = 0x80066B94u;
        T2 = WR(96);
        {
            int off = 0;
            S4 = WH(112); S5 = WH(108);
            T6 = WH(244); T7 = WH(248); T8 = WH(252); T9 = WH(256);
            if ((int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
            S4 = WH(114);
            if (!off) {
                if ((int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                S5 = WH(110);
                if (!off) {
                    T6 = WH(246); T7 = WH(250); T8 = WH(254); T9 = WH(258);
                    if ((int32_t)S4 < (int32_t)T6 && (int32_t)S4 < (int32_t)T7 && (int32_t)S4 < (int32_t)T8 && (int32_t)S4 < (int32_t)T9) off = 1;
                    else if ((int32_t)T6 < (int32_t)S5 && (int32_t)T7 < (int32_t)S5 && (int32_t)T8 < (int32_t)S5 && (int32_t)T9 < (int32_t)S5) off = 1;
                }
            }
            AT = (uint32_t)off;
        }
        T3 = otz;
        V0 = (uint32_t)((int32_t)T3 >> (T2 & 31));
        if (AT) { COMMIT(); goto l_aa0; }
        AT = V0 - 1 < 447u;
        T4 = WH(92);
        if (!AT) { COMMIT(); goto l_aa0; }
        uint32_t rgbc = RR(T0 - 4);
        AT = (int32_t)T3 < (int32_t)T4;
        AT ^= 1;
        uint32_t col = dpcs(rgbc, fc, ir0);
        rgb[0] = rgb[1]; rgb[1] = rgb[2]; rgb[2] = col;
        cur.st = 5;
        V1 = RHS(T0 - 12);
        T2 = WR(4);
        T3 = (uint32_t)((int32_t)V1 >> 8);
        V0 += T3; V0 <<= 2;
        W32(S0 + 4, col);
        T2 += 512; V0 += T2;
        AT = V1 & AT;
        T2 = RR(T0 - 24); T3 = RR(T0 - 20); T4 = RR(T0 - 16);
        T5 = T4 >> 16;
        if (AT) {
            AT = 0xFFFF0000u;
            V1 = T2 & AT; T2 = ((T2 >> 1) & 0x7F7F) | V1;
            V1 = T3 & AT; T3 = ((T3 >> 1) & 0x7F7F) | V1;
            T4 = (T4 >> 1) & 0x7F7F; T5 = (T5 >> 1) & 0x7F7F;
        }
        W32(S0 + 12, T2); W32(S0 + 20, T3);
        *(uint16_t *)PTR(S0 + 28) = (uint16_t)T4; *(uint16_t *)PTR(S0 + 36) = (uint16_t)T5;
        T2 = WR(244); T3 = WR(248); T4 = WR(252); T5 = WR(256);
        W32(S0 + 8, T2); W32(S0 + 16, T3); W32(S0 + 24, T4); W32(S0 + 32, T5);
        T2 = S0 << 8;
        T3 = R32(V0);
        T2 >>= 8;
        AT = 0x09000000u;
        T3 |= AT;
        W32(V0, T2); W32(S0, T3);
        S0 += 40;
        COMMIT();
        goto l_aa0;
    }
done:
    {
        int idx[6], n = 0;
        for (int i = 0; i < 6; i++) {
            if (!qv[i]) continue;
            int dup = 0;
            for (int j = 0; j < n; j++) if (qseq[idx[j]] == qseq[i]) { dup = 1; if (qs[i].st > qs[idx[j]].st) idx[j] = i; }
            if (!dup) idx[n++] = i;
        }
        for (int a = 1; a < n; a++) for (int b = a; b > 0 && qseq[idx[b - 1]] > qseq[idx[b]]; b--) { int t = idx[b]; idx[b] = idx[b - 1]; idx[b - 1] = t; }
        for (int j = 0; j < n; j++) q669_replay(c, &qs[idx[j]]);
        if (v0_set) { d[0] = cxy; d[1] = cz; }
    }
    T2 = WR(336); T3 = WR(340); T4 = WR(344); T5 = WR(348); T6 = WR(352); T7 = WR(356); T8 = WR(360); T9 = WR(364);
    k[0] = T2; k[1] = T3; k[2] = T4; k[3] = T5; k[4] = T6; k[5] = T7; k[6] = T8; k[7] = T9;
    T2 = WR(368); T3 = WR(372); T4 = WR(376); T5 = WR(380); T6 = WR(384); T7 = WR(388); T8 = WR(392); T9 = WR(396);
    k[8] = T2; k[9] = T3; k[10] = T4; k[11] = T5; k[12] = T6; k[13] = T7; k[14] = T8; k[15] = T9;
    T2 = WR(124);
    T3 = R32(T2);
    T2 += 4;
    WW(124, T2);
    memcpy(c->r, R, sizeof R); c->lo = lo; c->hi = hi;
    rr_jump(c, T3);
    #undef Q_SET
    #undef COMMIT
    #undef AT
    #undef V0
    #undef V1
    #undef A0
    #undef A1
    #undef A2
    #undef A3
    #undef T0
    #undef T1
    #undef T2
    #undef T3
    #undef T4
    #undef T5
    #undef T6
    #undef T7
    #undef S0
    #undef S1
    #undef S2
    #undef S4
    #undef S5
    #undef S6
    #undef T8
    #undef T9
    #undef RA
}
ARM_CODE static void obj669_native(R3K *c) { obj669_run(c); }

ARM_CODE RR_PIN __attribute__((noinline)) static void proj5fb_run(R3K *c)
{
    uint32_t *r = c->r, *d = c->gte_d, *k = c->gte_c;
    uint32_t w = r[4];
    uint8_t *Wp = PTR(w);
    uint32_t a2 = r[5] * 12 + r[8];
    uint32_t vb = R32(a2);
    WW(76, vb);
    uint32_t cmd = R32(a2 + 8);
    r[8] = cmd + 4;
    r[5] = R32(cmd);
    if (WR(100)) {
        uint32_t t2 = k[0], t3 = k[1];
        uint32_t t4 = ((uint32_t)-(int32_t)(int16_t)t2 & 0xFFFF) | ((uint32_t)-((int32_t)t2 >> 16) << 16);
        k[0] = t4;
        uint32_t t5 = (uint32_t)-((int32_t)t3 >> 16) << 16;
        t4 = ((uint32_t)-(int32_t)(int16_t)t3 & 0xFFFF) | t5;
        k[1] = t4;
        k[TRX] = 0u - k[TRX];
        r[13] = t5;
    }
    int32_t n = (int32_t)R32(a2 + 4);
    uint32_t sh = WR(96);
    Gte g;
    gte_load(&g, c);
    uint32_t t1 = vb, o2 = 288, o3 = 768, last = 0, prev = 0;
    int iters = 0;
    uint32_t z1 = 0, z2 = 0;
    do {
        uint32_t z0, e_ = 0;
        int err = 0;
        uint32_t p0 = rtpe_(&g, k, R32(t1), R32(t1 + 4), &z0, &err, 0, NULL);
        uint32_t p1 = rtpe_(&g, k, R32(t1 + 8), R32(t1 + 12), &z1, &err, 0, NULL);
        uint32_t p2 = rtpe_(&g, k, R32(t1 + 16), R32(t1 + 20), &z2, &err, 0, NULL);
        (void)e_;
        WW(o2, p0); WW(o2 + 4, p1); WW(o2 + 8, p2);
        *(uint16_t *)(Wp + o3) = (uint16_t)(z0 >> (sh & 31));
        *(uint16_t *)(Wp + o3 + 2) = (uint16_t)(z1 >> (sh & 31));
        *(uint16_t *)(Wp + o3 + 4) = (uint16_t)(z2 >> (sh & 31));
        prev = last; last = t1;
        t1 += 24; o2 += 12; o3 += 6; n -= 3; iters++;
    } while (n > 0);

    r[2] = z2 >> (sh & 31); r[3] = z1 >> (sh & 31);
    r[6] = sh; r[9] = t1; r[10] = w + o2; r[11] = w + o3; r[12] = (uint32_t)n;
    r[14] = R32(t1); r[15] = R32(t1 + 4); r[24] = R32(t1 + 8); r[25] = R32(t1 + 12);

    if (iters > 1) { for (int i = 0; i < 6; i++) d[i] = R32(prev + 4 * i); gte_cmd(c, 0x280030); }
    for (int i = 0; i < 6; i++) d[i] = R32(last + 4 * i);
    gte_cmd(c, 0x280030);
    for (int i = 0; i < 6; i++) d[i] = R32(t1 + 4 * i);
}

#ifndef MODEL_CHECK
#ifdef M3_ITCM
ARM_CODE void hle_Model(R3K *c) { model_native(c); }
#else
MODEL_HOT void hle_Model(R3K *c) { model_native(c); }
#endif
ARM_CODE RR_PIN void hle_Tri(R3K *c) { tri_native(c); }
#ifndef TRI2_AB
#define TRI2_AB 1
#endif
volatile int tri2_on = TRI2_AB;
void F_80017A88_orig(R3K *c);
ARM_CODE RR_PIN void hle_Tri2(R3K *c) { if (tri2_on) tri2_native(c); else F_80017A88_orig(c); }
ARM_CODE RR_PIN void hle_Model2(R3K *c) { model2_native(c); }
ARM_CODE void hle_Track(R3K *c) { track_native(c); }
ARM_CODE void hle_Track2(R3K *c) { track2_native(c); }
ARM_CODE void hle_Track3(R3K *c) { track3_native(c); }
ARM_CODE void hle_Track4(R3K *c) { track4_native(c); }
#ifdef TRK_CHECK

void F_800652EC_orig(R3K *c);
void F_80063A0C_orig(R3K *c);
#define TC_MAX 0x24400
static uint8_t tc_s[TC_MAX], tc_o[TC_MAX];
static R3K tc_sc, tc_oc;
typedef struct { uint32_t calls, bad, rm, gd, gc, sub, off, va, vb, ri, ro, rn, skip, first; } TcStat;
static TcStat tc5, tc6, tc7, tc8, tc9, tc10, tc11, tc12, tc13, tc14, tc15;
static int tc_in;
static void tc_print(const char *nm, const TcStat *t)
{
    if (!t->calls && !t->skip) return;
    printf("%s %lu bad %lu sub %lu sk %lu r%lX gd%lX gc%lX\n @%lX %lX/%lX r%lu %lX/%lX #%lu\n", nm, t->calls, t->bad, t->sub, t->skip,
           t->rm, t->gd, t->gc, t->off, t->va, t->vb, t->ri, t->ro, t->rn, t->first);
}
void trk6_check_print(void) { tc_print("trk5", &tc5); tc_print("trk6", &tc6); tc_print("trk7", &tc7); tc_print("trk8", &tc8); tc_print("sub641", &tc9); tc_print("row641", &tc10); tc_print("row667", &tc11); tc_print("sub667", &tc12); tc_print("sub648", &tc13); tc_print("obj669", &tc14); tc_print("p5fb", &tc15); }
static void tc_check(R3K *c, void (*orig)(R3K *), void (*nat)(R3K *), TcStat *t)
{
    if (tc_in) { nat(c); return; }
    uint32_t a[3] = { 0x1F800000, c->r[16], mr32_i(c->r[4] + 4) }, n[3] = { 0x400, 0x20000, 0x4000 };
    uint8_t *p[3];
    for (int i = 0; i < 3; i++) {
        p[i] = rr_ptr(a[i]);
        uint8_t *e = rr_ptr(a[i] + n[i] - 1);
        if (!p[i] || !e || e - p[i] != (int)n[i] - 1) { t->skip++; nat(c); return; }
    }
    tc_in = 1;
    t->calls++;
    tc_sc = *c;
    for (int i = 0, o = 0; i < 3; o += n[i], i++) memcpy(tc_s + o, p[i], n[i]);
    orig(c);
    if (c->jump_to) rr_resolve(c);
    tc_oc = *c;
    for (int i = 0, o = 0; i < 3; o += n[i], i++) memcpy(tc_o + o, p[i], n[i]);
    *c = tc_sc;
    for (int i = 0, o = 0; i < 3; o += n[i], i++) memcpy(p[i], tc_s + o, n[i]);
    track_d004 = 0;
    nat(c);
    if (c->jump_to) rr_resolve(c);
    if (track_d004) t->sub++;
    int bad = 0, first = !t->bad;
    uint32_t rm = 0;
    for (int i = 1; i < 32; i++) if (tc_oc.r[i] != c->r[i]) rm |= 1u << i;
    if (rm) { bad = 1; if (first) { int i = __builtin_ctz(rm); t->ri = i; t->ro = tc_oc.r[i]; t->rn = c->r[i]; } t->rm |= rm; }
    for (int i = 0; i < 32; i++) {
        if (tc_oc.gte_d[i] != c->gte_d[i]) { t->gd |= 1u << i; bad = 1; }
        if (i != 31 && tc_oc.gte_c[i] != c->gte_c[i]) { t->gc |= 1u << i; bad = 1; }
    }
    for (int i = 0, o = 0; i < 3; o += n[i], i++)
        for (uint32_t j = 0; j < n[i]; j++)
            if (tc_o[o + j] != p[i][j]) { if (first) { t->off = a[i] + j; t->va = tc_o[o + j]; t->vb = p[i][j]; } bad = 1; goto done; }
done:
    if (bad) { if (first) t->first = t->calls; t->bad++; }
    tc_in = 0;
}
#if defined(TRK5_CHECK) || defined(CHECK_T5_ONLY)
void hle_Track5(R3K *c) { tc_check(c, F_800652EC_orig, track5_native, &tc5); }
#else
void hle_Track5(R3K *c) { track5_native(c); }
#endif
#if defined(CHECK_T5_ONLY) || defined(CHECK_T7_ONLY) || defined(CHECK_T8_ONLY) || defined(CHECK_S641_ONLY) || defined(CHECK_R641_ONLY) || defined(CHECK_R667_ONLY) || defined(CHECK_S667_ONLY) || defined(CHECK_S6AB_ONLY) || defined(CHECK_S648_ONLY) || defined(CHECK_O669_ONLY) || defined(CHECK_P5FB_ONLY)
void hle_Track6(R3K *c) { track6_native(c); }
#else
void hle_Track6(R3K *c) { tc_check(c, F_80063A0C_orig, track6_native, &tc6); }
#endif
void F_80065DA4_orig(R3K *c);
#if defined(CHECK_T5_ONLY) || defined(CHECK_T8_ONLY) || defined(CHECK_S641_ONLY) || defined(CHECK_R641_ONLY) || defined(CHECK_R667_ONLY) || defined(CHECK_S667_ONLY) || defined(CHECK_S6AB_ONLY) || defined(CHECK_S648_ONLY) || defined(CHECK_O669_ONLY) || defined(CHECK_P5FB_ONLY)
void hle_Track7(R3K *c) { track7_native(c); }
#else
void hle_Track7(R3K *c) { tc_check(c, F_80065DA4_orig, track7_native, &tc7); }
#endif
void F_80064610_orig(R3K *c);
void F_80063E90_orig(R3K *c);
void F_80066258_orig(R3K *c);
#ifdef CHECK_R667_ONLY
void hle_Row667(R3K *c) { tc_check(c, F_80066258_orig, row667_native, &tc11); }
#else
void hle_Row667(R3K *c) { row667_native(c); }
#endif
void F_8006652C_orig(R3K *c);
#ifdef CHECK_S667_ONLY
void hle_Sub667(R3K *c) { tc_check(c, F_8006652C_orig, sub667_native, &tc12); }
#else
void hle_Sub667(R3K *c) { sub667_native(c); }
#endif
void F_8006ABD0_orig(R3K *c); void F_8006A8FC_orig(R3K *c);
#ifdef CHECK_S6AB_ONLY
void hle_Sub6AB(R3K *c) { tc_check(c, F_8006ABD0_orig, sub6ab_native, &tc12); }
#else
void hle_Sub6AB(R3K *c) { sub6ab_native(c); }
#endif
void hle_Row6A8(R3K *c) { row667_native(c); }
void F_80064E8C_orig(R3K *c);
#ifdef CHECK_S648_ONLY
void hle_Sub648(R3K *c) { tc_check(c, F_80064E8C_orig, sub648_native, &tc13); }
#else
void hle_Sub648(R3K *c) { sub648_native(c); }
#endif
void hle_Row648(R3K *c) { row641_native(c); }
#if defined(CHECK_R641_ONLY) || defined(CHECK_R667_ONLY) || defined(CHECK_S667_ONLY) || defined(CHECK_S6AB_ONLY) || defined(CHECK_S648_ONLY) || defined(CHECK_T5_ONLY) || defined(CHECK_T7_ONLY) || defined(CHECK_O669_ONLY) || defined(CHECK_P5FB_ONLY)
void hle_Track8(R3K *c) { track8_native(c); }
void hle_Sub641(R3K *c) { sub641_native(c); }
#ifdef CHECK_R641_ONLY
void hle_Row641(R3K *c) { tc_check(c, F_80063E90_orig, row641_native, &tc10); }
#else
void hle_Row641(R3K *c) { row641_native(c); }
#endif
#elif defined(CHECK_S641_ONLY)
void hle_Track8(R3K *c) { track8_native(c); }
void F_800641A4_orig(R3K *c);
void hle_Sub641(R3K *c) { tc_check(c, F_800641A4_orig, sub641_native, &tc9); }
void hle_Row641(R3K *c) { row641_native(c); }
#else
void hle_Track8(R3K *c) { tc_check(c, F_80064610_orig, track8_native, &tc8); }
void hle_Sub641(R3K *c) { sub641_native(c); }
void hle_Row641(R3K *c) { row641_native(c); }
#endif
#else
ARM_CODE void hle_Track5(R3K *c) { track5_native(c); }
#ifndef T6_AB
#define T6_AB 1
#endif
volatile int t6_native = T6_AB;
void F_80063A0C_orig(R3K *c);
ARM_CODE void hle_Track6(R3K *c) { if (t6_native) track6_native(c); else F_80063A0C_orig(c); }
#ifndef T7_AB
#define T7_AB 1
#endif
volatile int t7_native = T7_AB;
void F_80065DA4_orig(R3K *c);
ARM_CODE void hle_Track7(R3K *c) { if (t7_native) track7_native(c); else F_80065DA4_orig(c); }
#ifndef T8_AB
#define T8_AB 1
#endif
volatile int t8_native = T8_AB;
void F_80064610_orig(R3K *c);
ARM_CODE void hle_Track8(R3K *c) { if (t8_native) track8_native(c); else F_80064610_orig(c); }
#ifndef S641_AB
#define S641_AB 1
#endif
volatile int s641_native = S641_AB;
void F_800641A4_orig(R3K *c);
ARM_CODE void hle_Sub641(R3K *c) { if (s641_native) sub641_native(c); else F_800641A4_orig(c); }
#ifndef R641_AB
#define R641_AB 1
#endif
volatile int r641_native = R641_AB;
void F_80063E90_orig(R3K *c);
ARM_CODE void hle_Row641(R3K *c) { if (r641_native) row641_native(c); else F_80063E90_orig(c); }
#ifndef R667_AB
#define R667_AB 1
#endif
volatile int r667_native = R667_AB;
void F_80066258_orig(R3K *c);
ARM_CODE void hle_Row667(R3K *c) { if (r667_native) row667_native(c); else F_80066258_orig(c); }
#ifndef S667_AB
#define S667_AB 1
#endif
volatile int s667_native = S667_AB;
void F_8006652C_orig(R3K *c);
ARM_CODE void hle_Sub667(R3K *c) { if (s667_native) sub667_native(c); else F_8006652C_orig(c); }
#ifndef S6AB_AB
#define S6AB_AB 1
#endif
volatile int s6ab_native = S6AB_AB;
void F_8006ABD0_orig(R3K *c); void F_8006A8FC_orig(R3K *c);
ARM_CODE void hle_Sub6AB(R3K *c) { if (s6ab_native) sub6ab_native(c); else F_8006ABD0_orig(c); }
ARM_CODE void hle_Row6A8(R3K *c) { if (s6ab_native) row667_native(c); else F_8006A8FC_orig(c); }
#ifndef S648_AB
#define S648_AB 1
#endif
volatile int s648_native = S648_AB;
void F_80064E8C_orig(R3K *c);
void F_80064B78_orig(R3K *c);
ARM_CODE void hle_Sub648(R3K *c) { if (s648_native) sub648_native(c); else F_80064E8C_orig(c); }
ARM_CODE void hle_Row648(R3K *c) { if (s648_native) row641_native(c); else F_80064B78_orig(c); }
#endif

void F_800659D0_orig(R3K *c);
void hle_Sub659(R3K *c)
{
    uint32_t *r = c->r;
    if (subcut > 0)
        for (int i = 6; i <= 7; i++) { int mn = subcut >= 4 ? 0 : 1, l = (int)r[i] - subcut; r[i] = (uint32_t)(l < mn ? ((int)r[i] < mn ? (int)r[i] : mn) : l); }
    F_800659D0_orig(c);
}
ARM_CODE void hle_Sub(R3K *c) { sub_native(c); }
#ifdef T_ITCM
ARM_CODE void hle_Road(R3K *c) { road_native(c); }
#else
#ifdef M3_ITCM
ARM_CODE void hle_Road(R3K *c) { road_native(c); }
#else
MODEL_HOT void hle_Road(R3K *c) { road_native(c); }
#endif
#endif
ARM_CODE RR_PIN void hle_Segment(R3K *c) { seg_native(c); }
#else

void F_80014464_orig(R3K *c);
void F_8006D9D8_orig(R3K *c);
typedef struct { uint32_t a, n; } Rgn;
#define CHK_MAX 0x40000
static uint8_t chk_s[CHK_MAX], chk_o[CHK_MAX];
static R3K s_c, o_c;
typedef struct { uint32_t calls, bad, skip, rmask, gd, gc, rgn, off, va, vb, ri, ro, rn, bad_d4, rbad, addr, s0, sub; } ChkStat;
static ChkStat chk_model, chk_model2, chk_road, chk_seg, chk_track, chk_track2, chk_track3, chk_track4, chk_track5, chk_tri, chk_tri2, chk_sub;
static void chk_print(const char *name, const ChkStat *s)
{
    if (!s->calls && !s->skip) return;
    printf("%s %lu bad %lu skip %lu r%lX gd%lX gc%lX %lu+%lX %lX/%lX\n", name, s->calls, s->bad, s->skip,
           s->rmask, s->gd, s->gc, s->rgn, s->off, s->va, s->vb);
    if (s == &chk_track || s == &chk_track2 || s == &chk_track3 || s == &chk_track4 || s == &chk_track5) printf(" with subdivision: %lu\n", s->rn);
    if (s->bad) printf(" at %08lX s0 %08lX sub/call %lX\n", s->addr, s->s0, s->sub);
    if (s->rbad) printf(" rbad %lu d4 %lu r%lu %lX/%lX\n", s->rbad, s->bad_d4, s->ri, s->ro, s->rn);
}
void model_check_print(void) {
    {   void panel_line(int y, const char *t); char b[40];
        snprintf(b, sizeof b, "tri2 %lu bad %lu r%lX gd%lX         ", chk_tri2.calls, chk_tri2.bad, chk_tri2.rmask, chk_tri2.gd);
        panel_line(18, b); }
    chk_print("sub", &chk_sub);
    chk_print("trk5", &chk_track5);
    chk_print("road", &chk_road);
    chk_print("mdl", &chk_model);
    printf("mdl cache v %lu/%lu n %lu/%lu\n", mc_vhit, mc_vhit + mc_vmiss, mc_nhit, mc_nhit + mc_nmiss);
    chk_print("trk", &chk_track); chk_print("trk2", &chk_track2); chk_print("mdl2", &chk_model2); chk_print("trk3", &chk_track3); chk_print("tri", &chk_tri); chk_print("tri2", &chk_tri2); chk_print("trk4", &chk_track4); }
static int in_check;
static void check_(R3K *c, void (*orig)(R3K *), void (*nat)(R3K *), const Rgn *r, int nr, ChkStat *st);
static void check(R3K *c, void (*orig)(R3K *), void (*nat)(R3K *), const Rgn *r, int nr, ChkStat *st)
{
    if (in_check) { nat(c); return; }
#ifdef CHECK_SUB_ONLY
    if (st != &chk_sub) { (void)orig; (void)r; (void)nr; nat(c); return; }
#endif
    in_check = 1;
    check_(c, orig, nat, r, nr, st);
    in_check = 0;
}

static void check_(R3K *c, void (*orig)(R3K *), void (*nat)(R3K *), const Rgn *r, int nr, ChkStat *st)
{
    uint8_t *hp[8]; uint32_t tot = 0;
    for (int i = 0; i < nr; i++) {
        uint8_t *p = rr_ptr(r[i].a), *q = rr_ptr(r[i].a + r[i].n - 1);
        hp[i] = p && q && q - p == (int)r[i].n - 1 ? p : NULL;
        if (!hp[i] || (int32_t)r[i].n <= 0) { st->skip++; nat(c); return; }
        tot += r[i].n;
    }
    if (tot > CHK_MAX) { st->skip++; nat(c); return; }
    st->calls++;
    s_c = *c;
    for (int i = 0, o = 0; i < nr; o += r[i].n, i++) memcpy(chk_s + o, hp[i], r[i].n);
    orig(c);
    if (c->jump_to) rr_resolve(c);
    o_c = *c;
    for (int i = 0, o = 0; i < nr; o += r[i].n, i++) memcpy(chk_o + o, hp[i], r[i].n);
    *c = s_c;
    for (int i = 0, o = 0; i < nr; o += r[i].n, i++) memcpy(hp[i], chk_s + o, r[i].n);
    nat(c);
    if (c->jump_to) rr_resolve(c);
    uint32_t rm = 0;
    for (int i = 1; i < 32; i++) if (o_c.r[i] != c->r[i]) rm |= 1u << i;
    st->rmask |= rm;
    if (rm && !st->rbad++) { int i = __builtin_ctz(rm); st->ri = i; st->ro = o_c.r[i]; st->rn = c->r[i]; }
    for (int i = 0; i < 32; i++) {
        if (o_c.gte_d[i] != c->gte_d[i]) st->gd |= 1u << i;
        if (i != 31 && o_c.gte_c[i] != c->gte_c[i]) st->gc |= 1u << i;
    }
    for (int i = 0, o = 0; i < nr; o += r[i].n, i++)
        for (uint32_t k = 0; k < r[i].n; k++)
            if (chk_o[o + k] != hp[i][k]) {
                if (!st->bad++) { st->rgn = i; st->off = k; st->va = chk_o[o + k]; st->vb = hp[i][k]; st->addr = r[i].a + k; st->s0 = s_c.r[16]; st->sub = track_d004 | (st->calls << 1); }
                if (track_d004) st->bad_d4++;
                return;
            }
}
void hle_Model(R3K *c)
{
    uint32_t w = c->r[5], cnt = c->r[6], ot = mr32_i(w + 20);
    Rgn r[] = { { 0x1F800000, 0x400 }, { w, 128 }, { mr32_i(0x1F800000), cnt * 120 + 256 }, { ot - 0x400, 0x1400 } };
    check(c, F_80014464_orig, model_native, r, 4, &chk_model);
}
void hle_Road(R3K *c)
{
    uint32_t s = c->r[6], cnt = mr32_i(s + 8), steps = (int32_t)cnt > 0 ? (cnt + 2) / 3 : 0;
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[4], 256 }, { s, 64 }, { mr32_i(s), steps * 108 + 256 }, { c->r[5], steps * 60 + 64 } };
    check(c, F_8006D9D8_orig, road_native, r, 5, &chk_road);
}
void F_8006CCF0_orig(R3K *c);
void hle_Segment(R3K *c)
{
    uint32_t a2 = c->r[6] - c->r[18], s6 = c->r[22], t0 = c->r[8], a3 = c->r[7];
    int n = 0;
    while (a2 != 0 && n < 4096) { a2 -= c->r[18]; n++; }
    uint32_t lo = s6 < t0 ? s6 : t0, hi = s6 + 12 * n + 16;
    if (a3 + 48 > hi) hi = a3 + 48;
    Rgn r[] = { { 0x1F800000, 0x400 }, { lo - 16, hi - lo + 16 } };
    if (n >= 4096 || hi - lo > 0x20000) { chk_seg.skip++; seg_native(c); return; }
    check(c, F_8006CCF0_orig, seg_native, r, 2, &chk_seg);
}
void F_8006C74C_orig(R3K *c);
void hle_Track(R3K *c)
{
    uint32_t w = c->r[4], ot = mr32_i(w + 4);
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[16], 0x30000 }, { ot, 0x4000 } };
    static uint32_t n_d4;
    track_d004 = 0;
    int was = in_check;
#if defined(CHECK_TRK3_ONLY) || defined(CHECK_TRK4_ONLY) || defined(CHECK_TRK5_ONLY)
    (void)r; (void)F_8006C74C_orig; track_native(c);
#else
    check(c, F_8006C74C_orig, track_native, r, 3, &chk_track);
#endif
    if (!was && track_d004) chk_track.rn = ++n_d4;
}
void F_8006BAFC_orig(R3K *c);
void hle_Track2(R3K *c)
{
    uint32_t w = c->r[4], ot = mr32_i(w + 4);
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[16], 0x30000 }, { ot, 0x4000 } };
    static uint32_t n_sub;
    track_d004 = 0;
    int was = in_check;
#if defined(CHECK_TRK1_ONLY) || defined(CHECK_TRK3_ONLY) || defined(CHECK_TRK4_ONLY) || defined(CHECK_TRK5_ONLY)
    (void)r; (void)F_8006BAFC_orig; track2_native(c);
#else
    check(c, F_8006BAFC_orig, track2_native, r, 3, &chk_track2);
#endif
    if (!was && track_d004) chk_track2.rn = ++n_sub;
}
void F_80014060_orig(R3K *c);
void hle_Model2(R3K *c)
{
    uint32_t w = c->r[5], cnt = c->r[6], ot = mr32_i(w + 20);
    Rgn r[] = { { 0x1F800000, 0x400 }, { w, 128 }, { mr32_i(0x1F800000), cnt * 44 + 256 }, { ot - 0x400, 0x1400 } };
    check(c, F_80014060_orig, model2_native, r, 4, &chk_model2);
}
void F_8006A4D0_orig(R3K *c);
void hle_Track3(R3K *c)
{
    uint32_t w = c->r[4], ot = mr32_i(w + 4);
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[16], 0x30000 }, { ot, 0x4000 } };
    static uint32_t n_sub;
    track_d004 = 0;
    int was = in_check;
#if defined(CHECK_TRK4_ONLY) || defined(CHECK_TRK5_ONLY)
    (void)r; (void)F_8006A4D0_orig; track3_native(c);
#else
    check(c, F_8006A4D0_orig, track3_native, r, 3, &chk_track3);
#endif
    if (!was && track_d004) chk_track3.rn = ++n_sub;
}
void F_80017308_orig(R3K *c);
void hle_Tri(R3K *c)
{
    uint32_t w = c->r[5], cnt = c->r[6], bk = mr32_i(0x1F800004);
    Rgn r[] = { { 0x1F800000, 0x400 }, { w, 64 }, { mr32_i(0x1F800000), ((int32_t)cnt > 0 ? cnt : 1) * 28 + 64 }, { bk + 2808 - 0x400, 0x1400 } };
    check(c, F_80017308_orig, tri_native, r, 4, &chk_tri);
}
void F_80017A88_orig(R3K *c);
void hle_Tri2(R3K *c)
{
    uint32_t w = c->r[5], cnt = c->r[6], bk = mr32_i(0x1F800004);
    Rgn r[] = { { 0x1F800000, 0x400 }, { w, 64 }, { mr32_i(0x1F800000), ((int32_t)cnt > 0 ? cnt : 1) * 40 + 64 }, { bk + 2808 - 0x400, 0x1400 } };
    check(c, F_80017A88_orig, tri2_native, r, 4, &chk_tri2);
}
void F_8006AF94_orig(R3K *c);
void hle_Track4(R3K *c)
{
    uint32_t w = c->r[4], ot = mr32_i(w + 4);
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[16], 0x30000 }, { ot, 0x4000 } };
    static uint32_t n_sub;
    track_d004 = 0;
    int was = in_check;
#ifdef CHECK_TRK5_ONLY
    (void)r; (void)F_8006AF94_orig; track4_native(c);
#else
    check(c, F_8006AF94_orig, track4_native, r, 3, &chk_track4);
#endif
    if (!was && track_d004) chk_track4.rn = ++n_sub;
}
void F_800652EC_orig(R3K *c);
void hle_Track5(R3K *c)
{
    uint32_t w = c->r[4], ot = mr32_i(w + 4);
    Rgn r[] = { { 0x1F800000, 0x400 }, { c->r[16], 0x30000 }, { ot, 0x4000 } };
    static uint32_t n_sub;
    track_d004 = 0;
    int was = in_check;
    check(c, F_800652EC_orig, track5_native, r, 3, &chk_track5);
    if (!was && track_d004) chk_track5.rn = ++n_sub;
}
void F_8006D004_orig(R3K *c);
void hle_Sub(R3K *c)
{
    uint32_t w = c->r[4];
    Rgn r[] = { { 0x1F800000, 0x400 }, { w, 0x400 }, { c->r[16], 0x8000 }, { c->r[2] - 0x200, 0x400 } };
    check(c, F_8006D004_orig, sub_native, r, 4, &chk_sub);
}

#define MC_WEAK(o, n) __attribute__((weak)) void o(R3K *c) { n(c); }
MC_WEAK(F_80014464_orig, model_native) MC_WEAK(F_8006D9D8_orig, road_native) MC_WEAK(F_8006CCF0_orig, seg_native)
MC_WEAK(F_8006C74C_orig, track_native) MC_WEAK(F_8006BAFC_orig, track2_native) MC_WEAK(F_80014060_orig, model2_native)
MC_WEAK(F_8006A4D0_orig, track3_native) MC_WEAK(F_80017308_orig, tri_native) MC_WEAK(F_8006AF94_orig, track4_native)
MC_WEAK(F_8006D004_orig, sub_native)

void hle_Track6(R3K *c) { track6_native(c); }
void hle_Track7(R3K *c) { track7_native(c); }
void hle_Track8(R3K *c) { track8_native(c); }
void hle_Sub641(R3K *c) { sub641_native(c); }
void hle_Row641(R3K *c) { row641_native(c); }
void hle_Sub648(R3K *c) { sub648_native(c); }
void hle_Row648(R3K *c) { row641_native(c); }
void hle_Sub667(R3K *c) { sub667_native(c); }
void hle_Row667(R3K *c) { row667_native(c); }
void hle_Sub6AB(R3K *c) { sub6ab_native(c); }
void hle_Row6A8(R3K *c) { row667_native(c); }
void F_800659D0_orig(R3K *c);
void hle_Sub659(R3K *c) { F_800659D0_orig(c); }
#endif

void F_80066900_orig(R3K *c);
void panel_line(int y, const char *t);
#if defined(TRK_CHECK) && defined(CHECK_O669_ONLY) && !defined(MODEL_CHECK)
void panel_line(int y, const char *t);
void hle_Obj669(R3K *c)
{
    tc_check(c, F_80066900_orig, obj669_native, &tc14);
    if (!((tc14.calls + tc14.skip) & 31)) {
        char b[40];
        snprintf(b, sizeof b, "o669 %lu bad %lu sk%lu r%lX g%lX", tc14.calls, tc14.bad, tc14.skip, tc14.rm, tc14.gd | tc14.gc);
        panel_line(18, b);
    }
}
#else
#ifndef O669_AB
#define O669_AB 1
#endif
volatile int o669_native = O669_AB;
ARM_CODE void hle_Obj669(R3K *c) { if (o669_native) obj669_native(c); else F_80066900_orig(c); }
#endif

void F_8005FBF0_orig(R3K *c);
#if defined(TRK_CHECK) && defined(CHECK_P5FB_ONLY) && !defined(MODEL_CHECK)
void hle_Proj5FB(R3K *c)
{
    tc_check(c, F_8005FBF0_orig, proj5fb_run, &tc15);
    if (!((tc15.calls + tc15.skip) & 31)) {
        char b[40];
        snprintf(b, sizeof b, "p5fb %lu bad %lu sk%lu r%lX g%lX", tc15.calls, tc15.bad, tc15.skip, tc15.rm, tc15.gd | tc15.gc);
        panel_line(18, b);
    }
}
#else
#ifndef P5FB_AB
#define P5FB_AB 1
#endif
volatile int p5fb_native = P5FB_AB;
ARM_CODE void hle_Proj5FB(R3K *c) { if (p5fb_native) proj5fb_run(c); else F_8005FBF0_orig(c); }
#endif

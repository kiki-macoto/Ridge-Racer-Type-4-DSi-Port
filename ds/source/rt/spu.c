#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rr.h"

#ifndef SPU_SFX
#define SPU_SFX 1
#endif

#define SOUND_VOL(n)       ((uint32_t)(n))
#define SOUND_PAN(n)       ((uint32_t)(n) << 16)
#define SOUND_REPEAT       (1u << 27)
#define SOUND_ONE_SHOT     (2u << 27)
#define SOUND_FORMAT_16BIT (1u << 29)
#define SCHANNEL_ENABLE    (1u << 31)

#define NVOICE   24
#define DS_FIRST 2
#define DS_N     14
#define POOL     (2u << 20)
#define NENT     1024

uint32_t hw_sysclk(void);
uint32_t hw_spu_reg(uint32_t off);

typedef struct { uint32_t start, end; int16_t *pcm; uint32_t len, loop; } Ent;

static uint8_t *ram;
static uint8_t *pool; static uint32_t pool_used;
static Ent ent[NENT]; static uint32_t nent;
static uint16_t *key;
static uint32_t xfer;

typedef struct { int ds; const Ent *e; uint32_t pos_fx; uint32_t pitch; uint32_t vl, vr; int on; int rel; int32_t lev; uint32_t adsr2; } Voice;
static Voice vo[NVOICE];
static int ds_owner[DS_N];
static uint32_t ds_age[DS_N], age;
static uint32_t last_t;

static volatile uint32_t blk[80] __attribute__((aligned(32)));
volatile uint32_t spu_stat[10] = { 0x53554653u, 0x31535846u };
static uint32_t st_mask, up_mask;
volatile uint32_t rel_done;
#ifdef SPU_LOG
volatile uint32_t cdv_log[34] = { 0x4C564443u, 0x31474F4Cu };
#define cdv_log (cdv_log + 2)
#endif

static const int8_t F0[5] = { 0, 60, 115, 98, 122 }, F1[5] = { 0, 0, -52, -55, -60 };

static void spu_init(void)
{
    if (ram) return;
    ram = calloc(1, 512 * 1024); pool = malloc(POOL); key = calloc(65536, 2);
    if (!ram || !pool || !key) rr_fatal("spu: no memory");
    for (int i = 0; i < DS_N; i++) ds_owner[i] = -1;
    for (int v = 0; v < NVOICE; v++) vo[v].ds = -1;
    last_t = hw_sysclk();
}

static void drop_all(void)
{
    for (uint32_t i = 0; i < nent; i++) key[ent[i].start >> 3] = 0;
    nent = 0; pool_used = 0;
    for (int v = 0; v < NVOICE; v++) vo[v].e = 0;
}

static void uploaded(uint32_t a, uint32_t n)
{
    for (uint32_t i = 0; i < nent; i++)
        if (ent[i].start < a + n && a < ent[i].end && key[ent[i].start >> 3]) {
            key[ent[i].start >> 3] = 0;
            for (int v = 0; v < NVOICE; v++) if (vo[v].e == &ent[i]) vo[v].e = 0;
        }
}

#define SPU_ARM __attribute__((target("arm"), optimize("O2")))
SPU_ARM static const Ent *decode(uint32_t start)
{
    uint32_t k = start >> 3;
    if (key[k]) return &ent[key[k] - 1];

    uint32_t a = start, n = 0, loop = ~0u, rep = 0;
    for (;;) {
        uint8_t fl = ram[(a + 1) & 0x7FFFF];
        if (fl & 4) loop = n * 28;
        n++;
        if (fl & 1) { rep = fl & 2; break; }
        a = (a + 16) & 0x7FFFF;
        if (n >= 32768) break;
    }
    if (!rep) loop = ~0u; else if (loop == ~0u) loop = 0;
    uint32_t bytes = n * 28 * 2;
    if (nent == NENT || pool_used + bytes > POOL) drop_all();
    if (bytes > POOL) return 0;
    uint32_t t = hw_sysclk();
    int16_t *out = (int16_t *)(pool + pool_used);
    int32_t o = 0, oo = 0;
    a = start;
    for (uint32_t b = 0; b < n; b++, a = (a + 16) & 0x7FFFF) {
        const uint8_t *blkp = ram + a;
        int sh = blkp[0] & 15, f = (blkp[0] >> 4) & 7;
        if (sh > 12) sh = 9;
        if (f > 4) f = 0;
        int k0 = F0[f], k1 = F1[f];
        int16_t *d = out + b * 28;
        for (int j = 0; j < 28; j++) {
            uint32_t by = blkp[2 + (j >> 1)];
            int32_t s = ((int32_t)((j & 1 ? by >> 4 : by) << 28) >> 16 >> sh) + ((o * k0 + oo * k1 + 32) >> 6);
            if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
            oo = o; o = s; d[j] = (int16_t)s;
        }
    }
    DC_FlushRange(out, bytes);
    spu_stat[5] += hw_sysclk() - t;
    Ent *e = &ent[nent++];
    e->start = start; e->end = start + n * 16; e->pcm = out; e->len = n * 28; e->loop = loop;
    key[k] = (uint16_t)nent;
    pool_used += (bytes + 31) & ~31u;
    spu_stat[3] = nent; spu_stat[4] = pool_used;
    return e;
}

static uint32_t vol15(uint32_t v)
{
    if (v & 0x8000) return 0x2000;
    int32_t s = (int32_t)(v << 17) >> 16;
    return (uint32_t)(s < 0 ? -s : s) >> 1;
}

static void ds_params(int v, uint32_t *timer, uint32_t *cr_vol)
{
    uint32_t p = vo[v].pitch;
    if (p < 32) p = 32;
    uint32_t t = 1556384u / p;
    if (t > 0xFFFF) t = 0xFFFF;
    if (t < 64) t = 64;
    *timer = 0x10000 - t;
    uint32_t l = vo[v].vl, r = vo[v].vr, m = l > r ? l : r;
    uint32_t vol = m * 127 / 0x3FFF; if (vol > 127) vol = 127;
    vol = vol * (uint32_t)vo[v].lev >> 15;
    uint32_t pan = l + r ? 64 + (int32_t)(63 * ((int32_t)r - (int32_t)l)) / (int32_t)(l + r) : 64;
    *cr_vol = SOUND_VOL(vol) | SOUND_PAN(pan);
}

static void key_on(int v)
{
    Voice *x = &vo[v];
    uint32_t base = (uint32_t)v * 16;
    uint32_t start = (hw_spu_reg(base + 6) & 0xFFFF) * 8u & 0x7FFF8;
    x->pitch = hw_spu_reg(base + 4) & 0x3FFF;
    x->vl = vol15(hw_spu_reg(base)); x->vr = vol15(hw_spu_reg(base + 2));
    x->e = decode(start);
    x->pos_fx = 0; x->on = x->e != 0; x->rel = 0; x->lev = 32768; x->adsr2 = hw_spu_reg(base + 10);
    spu_stat[2]++;
    if (!x->on) return;
    int d = x->ds;
    if (d < 0 || ds_owner[d] != v) {
        d = -1;
        for (int i = 0; i < DS_N; i++) if (ds_owner[i] < 0) { d = i; break; }
        if (d < 0) for (int i = 0; i < DS_N; i++) if (vo[ds_owner[i]].rel && (d < 0 || ds_age[i] < ds_age[d])) d = i;
        if (d < 0) { d = 0; for (int i = 1; i < DS_N; i++) if (ds_age[i] < ds_age[d]) d = i; }
        if (ds_owner[d] >= 0) { vo[ds_owner[d]].ds = -1; vo[ds_owner[d]].on = 0; }
        ds_owner[d] = v; x->ds = d;
    }
    ds_age[d] = ++age;
    const Ent *e = x->e;
    uint32_t timer, crv; ds_params(v, &timer, &crv);
    int ch = DS_FIRST + d;
    volatile uint32_t *c = &blk[2 + ch * 4];
    c[0] = (uint32_t)e->pcm;
    if (e->loop != ~0u) { c[1] = timer | (e->loop / 2) << 16; c[2] = (e->len - e->loop) / 2; c[3] = SCHANNEL_ENABLE | SOUND_REPEAT | SOUND_FORMAT_16BIT | crv; }
    else { c[1] = timer; c[2] = e->len / 2; c[3] = SCHANNEL_ENABLE | SOUND_ONE_SHOT | SOUND_FORMAT_16BIT | crv; }
    st_mask |= 1u << ch; up_mask &= ~(1u << ch);
}

static void key_off(int v)
{
    Voice *x = &vo[v];
    if (x->on && x->ds >= 0 && !x->rel) { x->rel = 1; x->adsr2 = hw_spu_reg((uint32_t)v * 16 + 10); return; }
    if (x->rel) return;
    x->on = 0;
    if (x->ds < 0) return;
    int ch = DS_FIRST + x->ds;
    ds_owner[x->ds] = -1; x->ds = -1;
    blk[2 + ch * 4 + 3] = 0;
    st_mask &= ~(1u << ch); up_mask |= 1u << ch;
}

void spu_write(uint32_t off, uint32_t v, int size)
{
    if (!SPU_SFX) return;
    spu_init();
    if (size == 4) { spu_write(off, v & 0xFFFF, 2); spu_write(off + 2, v >> 16, 2); return; }
    switch (off) {
    case 0x188: case 0x18A:
        for (int i = 0; i < 16; i++) if (v >> i & 1) { int vv = (off == 0x18A ? 16 : 0) + i; if (vv < NVOICE) key_on(vv); }
        break;
    case 0x18C: case 0x18E:
        for (int i = 0; i < 16; i++) if (v >> i & 1) { int vv = (off == 0x18C ? 0 : 16) + i; if (vv < NVOICE) key_off(vv); }
        break;
#ifdef SPU_LOG
    case 0x1B0: { extern uint32_t hw_frames(void); static uint32_t n; cdv_log[n++ & 31] = (v & 0xFFFF) | hw_frames() << 16; break; }
#endif
    case 0x1B0: case 0x1B2: {
        extern void xa_volume(uint32_t l, uint32_t r);
        xa_volume(hw_spu_reg(0x1B0), hw_spu_reg(0x1B2));
        break;
    }
    case 0x1A6: xfer = (v & 0xFFFF) * 8u; break;
    case 0x1A8:
        ram[xfer & 0x7FFFE] = (uint8_t)v; ram[(xfer + 1) & 0x7FFFF] = (uint8_t)(v >> 8);
        uploaded(xfer & 0x7FFFE, 2); xfer = (xfer + 2) & 0x7FFFF;
        break;
    }
}

void spu_dma(uint32_t madr, uint32_t bcr, uint32_t chcr)
{
    if (!SPU_SFX) return;
    spu_init();
    uint32_t words = (bcr & 0xFFFF) * ((bcr >> 16) ? (bcr >> 16) : 1);
    if (!(chcr & 1)) return;
    madr &= 0x1FFFFC;
    uint32_t a = xfer, n = words * 4;
    for (uint32_t i = 0; i < n; i++) ram[(a + i) & 0x7FFFF] = rr_ram[(madr + i) & 0x1FFFFF];
    uploaded(a, n);
    xfer = (a + n) & 0x7FFFF;
}

uint32_t spu_env(int v)
{
    if (v >= NVOICE || !vo[v].on) return 0;
    return vo[v].rel ? (uint32_t)(vo[v].lev > 0x7FFF ? 0x7FFF : vo[v].lev) : 0x7FFF;
}

static int32_t release(int32_t lev, uint32_t adsr2, uint32_t samples)
{
    uint32_t sh = adsr2 & 0x1F;
    uint64_t d = sh <= 11 ? (uint64_t)samples * (8u << (11 - sh)) : ((uint64_t)samples * 8) >> (sh - 11);
    if (!(adsr2 & 0x20)) return d >= (uint64_t)lev ? 0 : lev - (int32_t)d;

    while (d >= 22713 && lev) { lev >>= 1; d -= 22713; }
    return lev - (int32_t)((int64_t)lev * (int64_t)d / 32768);
}

void spu_frame(void)
{
    if (!SPU_SFX || !ram) return;
    uint32_t now = hw_sysclk(), dt = now - last_t; last_t = now;
    if (dt > 33513982u / 4) dt = 33513982u / 4;
    for (int v = 0; v < NVOICE; v++) {
        Voice *x = &vo[v];
        if (!x->on) continue;
        uint32_t base = (uint32_t)v * 16;
        uint32_t p = hw_spu_reg(base + 4) & 0x3FFF, vl = vol15(hw_spu_reg(base)), vr = vol15(hw_spu_reg(base + 2));

        x->pos_fx += (uint32_t)((uint64_t)dt * 44100u * x->pitch / 33513982u);
        if (x->e && x->e->loop == ~0u && (x->pos_fx >> 12) >= x->e->len) {
            x->on = 0;
            if (x->ds >= 0) { ds_owner[x->ds] = -1; x->ds = -1; }
            continue;
        }
        if (x->ds < 0) continue;
        int relch = 0;
        if (x->rel) {
            x->lev = release(x->lev, x->adsr2, (uint32_t)((uint64_t)dt * 44100u / 33513982u));
            if (x->lev < 64) {
                rel_done++;
                int ch = DS_FIRST + x->ds;
                ds_owner[x->ds] = -1; x->ds = -1; x->on = 0; x->rel = 0;
                blk[2 + ch * 4 + 3] = 0;
                st_mask &= ~(1u << ch); up_mask |= 1u << ch;
                continue;
            }
            relch = 1;
        }
        if (relch || p != x->pitch || vl != x->vl || vr != x->vr) {
            x->pitch = p; x->vl = vl; x->vr = vr;
            int ch = DS_FIRST + x->ds;
            uint32_t timer, crv; ds_params(v, &timer, &crv);
            volatile uint32_t *c = &blk[2 + ch * 4];
            c[1] = (c[1] & 0xFFFF0000u) | timer;
            c[3] = (c[3] & ~(0x7Fu | 0x7Fu << 16)) | crv;
            if (!(st_mask >> ch & 1)) up_mask |= 1u << ch;
        }
    }
    if (st_mask | up_mask) {
        blk[0] = st_mask; blk[1] = up_mask;
        DC_FlushRange((void *)blk, 66 * 4);
        fifoSendAddress(FIFO_USER_03, (void *)blk);
        spu_stat[6] += __builtin_popcount(st_mask);
        st_mask = up_mask = 0;
    }
    spu_stat[3] = rel_done; spu_stat[7] = (uint32_t)blk; spu_stat[8] = (uint32_t)spu_stat; { extern uint8_t *hw_shadow(void); spu_stat[9] = (uint32_t)hw_shadow(); }
}

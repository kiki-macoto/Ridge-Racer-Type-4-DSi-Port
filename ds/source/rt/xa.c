#include <nds.h>
#include <stdio.h>
#include <string.h>
#include "rr.h"

#ifndef XA_MUSIC
#define XA_MUSIC 1
#endif

#define XA_SECT   1008
#define XA_RING   (XA_SECT * 16)
#define XA_AHEAD  (XA_SECT * 8)
#define XA_TIMER  887
#define XA_CYC    (XA_TIMER * 2)
#define XA_BUF    4

uint32_t hw_sysclk(void);

static int8_t ring[2][XA_RING] __attribute__((aligned(32)));
static volatile uint32_t xa_cfg[8] __attribute__((aligned(32)));
static uint8_t rbuf[XA_BUF][2016] __attribute__((aligned(32)));
static FILE *xbin, *xidx;
static int active;
static uint32_t pay, pay_end;
static uint32_t written;

static uint64_t el; static uint32_t el_last;
static uint64_t elapsed(void) { uint32_t n = hw_sysclk(); el += n - el_last; el_last = n; return el; }
static uint32_t rbuf_first = ~0u, rbuf_n, fpos = ~0u;

volatile uint32_t xa_stat[12] = { 0x554D4158u, 0x31434953u };

static const uint8_t *sector(uint32_t n)
{
    if (n - rbuf_first < rbuf_n) return rbuf[n - rbuf_first];
    uint32_t t = hw_sysclk();
    if (fpos != n && fseek(xbin, (long)n * 2016, SEEK_SET)) { fpos = ~0u; return 0; }
    uint32_t want = pay_end - n < XA_BUF ? pay_end - n : XA_BUF;
    size_t got = fread(rbuf, 2016, want, xbin);
    xa_stat[10] += hw_sysclk() - t;
    if (!got) { fpos = ~0u; return 0; }
    rbuf_first = n; rbuf_n = (uint32_t)got; fpos = n + (uint32_t)got;
    return rbuf[0];
}

static void fill(uint32_t upto)
{
    while (written < upto) {
        uint32_t at = written % XA_RING;
        const uint8_t *s = pay < pay_end && xbin ? sector(pay) : 0;
        if (s) { pay++; xa_stat[2]++; memcpy(ring[0] + at, s, XA_SECT); memcpy(ring[1] + at, s + XA_SECT, XA_SECT); }
        else { memset(ring[0] + at, 0, XA_SECT); memset(ring[1] + at, 0, XA_SECT); }
        DC_FlushRange(ring[0] + at, XA_SECT); DC_FlushRange(ring[1] + at, XA_SECT);
        written += XA_SECT;
    }
}

static uint32_t cd_vol = 127;
void xa_volume(uint32_t l, uint32_t r)
{
    l &= 0xFFFF; r &= 0xFFFF;
    if (l & 0x8000) l = 0; if (r & 0x8000) r = 0;
    uint32_t m = l > r ? l : r, v = m * 127 / 0x7FFF;
    if (v > 127) v = 127;
    if (v == cd_vol) return;
    cd_vol = v;
    if (active) fifoSendValue32(FIFO_USER_02, 0x100 | v);
}

void xa_stop(void)
{
    if (!active) return;
    active = 0;
    fifoSendValue32(FIFO_USER_02, 0);
}

void xa_start(uint32_t rel, int file, int ch)
{
    if (!XA_MUSIC) return;
    xa_stop();
    if (file != 1 || ch < 0 || ch > 7) return;
    if (!xbin) { xbin = fopen("nitro:/XA8.BIN", "rb"); xidx = fopen("nitro:/XA.IDX", "rb"); }
    if (!xbin || !xidx) { static int warned; if (!warned++) printf("xa: XA8.BIN / XA.IDX missing\n"); return; }
    uint32_t e[64];
    if (fseek(xidx, (long)rel * 4, SEEK_SET) || fread(e, 4, 64, xidx) == 0) return;
    int k; for (k = 0; k < 64 && (e[k] == 0xFFFFFFFFu || (int)(e[k] >> 24) != ch); k++) { }
    if (k == 64) return;
    pay = e[k] & 0xFFFFFF;
    if (fseek(xidx, (long)(224962 + ch) * 4, SEEK_SET) || fread(&pay_end, 4, 1, xidx) != 1) return;
    written = 0;
    fill(XA_AHEAD);
    xa_cfg[0] = (uint32_t)ring[0]; xa_cfg[1] = (uint32_t)ring[1];
    xa_cfg[2] = XA_RING / 4; xa_cfg[3] = (uint32_t)(0x10000 - XA_TIMER); xa_cfg[4] = cd_vol;
    DC_FlushRange((void *)xa_cfg, sizeof xa_cfg);
    active = 1;
    el = 0; el_last = hw_sysclk();
    fifoSendAddress(FIFO_USER_02, (void *)xa_cfg);
}

void xa_update(void)
{
    if (!active) return;
    uint32_t tu = hw_sysclk();
    uint32_t played = (uint32_t)(elapsed() / XA_CYC);
    if (played > written) { xa_stat[3]++; written = (played + XA_SECT - 1) / XA_SECT * XA_SECT; }
    fill(played + XA_AHEAD);
    xa_stat[8] += hw_sysclk() - tu; xa_stat[9]++; xa_stat[11] = cd_vol;
    xa_stat[4] = written; xa_stat[5] = (uint32_t)ring[0]; xa_stat[6] = (uint32_t)xa_stat; xa_stat[7] = (uint32_t)xa_cfg;
}

static FILE *xdat;
static uint32_t iw_first = ~0u, iw[64], db_first = ~0u, db_n;
static uint8_t dbuf[16][64];
int xa_data(uint32_t rel, uint8_t *dst)
{
    if (!xidx) return 0;
    if (!xdat && !(xdat = fopen("nitro:/XAD.BIN", "rb"))) return 0;
    if (rel - iw_first >= 64) {
        size_t n = fseek(xidx, (long)rel * 4, SEEK_SET) ? 0 : fread(iw, 4, 64, xidx);
        for (size_t k = n; k < 64; k++) iw[k] = ~0u;
        iw_first = rel;
    }
    uint32_t e = iw[rel - iw_first];
    if ((e >> 24) != 0x80) return 0;
    uint32_t d = e & 0xFFFFFF;
    if (d - db_first >= db_n) {
        db_n = fseek(xdat, (long)d * 64, SEEK_SET) ? 0 : (uint32_t)fread(dbuf, 64, 16, xdat);
        db_first = d;
    }
    if (d - db_first >= db_n) return 0;
    memcpy(dst, dbuf[d - db_first], 64);
    return 1;
}

int xa_active(void) { return active; }
uint64_t xa_elapsed(void) { return elapsed(); }

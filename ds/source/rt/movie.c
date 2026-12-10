#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rr.h"

#ifndef MOVIE_PLAY
#define MOVIE_PLAY 1
#endif

#define MOVIE_STATE 0x800AC4ECu
#define MOVIE_LOC   0x800AC4F4u
#define MW 320
#define MH 160
#define BUS_HZ 33513982u

uint32_t cd_str_rel = ~0u;
uint32_t cd_form2_rel(uint32_t loc);
volatile uint32_t movie_dispcnt;

volatile uint32_t movie_stat[12] = { 0x49564F4Du, 0x31314F45u };

void mdec_init(void);
int mdec_frame(const void *data, uint32_t len, int w, int h, uint16_t *dst, int stride);
void xa_update(void);
void xa_start(uint32_t rel, int file, int ch), xa_stop(void);
int xa_active(void);
uint64_t xa_elapsed(void);
uint32_t hw_sysclk(void);

void hle_MovieNoFrame(R3K *c) { c->r[2] = 0; }

static uint64_t own_el; static uint32_t own_last;
static uint64_t own_clock(void) { uint32_t n = hw_sysclk(); own_el += n - own_last; own_last = n; return own_el; }

static int play(void)
{
    uint32_t rel = cd_form2_rel(MOVIE_LOC);
    if (rel == ~0u) rel = cd_str_rel;
    FILE *ix = fopen("nitro:/zmovie/MOVIE.IDX", "rb");
    movie_stat[9] = rel;
    if (!ix) { printf("movie: MOVIE.IDX missing\n(tools/movie_extract.ps1)\n"); return movie_stat[8] = 4; }
    uint32_t hd[2], mv[4] = { 0 }; int found = 0;
    if (fread(hd, 4, 2, ix) != 2 || hd[0] != 0x31564F4Du) { fclose(ix); return movie_stat[8] = 5; }
    for (uint32_t i = 0; i < hd[1]; i++) {
        uint32_t m[4];
        if (fread(m, 4, 4, ix) != 4) break;
        if (rel >= m[0] && rel < m[1]) { memcpy(mv, m, sizeof mv); found = 1; movie_stat[2] = i; }
    }
    if (!found) { fclose(ix); printf("movie: none at %lu\n", (unsigned long)rel); return movie_stat[8] = 6; }
    uint32_t nfr = mv[3], f0 = (rel - mv[0]) * 7 / 8 / 5;
    uint32_t *rec = malloc(nfr * 8);
    FILE *bin = fopen("nitro:/zmovie/MOVIE.BIN", "rb");

    uint32_t *buf = malloc(16 * 2016);
    uint16_t *save = malloc(3 * 0x20000);
    int ret = 3;
    if (!rec || !bin || !buf || !save
        || fseek(ix, (long)(8 + hd[1] * 16 + mv[2] * 8), SEEK_SET) || fread(rec, 8, nfr, ix) != nfr) {
        printf("movie: no memory / data\n");
        goto out;
    }
    mdec_init();
    printf("movie %lu: %lu frames\n", (unsigned long)movie_stat[2], (unsigned long)nfr);

    int ime = REG_IME; REG_IME = 1;
    swiWaitForVBlank(); swiWaitForVBlank();
    volatile uint8_t *bcr[3] = { &VRAM_A_CR, &VRAM_B_CR, &VRAM_C_CR };
    uint8_t crs[3];
    uint32_t dsave = REG_DISPCNT;
    uint16_t *page[3];
    for (int i = 0; i < 3; i++) {
        crs[i] = *bcr[i]; *bcr[i] = VRAM_ENABLE | 0;
        page[i] = (uint16_t *)(0x06800000 + i * 0x20000);
        memcpy(save + i * 0x10000, page[i], 0x20000); memset(page[i], 0, 0x20000);
    }
    movie_dispcnt = 0x00020000;
    while (movie_dispcnt) { }

    xa_start(rel, 1, 1);
#if !defined(BOT_COL) || BOT_COL
    { extern volatile uint16_t gpu_bot_target; gpu_bot_target = 0; }
#endif
    int disp = 0, req = -1, shown = -1, keys0 = ~REG_KEYINPUT & (KEY_A | KEY_START);
    own_el = 0; own_last = hw_sysclk();
    for (;;) {
        uint64_t el = xa_active() ? xa_elapsed() : own_clock();
        uint32_t want = f0 + (uint32_t)(el * 30 / BUS_HZ);
        if (want >= nfr) { ret = 1; break; }
        int k = ~REG_KEYINPUT & (KEY_A | KEY_START);
        if (k & ~keys0) { ret = 2; break; }
        keys0 = k;
        xa_update();
        if ((int)want <= shown) { swiWaitForVBlank(); continue; }
        if (shown >= 0) movie_stat[4] += want - shown - 1;
        uint32_t len = rec[want * 2 + 1];
        if (len > 16 * 2016 || fseek(bin, (long)rec[want * 2], SEEK_SET) || fread(buf, 1, len, bin) != len) { ret = 3; break; }
        uint32_t t = hw_sysclk();
        if (req >= 0 && !movie_dispcnt) { disp = req; req = -1; }
        int back = 0; while (back == disp || back == req) back++;
        int mbs = mdec_frame(buf, len, MW, MH, page[back] + 32 * 256, 256);
        if (mbs != MW * MH / 256) movie_stat[5]++;
        {
            int e = REG_IME; REG_IME = 0;
            if (req >= 0 && !movie_dispcnt) disp = req;
            movie_dispcnt = 0x00020000u | (uint32_t)back << 18; req = back;
            REG_IME = e;
        }
        shown = (int)want;
        movie_stat[3]++;
        { extern volatile uint32_t mdec_t[2]; movie_stat[10] = mdec_t[0] / 33; movie_stat[11] = mdec_t[1] / 33; mdec_t[0] = mdec_t[1] = 0; }
        uint32_t us = (hw_sysclk() - t) / 33;
        movie_stat[6] = us; if (us > movie_stat[7]) movie_stat[7] = us;
    }
    while (movie_dispcnt) { }
    xa_stop();

    swiWaitForVBlank();
    REG_DISPCNT = dsave;
    for (int i = 0; i < 3; i++) { memcpy(page[i], save + i * 0x10000, 0x20000); *bcr[i] = crs[i]; }
    REG_IME = ime;
out:
    movie_stat[8] = (uint32_t)ret;
    free(save); free(buf); free(rec);
    if (bin) fclose(bin);
    fclose(ix);
    return ret;
}

void hle_MovieSkip(R3K *c)
{
    if (MOVIE_PLAY) {
        int r = play();
        printf("movie: %s\n", r == 1 ? "end" : r == 2 ? "skipped (key)" : "not played");
    } else {
        static int told;
        if (!told++) printf("movie: skipped\n");
    }
    cd_str_rel = ~0u;
    MW32(MOVIE_STATE, 2);
    c->r[2] = 0;
}

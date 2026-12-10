#ifdef NCHECK
#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rr.h"

void panel_line(int y, const char *t);
static uint8_t *s_ram, *o_ram;
static uint8_t s_scr[0x400], o_scr[0x400];
static R3K s_c, o_c;
static int in_chk;
int nc_busy;
static uint32_t nc_calls, nc_bad, nc_fn, nc_what, nc_off, nc_nbad, nc_va, nc_vb, nc_nw, nc_sp;
static uint32_t nc_badfn[4];
#define NC_H 128
static uint32_t nc_a[NC_H], nc_n[NC_H];

static void nc_show(void)
{
    char b[40];
    snprintf(b, sizeof b, "nc %lu bad %lu %lX w%lX o%lX", (unsigned long)nc_calls, (unsigned long)nc_bad,
             (unsigned long)(nc_fn & 0xFFFFF), (unsigned long)nc_what, (unsigned long)nc_off);
    panel_line(18, b);
    if (nc_nbad) {
        snprintf(b, sizeof b, "bad: %05lX %05lX %05lX %05lX", (unsigned long)(nc_badfn[0] & 0xFFFFF), (unsigned long)(nc_badfn[1] & 0xFFFFF),
                 (unsigned long)(nc_badfn[2] & 0xFFFFF), (unsigned long)(nc_badfn[3] & 0xFFFFF));
        panel_line(17, b);
        snprintf(b, sizeof b, "%lX/%lX n%lu sp%lX", (unsigned long)nc_va, (unsigned long)nc_vb, (unsigned long)nc_nw, (unsigned long)nc_sp);
        panel_line(16, b);
    }
}

void rr_ncheck(R3K *c, rr_fn ref, rr_fn nat, uint32_t addr)
{
#ifdef NC_SELF
    nat = ref;
#endif
    if (in_chk) { nat(c); return; }
    static const uint32_t never[] = { 0x8001EB04u, 0x80086E00u };
    for (unsigned i = 0; i < sizeof never / sizeof never[0]; i++) if (addr == never[i]) { nat(c); return; }
    unsigned h = (addr >> 2) % NC_H;
    while (nc_a[h] && nc_a[h] != addr) h = (h + 1) % NC_H;
    nc_a[h] = addr;
    uint32_t n = ++nc_n[h];
    if (n > 16 && (n & 255)) { nat(c); return; }
    if (!s_ram) {
        s_ram = malloc(0x200000); o_ram = malloc(0x200000);
        if (!s_ram || !o_ram) { panel_line(18, "nc: no memory for the copies   "); s_ram = o_ram = NULL; nat(c); return; }
        panel_line(18, "nc: started                    ");
    }
    in_chk = 1;
    if (!nc_bad) { char b[40]; snprintf(b, sizeof b, "nc in %05lX #%lu       ", (unsigned long)(addr & 0xFFFFF), (unsigned long)nc_calls); panel_line(18, b); }
    int ime = REG_IME; REG_IME = 0; nc_busy = 1;
    s_c = *c; memcpy(s_ram, rr_ram, 0x200000); memcpy(s_scr, rr_scratch, 0x400);
    ref(c);
    o_c = *c; memcpy(o_ram, rr_ram, 0x200000); memcpy(o_scr, rr_scratch, 0x400);
    *c = s_c; memcpy(rr_ram, s_ram, 0x200000); memcpy(rr_scratch, s_scr, 0x400);
    nat(c);
    REG_IME = ime; nc_busy = 0;
    nc_calls++;
    uint32_t what = 0, off = 0, va = 0, vb = 0, nw = 0;
    for (int i = 1; i < 32; i++) if (o_c.r[i] != c->r[i]) { if (!what) off = (uint32_t)i; what |= 1; }
    if (o_c.hi != c->hi || o_c.lo != c->lo) { if (!what) off = 32; what |= 1; }
    if (memcmp(o_c.gte_d, c->gte_d, sizeof o_c.gte_d) || memcmp(o_c.gte_c, c->gte_c, sizeof o_c.gte_c)) what |= 2;
    if (memcmp(o_ram, rr_ram, 0x200000)) {
        if (!(what & 1)) for (uint32_t j = 0; j < 0x200000; j += 4) if (*(uint32_t *)(o_ram + j) != *(uint32_t *)(rr_ram + j)) { if (!off) { off = 0x80000000u + j; va = *(uint32_t *)(o_ram + j); vb = *(uint32_t *)(rr_ram + j); } nw++; }
        what |= 4;
    }
    if (memcmp(o_scr, rr_scratch, 0x400)) what |= 8;
    if (o_c.jump_to != c->jump_to || o_c.ret_to != c->ret_to) what |= 16;
    if (what) {
        if (!nc_bad) { nc_fn = addr; nc_what = what; nc_off = off; nc_va = va; nc_vb = vb; nc_nw = nw; nc_sp = s_c.r[29]; }
        nc_bad++;
        int seen = 0;
        for (uint32_t i = 0; i < nc_nbad && i < 4; i++) if (nc_badfn[i] == addr) seen = 1;
        if (!seen && nc_nbad < 4) nc_badfn[nc_nbad++] = addr;
    }
    in_chk = 0;
    if (!(nc_calls & 63) || (what && nc_bad == 1)) nc_show();
}
#endif

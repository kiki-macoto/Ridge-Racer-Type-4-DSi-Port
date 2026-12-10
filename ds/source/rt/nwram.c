#include <nds.h>
#include <nds/nwram.h>
#include <string.h>
#include <stdio.h>
#include "rr.h"

#ifdef RR_NWRAM
extern char __nwram_lma[], __nwram_start[], __nwram_end[];
#define NW_BASE 0x03100000u
static uint32_t nw_sum(const uint32_t *p, uint32_t n);
static uint32_t nw_sum0, nw_lsum0, nw_mbk0[5];
static void nw_mbk_read(uint32_t *m)
{
    static const uint16_t o[5] = { 0x40, 0x44, 0x48, 0x54, 0x58 };
    for (int i = 0; i < 5; i++) m[i] = *(volatile uint32_t *)(0x04004000u + o[i]);
}

ARM_CODE __attribute__((noinline)) static void mpu_region3_cacheable(void)
{
    uint32_t v;
#ifdef NW_DCACHE
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v)); v |= 1u << 3;
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" : : "r"(v));
#endif
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(v)); v |= 1u << 3;
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 1" : : "r"(v));
}

ARM_CODE __attribute__((noinline, section(".nwram.text"))) uint32_t rr_nw_probe(uint32_t x) { return x + 1; }
__attribute__((noinline, section(".nwram.text"), target("thumb"))) uint32_t rr_nw_probe_t(uint32_t x) { return x + 2; }
ARM_CODE __attribute__((noinline)) static void nw_cp15(uint32_t *o)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 2" : "=r"(v)); o[0] = v;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 3" : "=r"(v)); o[1] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c3, 0" : "=r"(v)); o[2] = v;
}
static void nw_step(const char *s)
{
    printf("nw: %s\n", s);
    for (int i = 0; i < 20; i++) swiWaitForVBlank();
}

static void nw_exc(void)
{
    char b[48];
    consoleSetCursor(NULL, 0, 16);
    snprintf(b, sizeof b, "EXC pc %08lX lr %08lX\n", (unsigned long)exceptionRegisters[15], (unsigned long)exceptionRegisters[14]); consolePrintString(b);
    snprintf(b, sizeof b, "sp %08lX cpsr %08lX\n", (unsigned long)exceptionRegisters[13], (unsigned long)exceptionRegisters[16]); consolePrintString(b);
    for (int i = 0; i < 4; i++) { snprintf(b, sizeof b, "r%d %08lX ", i, (unsigned long)exceptionRegisters[i]); consolePrintString(b); }
    for (;;) swiWaitForVBlank();
}
void rr_nwram_init(void)
{
    setExceptionHandler(nw_exc);
    uint32_t size = (uint32_t)(__nwram_end - __nwram_start);
    { uint32_t o[3]; nw_cp15(o);
      printf("nw: SCFG_EXT %08lX MBK1 %08lX\nnw: MBK3 %08lX MBK7 %08lX\nnw: dp %08lX ip %08lX r3 %08lX\n",
             (unsigned long)REG_SCFG_EXT, (unsigned long)REG_MBK1, (unsigned long)REG_MBK3, (unsigned long)REG_MBK7,
             (unsigned long)o[0], (unsigned long)o[1], (unsigned long)o[2]);
      for (int i = 0; i < 120; i++) swiWaitForVBlank(); }
    if (!(REG_SCFG_EXT & (1u << 25))) rr_fatal("nwram: MBK not writable from ARM9\n(SCFG_EXT %08lX): loader locked it", (unsigned long)REG_SCFG_EXT);
    nw_step("map slots");
    if ((uint32_t)__nwram_start != NW_BASE) rr_fatal("nwram: linked at %08lX", (unsigned long)(uint32_t)__nwram_start);
    if (size > 0x80000) rr_fatal("nwram: code %lu bytes > 512 KB", (unsigned long)size);
    {
        volatile uint8_t *slot = (volatile uint8_t *)0x04004044;
        int ok = 0;
        for (int t = 0; t < 120 && !ok; t++) {
            ok = 1;
            for (int i = 0; i < 8; i++) if (slot[i] != (uint8_t)(0x80 | i << 2)) ok = 0;
            if (!ok) swiWaitForVBlank();
        }
        printf("nw: B slots %08lX %08lX %s\n", (unsigned long)REG_MBK2, (unsigned long)REG_MBK3, ok ? "ok" : "NOT SET");
        if (!ok) rr_fatal("nwram: WRAM B slots not given\nto the ARM9 (MBK2 %08lX MBK3 %08lX)", (unsigned long)REG_MBK2, (unsigned long)REG_MBK3);
    }
    nw_step("set window");
    nwramSetBlockMapping(NWRAM_BLOCK_B, NW_BASE, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
    if (size > 0x40000) {
        volatile uint8_t *sc = (volatile uint8_t *)0x0400404C;
        for (int i = 0; i < 8; i++) if (sc[i] != (uint8_t)(0x80 | i << 2)) rr_fatal("nwram: WRAM C slots not given\nto the ARM9 (slot %d %02X)", i, sc[i]);
        nwramSetBlockMapping(NWRAM_BLOCK_C, NW_BASE + 0x40000, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
        volatile uint32_t *tc = (volatile uint32_t *)(NW_BASE + 0x7FFFC);
        *tc = 0x5A17C0DEu;
        if (*tc != 0x5A17C0DEu) rr_fatal("nwram: block C not at %08lX", (unsigned long)(NW_BASE + 0x40000));
        printf("nw: block C at %08lX\n", (unsigned long)(NW_BASE + 0x40000));
    }
    printf("nw: MBK3 %08lX MBK7 %08lX\n", (unsigned long)REG_MBK3, (unsigned long)REG_MBK7);
    nw_step("test write");
    volatile uint32_t *t = (volatile uint32_t *)(NW_BASE + 0x3FFFC);
    *t = 0x5A17C0DEu;
    nw_step("copy");
    if (*t != 0x5A17C0DEu) rr_fatal("nwram: block B not at %08lX", (unsigned long)NW_BASE);
    {
        uint32_t nz = 0;
        for (uint32_t i = 0; i < size / 4; i++) if (((const uint32_t *)__nwram_lma)[i]) nz++;
        printf("nw: image %08lX %lu/%lu words nonzero\n", (unsigned long)(uint32_t)__nwram_lma, (unsigned long)nz, (unsigned long)(size / 4));
        if (nz < size / 16) rr_fatal("nwram: load image at %08lX\nis empty (%lu nonzero words)", (unsigned long)(uint32_t)__nwram_lma, (unsigned long)nz);
    }
    memcpy((void *)NW_BASE, __nwram_lma, size);
    if (memcmp((void *)NW_BASE, __nwram_lma, size)) rr_fatal("nwram: copy check failed");
    nw_step("flush");
    DC_FlushAll();
#ifndef NW_NOCACHE
    nw_step("icache on");
    mpu_region3_cacheable();
#endif
    nw_step("ic invalidate");
    IC_InvalidateAll();
    printf("NWRAM: %lu bytes of code at %08lX\n", (unsigned long)size, (unsigned long)NW_BASE);
    {

        extern uint32_t rr_nw_probe(uint32_t);
        extern uint32_t nt_safe_call(uint32_t addr, uint32_t arg, uint32_t *pc, uint32_t *psr);
        uint32_t pc, psr, r;
        uint32_t win = size > 0x40000 ? 0x80000 : 0x40000, tiny = NW_BASE + win - 0x100;
        if (size <= win - 0x100) {
            ((volatile uint32_t *)tiny)[0] = 0xE2800001u;
            ((volatile uint32_t *)tiny)[1] = 0xE12FFF1Eu;
            DC_FlushAll(); IC_InvalidateAll();
            r = nt_safe_call(tiny, 41, &pc, &psr);
            printf("nw: tiny %08lX -> %lu pc %08lX\n", (unsigned long)tiny, (unsigned long)r, (unsigned long)pc);
        }
        uint32_t pa = (uint32_t)rr_nw_probe;
        printf("nw: probe %08lX: %08lX %08lX\n", (unsigned long)pa,
               (unsigned long)((uint32_t *)(pa & ~1u))[0], (unsigned long)((uint32_t *)(pa & ~1u))[1]);
        r = nt_safe_call(pa, 41, &pc, &psr);
        printf("nw: probe direct -> %lu pc %08lX psr %02lX\n", (unsigned long)r, (unsigned long)pc, (unsigned long)(psr & 0xFF));
        nw_step("probe call");
        if (r != 42) rr_fatal("nwram: probe at %08lX failed\n(pc %08lX psr %08lX)", (unsigned long)pa, (unsigned long)pc, (unsigned long)psr);
        printf("NWRAM probe -> %lu\n", (unsigned long)rr_nw_probe(41)); }
    nw_sum0 = nw_sum((const uint32_t *)NW_BASE, size);
    nw_lsum0 = nw_sum((const uint32_t *)__nwram_lma, size);
    nw_mbk_read(nw_mbk0);
    defaultExceptionHandler();
}

static uint32_t nw_sum(const uint32_t *p, uint32_t n)
{
    uint32_t s = 0;
    for (uint32_t i = 0; i < n / 4; i++) s = (s << 1 | s >> 31) ^ p[i];
    return s;
}
void rr_nw_check(const char *tag)
{
    extern uint32_t nt_safe_call(uint32_t addr, uint32_t arg, uint32_t *pc, uint32_t *psr);
    uint32_t size = (uint32_t)(__nwram_end - __nwram_start);
    uint32_t m[5]; nw_mbk_read(m);
    uint32_t s = nw_sum((const uint32_t *)NW_BASE, size);
    uint32_t pc, psr, r = nt_safe_call((uint32_t)rr_nw_probe, 41, &pc, &psr);
    int mch = 0;
    for (int i = 0; i < 5; i++) if (m[i] != nw_mbk0[i]) mch |= 1 << i;
    printf("nwc %-6s %s mbk%02X clk%04X %s\n", tag, s == nw_sum0 ? "img" : "IMG!", mch,
           (unsigned)REG_SCFG_CLK, r == 42 ? "run" : "FAIL");
    {

        extern uint32_t rr_nw_probe_t(uint32_t);
        extern void rr_call(R3K *, uint32_t);
        const volatile uint32_t *w = (const volatile uint32_t *)NW_BASE, *l = (const uint32_t *)__nwram_lma;
        uint32_t nd = 0, first = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < size / 4; i++) if (w[i] != l[i]) { if (!nd) first = i * 4; nd++; }
        uint32_t ca = (uint32_t)rr_call & ~1u, pa = (uint32_t)rr_nw_probe & ~1u;
        uint32_t tp = 0, tpsr = 0, rt = 42;
#ifdef NW_THUMB
        rt = nt_safe_call((uint32_t)rr_nw_probe_t, 40, &tp, &tpsr);
#endif
        printf(" lma diff %lu @%05lX thumb %s\n pr %08lX call %08lX %08lX\n", nd, first,
               rt == 42 ? "run" : "FAIL", *(volatile uint32_t *)pa, *(volatile uint32_t *)ca, *(volatile uint32_t *)(ca + 4));
        if (rt != 42) printf(" thumb pc %08lX psr %02lX\n", tp, tpsr & 0xFF);
        if (nd) {
            memcpy((void *)NW_BASE, __nwram_lma, size); DC_FlushAll(); IC_InvalidateAll();
            nd = 0; for (uint32_t i = 0; i < size / 4; i++) if (w[i] != l[i]) nd++;
            printf(" recopied: diff %lu\n", nd);
            for (int i = 0; i < 180; i++) swiWaitForVBlank();
        }
        if (!strcmp(tag, "start")) {
            printf("(start in 4 s)\n");
            for (int i = 0; i < 240; i++) swiWaitForVBlank();
        }
    }
    if (r == 42 && s == nw_sum0 && !mch) return;
    printf(" MBK1 %08lX>%08lX\n MBK2 %08lX>%08lX\n MBK3 %08lX>%08lX\n MBK6 %08lX>%08lX\n MBK7 %08lX>%08lX\n",
           nw_mbk0[0], m[0], nw_mbk0[1], m[1], nw_mbk0[2], m[2], nw_mbk0[3], m[3], nw_mbk0[4], m[4]);
    printf(" probe pc %08lX psr %02lX word %08lX\n", pc, psr & 0xFF, *(volatile uint32_t *)((uint32_t)rr_nw_probe & ~1u));
    if (r == 42 && s == nw_sum0) return;
    IC_InvalidateAll();
    r = nt_safe_call((uint32_t)rr_nw_probe, 41, &pc, &psr);
    printf(" fix1 icache: %s\n", r == 42 ? "run" : "FAIL");
    if (r != 42) {
        volatile uint8_t *slot = (volatile uint8_t *)0x04004044;
        printf(" slots %02X %02X .. %02X\n", slot[0], slot[1], slot[7]);
        nwramSetBlockMapping(NWRAM_BLOCK_B, NW_BASE, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
        IC_InvalidateAll();
        s = nw_sum((const uint32_t *)NW_BASE, size);
        r = nt_safe_call((uint32_t)rr_nw_probe, 41, &pc, &psr);
        printf(" fix2 window: img %s %s\n", s == nw_sum0 ? "ok" : "BAD", r == 42 ? "run" : "FAIL");
    }
    if (s != nw_sum0) {
        uint32_t ls = nw_sum((const uint32_t *)__nwram_lma, size);
        printf(" load image %s\n", ls == nw_lsum0 ? "intact" : "CHANGED");
        if (ls == nw_lsum0) {
            memcpy((void *)NW_BASE, __nwram_lma, size);
            DC_FlushAll(); IC_InvalidateAll();
            s = nw_sum((const uint32_t *)NW_BASE, size);
            r = nt_safe_call((uint32_t)rr_nw_probe, 41, &pc, &psr);
            printf(" fix3 copy: img %s %s\n", s == nw_sum0 ? "ok" : "BAD", r == 42 ? "run" : "FAIL");
        }
    }
    nw_mbk_read(nw_mbk0);
    if (r == 42 && s == nw_sum0) { printf(" repaired, going on\n"); for (int i = 0; i < 240; i++) swiWaitForVBlank(); return; }
    printf("NWRAM lost at '%s'. press A\n", tag);
    for (;;) { swiWaitForVBlank(); scanKeys(); if (keysDown() & KEY_A) break; }
    rr_fatal("NWRAM lost at %s", tag);
}
#else
void rr_nwram_init(void) { }
void rr_nw_check(const char *tag) { (void)tag; }
#endif

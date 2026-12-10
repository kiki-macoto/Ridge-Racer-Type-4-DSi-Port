#include <nds.h>
#include <nds/nwram.h>
#include <setjmp.h>
#include <string.h>
#include <stdio.h>

#if defined(NW_TEST) || defined(RR_NWRAM)
static jmp_buf nt_jb;
volatile uint32_t nt_fault_lr, nt_fault_cpsr, nt_ctl;
__attribute__((used, noinline)) void nt_recover(void) { longjmp(nt_jb, 1); }

__attribute__((naked, target("arm"), noinline)) static void nt_stub(void)
{
    __asm__ volatile(
        "ldr r2, =0x02FFFD90\n"
        "ldr r1, [r2, #8]\n"
        "ldr r0, =nt_fault_lr\n"
        "str r1, [r0]\n"
        "ldr r1, [r2]\n"
        "ldr r0, =nt_fault_cpsr\n"
        "str r1, [r0]\n"
        "ldr r0, =nt_ctl\n"
        "ldr r0, [r0]\n"
        "mcr p15, 0, r0, c1, c0, 0\n"
        "mrs r0, cpsr\n"
        "bic r0, r0, #0x3F\n"
        "orr r0, r0, #0xDF\n"
        "msr cpsr_c, r0\n"
        "ldr r0, =nt_recover\n"
        "bx r0\n"
        ".ltorg\n");
}
ARM_CODE __attribute__((noinline)) static uint32_t nt_cp15ctl(void) { uint32_t v; __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v)); return v; }
ARM_CODE __attribute__((noinline)) static void nt_r3_icache(int on)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(v));
    v = on ? v | 1u << 3 : v & ~(1u << 3);
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 1" : : "r"(v));
}
ARM_CODE __attribute__((noinline)) static void nt_irq_on(void)
{
    uint32_t v;
    __asm__ volatile("mrs %0, cpsr" : "=r"(v)); v &= ~0xC0u;
    __asm__ volatile("msr cpsr_c, %0" : : "r"(v));
}
static const uint32_t nt_arm[2] = { 0xE3A0005Au, 0xE12FFF1Eu };
static const uint16_t nt_thumb[2] = { 0x205Au, 0x4770u };
static uint32_t nt_ram[8] __attribute__((aligned(32)));

static uint32_t nt_try(void *p, int thumb, const char *name)
{
    if (thumb) memcpy(p, nt_thumb, sizeof nt_thumb); else memcpy(p, nt_arm, sizeof nt_arm);
    DC_FlushAll(); IC_InvalidateAll();
    int ok_copy = thumb ? memcmp(p, nt_thumb, sizeof nt_thumb) == 0 : memcmp(p, nt_arm, sizeof nt_arm) == 0;
    uint32_t r;
    nt_fault_lr = 0;
    if (setjmp(nt_jb) == 0) {
        uint32_t (*fn)(void) = (uint32_t (*)(void))((uint32_t)p | (thumb ? 1u : 0u));
        r = fn();
    } else {
        nt_irq_on();
        r = 0xEEEE0000u;
    }
    printf("%-8s %08lX %s %s", name, (unsigned long)(uint32_t)p, ok_copy ? "ok" : "BAD", r == 0x5A ? "RUNS\n" : "FAILS\n");
    if (r != 0x5A) printf("  ret %08lX pc %08lX psr %02lX\n", (unsigned long)r, (unsigned long)nt_fault_lr, (unsigned long)(nt_fault_cpsr & 0xFF));
    return r;
}

uint32_t nt_safe_call(uint32_t addr, uint32_t arg, uint32_t *pc, uint32_t *psr)
{
    uint32_t r;
    nt_ctl = nt_cp15ctl();
    uint32_t old = *(volatile uint32_t *)0x02FFFD9C;
    *(volatile uint32_t *)0x02FFFD9C = (uint32_t)nt_stub;
    nt_fault_lr = 0; nt_fault_cpsr = 0;
    if (setjmp(nt_jb) == 0) r = ((uint32_t (*)(uint32_t))addr)(arg);
    else { nt_irq_on(); r = 0xEEEE0000u; }
    *(volatile uint32_t *)0x02FFFD9C = old;
    *pc = nt_fault_lr; *psr = nt_fault_cpsr;
    return r;
}
#ifdef NW_TEST
void rr_nw_test(void)
{
    if (!isDSiMode()) { printf("nwtest: not in DSi mode\n"); return; }
    printf("NWRAM test  SCFG_EXT %08lX\nCLK %04X A9ROM %02X MBK9 %08lX\n", (unsigned long)REG_SCFG_EXT,
           (unsigned)*(volatile uint16_t *)0x04004004, (unsigned)*(volatile uint8_t *)0x04004000, (unsigned long)REG_MBK9);
    {
        volatile uint8_t *sb = (volatile uint8_t *)0x04004044, *sc = (volatile uint8_t *)0x0400404C;
        for (int t = 0; t < 120; t++) { if (sb[7] == (0x80 | 7 << 2) && sc[7] == (0x80 | 7 << 2)) break; swiWaitForVBlank(); }
    }
    printf("MBK2 %08lX 3 %08lX\nMBK4 %08lX 5 %08lX\n", (unsigned long)REG_MBK2, (unsigned long)REG_MBK3, (unsigned long)REG_MBK4, (unsigned long)REG_MBK5);
    nwramSetBlockMapping(NWRAM_BLOCK_B, 0x03100000, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
    nwramSetBlockMapping(NWRAM_BLOCK_C, 0x03200000, 0x40000, NWRAM_BLOCK_IMAGE_SIZE_256K);
    printf("MBK6 %08lX 7 %08lX 8 %08lX\n", (unsigned long)REG_MBK6, (unsigned long)REG_MBK7, (unsigned long)REG_MBK8);
    {   volatile uint32_t *b = (volatile uint32_t *)0x0313FFF0, *c = (volatile uint32_t *)0x0323FFF0;
        *b = 0x11223344u; *c = 0x55667788u;
        printf("data B %s C %s\n", *b == 0x11223344u ? "ok" : "BAD", *c == 0x55667788u ? "ok" : "BAD"); }
    nt_ctl = nt_cp15ctl();
    *(volatile uint32_t *)0x02FFFD9C = (uint32_t)nt_stub;
    nt_try(nt_ram, 0, "RAM arm");
    nt_try(nt_ram + 4, 1, "RAM thm");
    {
        uint32_t r;
        nt_fault_lr = 0;
        if (setjmp(nt_jb) == 0) { r = ((uint32_t (*)(void))0x0A000000u)(); } else { nt_irq_on(); r = 0xEEEE0000u; }
        printf("abort catch %s lr %08lX\n", r == 0xEEEE0000u ? "ok" : "??", (unsigned long)nt_fault_lr);
    }
#ifdef NT_EMU
    *(volatile uint32_t *)0x02FFFD9C = 0;
    printf("press A\n");
    for (;;) { swiWaitForVBlank(); scanKeys(); if (keysDown() & KEY_A) break; }
    return;
#endif
    nt_try((void *)0x03100100, 0, "B arm");
    nt_try((void *)0x03100200, 1, "B thumb");
    nt_r3_icache(1);
    nt_try((void *)0x03100300, 0, "B arm ic");
    nt_r3_icache(0);
    nt_try((void *)0x03200100, 0, "C arm");
    nt_try((void *)0x03200200, 1, "C thumb");
    *(volatile uint32_t *)0x02FFFD9C = 0;
    printf("press A\n");
    for (;;) { swiWaitForVBlank(); scanKeys(); if (keysDown() & KEY_A) break; }
}
#else
void rr_nw_test(void) { }
#endif
#else
void rr_nw_test(void) { }
#endif

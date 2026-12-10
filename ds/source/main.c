#include <nds.h>
#include <filesystem.h>
#include <stdio.h>
#include <string.h>
#include "rt/rr.h"

extern R3K rr_cpu;
#define cpu rr_cpu

int main(void)
{
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 1u << 14 | 16;

    extern void gpu_init(void);
    extern void rr_debug_init(void);

    videoSetModeSub(MODE_0_2D);
    vramSetBankH(VRAM_H_SUB_BG);
    PrintConsole *con = consoleInit(NULL, 0, BgType_Text4bpp, BgSize_T_256x256, 15, 0, false, true);
    { extern void panel_init(PrintConsole *c); panel_init(con); }
    REG_DISPCNT_SUB &= ~DISPLAY_BG0_ACTIVE;
    rr_debug_init();
    { extern void rr_nwram_init(void); rr_nwram_init(); }
    { extern void rr_nw_test(void); rr_nw_test(); }
    extern void rr_nw_check(const char *tag);
    rr_nw_check("init");
    gpu_init();
    rr_nw_check("gpu");
    { extern void logo_show(void); logo_show(); }
    defaultExceptionHandler();
    if (isDSiMode()) {
#ifdef CPU67
        setCpuClock(false);
#else
        setCpuClock(true);
#endif
        printf("DSi mode, 133 MHz\n");

        {   uint16_t em0 = REG_EXMEMCNT;
#ifndef RAM_PRIO7
            REG_EXMEMCNT = em0 & (uint16_t)~EXMEMCNT_MAIN_RAM_PRIORITY_ARM7;
#endif
            printf("EXMEMCNT %04X -> %04X\n", (unsigned)em0, (unsigned)REG_EXMEMCNT); }
        rr_nw_check("clock");
    }
#ifdef RR_DSI
    else rr_fatal("This build needs DSi mode\n(DSi / 3DS / melonDS DSi)");
#endif
    printf("\n\n\n\n\nRR4 DS (recompiled)\n");
#ifdef GTE_SELFTEST
    extern void gte_selftest(void);
    gte_selftest();
#endif
#ifdef GTE_BENCH
    extern void gte_bench(void);
    { extern void hw_init(void); hw_init(); }
    extern void gte_fasttest(void);
    gte_fasttest();
    gte_bench();
#endif
    if (!nitroFSInit(NULL)) rr_fatal("NitroFS failed");
    rr_nw_check("nitro");
    { extern void mc_init(void); mc_init(); }

    FILE *f = fopen("nitro:/SLPS_018.00", "rb");
    if (!f) rr_fatal("SLPS_018.00 missing from NitroFS:\nrun tools/recompile.ps1");
    uint8_t head[0x800];
    fread(head, 1, sizeof head, f);
    uint32_t pc = *(uint32_t *)(head + 0x10), gp = *(uint32_t *)(head + 0x14);
    uint32_t t_addr = *(uint32_t *)(head + 0x18), t_size = *(uint32_t *)(head + 0x1C);
    uint32_t b_addr = *(uint32_t *)(head + 0x28), b_size = *(uint32_t *)(head + 0x2C);
    uint32_t sp = *(uint32_t *)(head + 0x30) + *(uint32_t *)(head + 0x34);
    fread(rr_ptr(t_addr), 1, t_size, f);
    fclose(f);
    rr_nw_check("exe");
    if (b_size) memset(rr_ptr(b_addr), 0, b_size);
    printf("EXE %08lX+%lX pc %08lX\n", t_addr, t_size, pc);

    rr_mw32(0x80000100, 0x12345678);
    printf("mem check %08lX\n", rr_mr32(0x80000100));

    extern void rr_debug_vblank(void);
    extern void hw_init(void);
    hw_init();
    rr_nw_check("hw");
    {

        extern uint32_t hw_sysclk(void); extern volatile uint32_t rr_spin_us;
        extern void rr_spin(uint32_t n);
        uint32_t t0 = hw_sysclk();
        rr_spin(1000000);
        rr_spin_us = (hw_sysclk() - t0) / 33;
        printf("cpu loop %lu us, SCFG_CLK %04X\n", rr_spin_us, (unsigned)REG_SCFG_CLK);
#ifdef CP15_SHOW
        { extern void rr_cp15(uint32_t *o); uint32_t o[13]; rr_cp15(o);
          nocashMessage("cp15\n");
          char b[100];
          snprintf(b, sizeof b, "c1 %08lX dc %02lX ic %02lX wb %02lX ip %08lX\n", o[0], o[1], o[2], o[3], o[12]); nocashMessage(b); printf("%s", b);
          for (int i = 0; i < 8; i++) { snprintf(b, sizeof b, "r%d %08lX\n", i, o[4 + i]); nocashMessage(b); printf("%s", b); }
          for (int i = 0; i < 300; i++) swiWaitForVBlank(); }
#endif
    }
    irqSet(IRQ_VBLANK, rr_debug_vblank);
    irqEnable(IRQ_VBLANK);
    extern void rr_profile_start(void);
    rr_profile_start();
    rr_nw_check("start");

    cpu.r[28] = gp;
    cpu.r[29] = cpu.r[30] = sp ? sp : 0x801FFFF0;
    cpu.r[31] = 0;
    printf("start %08lX\n", (unsigned long)pc);
    { extern void logo_end(void); logo_end(); }
    rr_call(&cpu, pc);
    if (cpu.ret_to) rr_fatal("return to %08lX matched\nno call site", cpu.ret_to);
    rr_fatal("game returned from main");
}

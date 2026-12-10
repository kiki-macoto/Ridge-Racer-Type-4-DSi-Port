#include <setjmp.h>
#include <stdio.h>
#include "rr.h"

__attribute__((section(".sbss.rr_cpu"))) R3K rr_cpu;

uint32_t hw_frames(void);
uint32_t hw_istat(void);
void hw_raise(uint32_t bits);
uint32_t hw_imask(void);

void irq_poll(void);
static uint32_t exit_buf;

#define IRQ_STACK 0x8000F000u
static uint32_t chain[4];
void irq_enq(uint32_t prio, uint32_t s)
{
    prio &= 3;
    for (uint32_t p = chain[prio]; p; p = MR32(p)) if (p == s) return;
    MW32(s, chain[prio]);
    chain[prio] = s;
}
void irq_deq(uint32_t prio, uint32_t s)
{
    prio &= 3;
    if (chain[prio] == s) { chain[prio] = MR32(s); return; }
    for (uint32_t p = chain[prio]; p; p = MR32(p))
        if (MR32(p) == s) { MW32(p, MR32(s)); return; }
}

#ifndef PAD_EVERY
#define PAD_EVERY 8
#endif
static uint32_t pad_n;
#ifndef PAD_FORCE
#define PAD_FORCE 1
#endif
static void run_chain(R3K *c)
{
    for (int prio = 0; prio < 4; prio++)
        for (uint32_t s = chain[prio]; s; s = MR32(s)) {
            uint32_t f2 = MR32(s + 4), f1 = MR32(s + 8);
            if (!f1) continue;
            if (PAD_EVERY > 1 && f1 == 0x80097BD4u && (pad_n++ % PAD_EVERY)) continue;
            c->r[29] = IRQ_STACK; c->r[31] = 0;
#ifdef DISP_TIME
            extern uint32_t hw_sysclk(void); extern volatile uint32_t pad_dbg[8]; uint32_t pt0_ = hw_sysclk();
#endif
            rr_call(c, f1);
#ifdef DISP_TIME
            uint32_t pt1_ = hw_sysclk();
#endif
            uint32_t v = c->r[2];
            if (v && f2) { c->r[4] = v; c->r[29] = IRQ_STACK; rr_call(c, f2); }
#ifdef DISP_TIME
            if (f1 == 0x80097BD4u) { uint32_t pt2_ = hw_sysclk(); pad_dbg[3] += (pt2_ - pt0_) / 33; pad_dbg[4]++; pad_dbg[5] += (pt1_ - pt0_) / 33; pad_dbg[6] += v != 0; pad_dbg[7] = MR32(0x800AFA70u); }
#endif
        }
#if PAD_FORCE
    {

        extern uint32_t pad_buttons_now(void);
        uint32_t b = pad_buttons_now();
        MW8(0x8010C018u, 0x00); MW8(0x8010C019u, 0x41); MW8(0x8010C01Au, b & 0xFF); MW8(0x8010C01Bu, b >> 8);
    }
#endif
}
static int enabled = 1, in_irq;
static jmp_buf back;
static uint32_t delivered_frame;
volatile uint32_t vb_lost;
volatile uint32_t irq_count;

void irq_set_exit(uint32_t buf) { exit_buf = buf; }

int irq_critical(int enter)
{
    int was = enabled;
    enabled = !enter;
    return was;
}

void irq_return(R3K *c)
{
    if (!in_irq) rr_fatal("ReturnFromException outside an IRQ\nra=%08lX", c->r[31]);
    longjmp(back, 1);
}

#define LIBETC_VCOUNT 0x800A6178u
#include <nds.h>

static uint32_t vblank_debt;

#ifndef VB_CAP
#define VB_CAP 0
#endif
volatile uint32_t vb_since_flip, vb_capped;
#ifndef VB_DEFER
#define VB_DEFER 0
#endif
#ifndef VB_ONE
#define VB_ONE 0
#endif
static int vsync_waiting;
#ifndef VB_DEBT_MAX
#define VB_DEBT_MAX 2

#endif
void irq_poll(void);
void hle_VSyncWait(R3K *c)
{
    extern void pad_vblank(void);
    extern volatile uint32_t gpu_last_flip_ds;
#ifdef SLOW_TEST
    if (hw_frames() > 13000) { uint32_t f0 = hw_frames(); while (hw_frames() - f0 < SLOW_TEST) irq_poll(); }
#endif
    vsync_waiting = 1;
    int32_t target = (int32_t)c->r[4];
    uint32_t limit = hw_frames() + c->r[5] + 2;
#if VB_ONE

    {   int32_t need = target - (int32_t)MR32(LIBETC_VCOUNT);
        if (need > 0 && need <= 2) {
            while (hw_frames() - gpu_last_flip_ds < (uint32_t)need) {
                extern void gpu_idle_steal(void);
                uint32_t f0 = hw_frames();
                gpu_idle_steal();
                if (hw_frames() == f0) swiWaitForVBlank();
            }
            if (vb_since_flip == 0) irq_poll();
            if ((int32_t)MR32(LIBETC_VCOUNT) < target) MW32(LIBETC_VCOUNT, (uint32_t)target);
            vsync_waiting = 0;
            return;
        }
    }
#endif
    while ((int32_t)MR32(LIBETC_VCOUNT) < target) {
        irq_poll();
        if ((int32_t)MR32(LIBETC_VCOUNT) >= target) break;
        if ((int32_t)(hw_frames() - limit) >= 0) { printf("VSync: timeout (no IRQ)\n"); break; }
        if (hw_frames() - gpu_last_flip_ds >= 2 && vblank_debt < VB_DEBT_MAX) {
            vblank_debt++;
            pad_vblank();
            hw_raise(1);
            irq_poll();
            continue;
        }
        {   extern volatile uint32_t gpu_idle_clk; extern uint32_t hw_sysclk(void);
            extern void gpu_idle_steal(void);
            uint32_t f0 = hw_frames();
            gpu_idle_steal();
            if (hw_frames() != f0) continue;
            uint32_t t0 = hw_sysclk();
            swiWaitForVBlank();
            gpu_idle_clk += hw_sysclk() - t0; }
    }
    vsync_waiting = 0;
}

volatile int rr_irq_flag;
volatile uint32_t rr_loop_pc;
DTCM_BSS volatile uint32_t rr_fn_pc;
int irq_state(void) { return (enabled ? 1 : 0) | (in_irq ? 2 : 0) | (exit_buf ? 4 : 0); }

RR_PIN void irq_poll(void)
{
#ifdef NCHECK
    { extern int nc_busy; if (nc_busy) return; }
#endif
    if (in_irq || !enabled || (!exit_buf && !chain[0] && !chain[1] && !chain[2] && !chain[3])) return;
    rr_irq_flag = 0;
    uint32_t f = hw_frames();

    if (VB_DEFER && f != delivered_frame && !vsync_waiting && f - delivered_frame <= VB_DEFER) f = delivered_frame;
    if (f != delivered_frame) {
        extern void pad_vblank(void);
        vb_lost += f - delivered_frame - 1;
        delivered_frame = f;
        if (vblank_debt) vblank_debt--;
        else if (VB_CAP && vb_since_flip >= VB_CAP && !vsync_waiting) vb_capped++;
        else { vb_since_flip++; pad_vblank(); hw_raise(1); }
    }
    if (!(hw_istat() & hw_imask())) return;

    static R3K saved;
    R3K *c = &rr_cpu;
    saved = *c;
    in_irq = 1;
    irq_count++;
    PROF_BEGIN();
    if (!setjmp(back)) {
        run_chain(c);
        { extern void cd_irq(R3K *); cd_irq(c); }
        if (!exit_buf) longjmp(back, 1);
        static const int regs[12] = { 31, 29, 30, 16, 17, 18, 19, 20, 21, 22, 23, 28 };
        for (int i = 0; i < 12; i++) c->r[regs[i]] = MR32(exit_buf + 4 * i);
        c->r[2] = 1;
        uint32_t pc = c->r[31];
        rr_call(c, pc);
        rr_fatal("IRQ code at %08lX returned\nwithout ReturnFromException", pc);
    }
    *c = saved;
    in_irq = 0;
    PROF_END(3);
}

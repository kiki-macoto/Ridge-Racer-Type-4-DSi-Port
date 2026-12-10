#include <nds.h>
#include <stdio.h>
#include "rr.h"

extern volatile uint32_t dbg_last_io, dbg_last_io_val, dbg_io_count;

static uint8_t shadow[0x2000] __attribute__((aligned(4)));

static volatile uint32_t ds_frames;
extern volatile int rr_irq_flag;
void hw_vblank(void) { ds_frames++; rr_irq_flag = 1; }
static void vblank_count(void) { hw_vblank(); }

void hw_init(void)
{
    TIMER_DATA(2) = 0; TIMER_DATA(3) = 0;
    TIMER_CR(3) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(2) = TIMER_ENABLE | TIMER_DIV_1;
    irqSet(IRQ_VBLANK, vblank_count);
}
uint32_t hw_frames(void) { return ds_frames; }
static uint32_t sysclk(void);
uint32_t hw_sysclk(void) { return sysclk(); }
volatile uint32_t rr_prof[4];
volatile uint32_t rr_timed[4];

static uint32_t sysclk(void)
{
    uint32_t hi, lo;
    do { hi = TIMER_DATA(3); lo = TIMER_DATA(2); } while (hi != TIMER_DATA(3));
    return (hi << 16) | lo;
}
static uint32_t hblanks(void) { return ds_frames * 263 + REG_VCOUNT; }

static uint32_t rc_base[3], rc_mode[3], rc_target[3];
static uint32_t rc_source(int n)
{
    uint32_t m = rc_mode[n];
    switch (n) {
    case 0: return sysclk();
    case 1: return (m & 0x100) ? hblanks() : sysclk();
    default: return (m & 0x200) ? sysclk() / 8 : sysclk();
    }
}
volatile uint32_t pad_dbg[8] = { 0x44444150u, 0x31304742u };
static uint32_t rc_read(int n, int reg)
{
    if (n == 2 && reg == 0) pad_dbg[2]++;
    switch (reg) {
    case 0: {
        uint32_t v = rc_source(n) - rc_base[n];
        if ((rc_mode[n] & 0x08) && rc_target[n]) v %= rc_target[n] + 1;
        return v & 0xFFFF;
    }
    case 4: { uint32_t m = rc_mode[n]; rc_mode[n] &= ~0x1800u; return m | 0x400; }
    default: return rc_target[n];
    }
}
static void rc_write(int n, int reg, uint32_t v)
{
    switch (reg) {
    case 0: rc_base[n] = rc_source(n) - (v & 0xFFFF); break;
    case 4: rc_mode[n] = v & 0x3FF; rc_base[n] = rc_source(n); break;
    case 8: rc_target[n] = v & 0xFFFF; break;
    }
}

void hw_raise(uint32_t bits);
uint32_t gpu_stat(void), gpu_read(void);
uint32_t sio_read(uint32_t off, int size);
void sio_ack_due(void);
void sio_write(uint32_t off, uint32_t v, int size);
void gpu_gp0(uint32_t v), gpu_gp1(uint32_t v), gpu_dma(uint32_t madr, uint32_t bcr, uint32_t chcr);
static uint32_t shadow_read(uint32_t off, int size)
{
    if (size == 4) return *(uint32_t *)(shadow + off);
    if (size == 2) return *(uint16_t *)(shadow + off);
    return shadow[off];
}
static void shadow_write(uint32_t off, uint32_t v, int size)
{
    if (size == 4) *(uint32_t *)(shadow + off) = v;
    else if (size == 2) *(uint16_t *)(shadow + off) = (uint16_t)v;
    else shadow[off] = (uint8_t)v;
}

uint32_t hw_istat(void) { return *(uint16_t *)(shadow + 0x70); }
uint8_t *hw_shadow(void) { return shadow; }
uint32_t hw_spu_reg(uint32_t off) { return *(uint16_t *)(shadow + 0xC00 + (off & 0x3FE)); }
void spu_write(uint32_t off, uint32_t v, int size), spu_dma(uint32_t madr, uint32_t bcr, uint32_t chcr);
uint32_t spu_env(int v);
uint32_t hw_imask(void) { return *(uint16_t *)(shadow + 0x74); }
void hw_raise(uint32_t bits) { *(uint16_t *)(shadow + 0x70) |= (uint16_t)bits; }
void irq_poll(void);

#ifdef SPU_LOG
volatile uint32_t spu_log[4 + 256 * 2 + 32 * 4] = { 0x4C555053u, 0x3130474Fu };
#define SPU_R(p) do { if ((p) >= 0x1F801C00 && (p) < 0x1F801E00) spu_log[4 + ((p) - 0x1F801C00) / 2]++; } while (0)
#define SPU_W(p) do { if ((p) >= 0x1F801C00 && (p) < 0x1F801E00) spu_log[4 + 256 + ((p) - 0x1F801C00) / 2]++; } while (0)
#else
#define SPU_R(p)
#define SPU_W(p)
#endif

RR_PIN uint32_t rr_io_read(uint32_t a, int size)
{
    uint32_t p = a & 0x1FFFFFFF, v;
    SPU_R(p);
    irq_poll();
    dbg_last_io = a; dbg_io_count++;
    if (p >= 0x1F801100 && p < 0x1F801130) v = rc_read((p >> 4) & 3, p & 0xC);
    else if (p == 0x1F801814) v = gpu_stat();
    else if (p == 0x1F801810) v = gpu_read();
    else if (p == 0x1F801DAE) v = shadow_read(0xDAA, 2) & 0x3F;
    else if (p >= 0x1F801C00 && p < 0x1F801D80 && (p & 15) == 0xC) v = spu_env((int)((p - 0x1F801C00) >> 4));
    else if (p >= 0x1F801040 && p < 0x1F801050) v = sio_read(p - 0x1F801040, size);
    else if (p == 0x1F801070) { sio_ack_due(); v = shadow_read(0x70, size); }
    else if (p == 0x1F801824) v = 0x8000FFFF;
    else if (p == 0x1F801820) v = 0;
    else if (p >= 0x1F801000 && p < 0x1F803000) v = shadow_read(p - 0x1F801000, size);
    else { static int n; if (n++ < 4) printf("io read %08lX\n", a); v = 0; }
    dbg_last_io_val = v;
    return v;
}

RR_PIN void rr_io_write(uint32_t a, uint32_t v, int size)
{
    uint32_t p = a & 0x1FFFFFFF;
    irq_poll();
    dbg_last_io = a; dbg_last_io_val = v; dbg_io_count++;
    SPU_W(p);
#ifdef SPU_LOG
    if (p == 0x1F8010C8 && (v & 0x01000000)) {
        uint32_t i = spu_log[2]++ & 31, *e = (uint32_t *)&spu_log[4 + 512 + i * 4];
        e[0] = shadow_read(0xC0, 4); e[1] = shadow_read(0xC4, 4); e[2] = v; e[3] = shadow_read(0xDA6, 2);
    }
#endif
    if (p >= 0x1F801100 && p < 0x1F801130) { rc_write((p >> 4) & 3, p & 0xC, v); return; }
    if (p >= 0x1F801080 && p < 0x1F8010F0 && (p & 0xF) == 8) {
        int ch = (p >> 4) & 7;
        if ((v & 0x01000000) && ch == 6) {
            uint32_t madr = shadow_read(0xE0, 4) & 0x1FFFFC, n = shadow_read(0xE4, 4) & 0xFFFF;
            if (!n) n = 0x10000;
            { extern void gpu_ot_note(uint32_t top, uint32_t n); gpu_ot_note(madr, n); }
#ifdef OT_LOG
            { extern uint32_t ot_clr[8][2], ot_clr_n;
              uint32_t k; for (k = 0; k < ot_clr_n; k++) if (ot_clr[k][0] == madr && ot_clr[k][1] == n) break;
              if (k == ot_clr_n && ot_clr_n < 8) { ot_clr[k][0] = madr; ot_clr[k][1] = n; ot_clr_n++; } }
#endif
            for (uint32_t i = 0; i < n; i++, madr -= 4)
                *(uint32_t *)(rr_ram + madr) = i == n - 1 ? 0x00FFFFFF : ((madr - 4) & 0x1FFFFC);
        }
        else if ((v & 0x01000000) && ch == 2) gpu_dma(shadow_read(0xA0, 4), shadow_read(0xA4, 4), v);
        else if ((v & 0x01000000) && ch == 4) spu_dma(shadow_read(0xC0, 4), shadow_read(0xC4, 4), v);
        else if ((v & 0x01000000) && ch == 0) { }
        else if ((v & 0x01000000) && ch == 1) {
            uint32_t madr = shadow_read(0x90, 4) & 0x1FFFFC, bcr = shadow_read(0x94, 4);
            uint32_t words = (bcr & 0xFFFF) * ((bcr >> 16) ? (bcr >> 16) : 1);
            for (uint32_t i = 0; i < words; i++, madr = (madr + 4) & 0x1FFFFC) *(uint32_t *)(rr_ram + madr) = 0;
        }
        else if ((v & 0x01000000) && ch != 6) {
            static uint32_t seen;
            if (!(seen & (1u << ch))) { seen |= 1u << ch; printf("dma%d %08lX (not done)\n", ch, v); }
        }
        shadow_write(p - 0x1F801000, v & ~0x11000000u, size);
        if (v & 0x01000000) {
            uint32_t dicr = shadow_read(0xF4, 4);
            if ((dicr & 0x00800000) && (dicr & (1u << (16 + ch)))) {
                shadow_write(0xF4, dicr | (1u << (24 + ch)) | 0x80000000u, 4);
                hw_raise(8);
            }
        }
        return;
    }
    if (p == 0x1F8010F4) {
        uint32_t old = shadow_read(0xF4, 4);
        uint32_t flags = (old & 0x7F000000) & ~(v & 0x7F000000);
        uint32_t n = (v & 0x00FFFFFF) | flags;
        if ((n & 0x8000) || ((n & 0x00800000) && ((n >> 24) & (n >> 16) & 0x7F))) n |= 0x80000000u;
        shadow_write(0xF4, n, 4);
        return;
    }
    if (p == 0x1F801070) { shadow_write(0x70, shadow_read(0x70, size) & v, size); return; }
    if (p >= 0x1F801040 && p < 0x1F801050) { sio_write(p - 0x1F801040, v, size); return; }
    if (p == 0x1F801810) { gpu_gp0(v); return; }
    if (p == 0x1F801814) { gpu_gp1(v); return; }
    if (p >= 0x1F801C00 && p < 0x1F801E00) { shadow_write(p - 0x1F801000, v, size); spu_write(p - 0x1F801C00, v, size); return; }
    if (p >= 0x1F801000 && p < 0x1F803000) { shadow_write(p - 0x1F801000, v, size); return; }
    if (p == 0x1FFE0130) return;
    static int n; if (n++ < 4) printf("io write %08lX=%lX\n", a, v);
}

#pragma once
#include <stdint.h>

typedef struct R3K {
    uint32_t r[32];
    uint32_t hi, lo;
    uint32_t cop0[16];
    uint32_t gte_d[32], gte_c[32];
    uint32_t jump_to;
    uint32_t ret_to;
} R3K;

typedef void (*rr_fn)(R3K *);
typedef struct { uint32_t addr; rr_fn fn; } rr_entry;
typedef struct {
    uint32_t base, end;
    uint32_t sig[4];
    const rr_entry *tab;
    int count;
} rr_module;

extern const rr_module rr_modules[];
extern const int rr_module_count;

extern uint8_t rr_ram[0x200000];
extern uint8_t rr_scratch[0x400];

uint32_t rr_io_read(uint32_t a, int size);
void rr_io_write(uint32_t a, uint32_t v, int size);

static inline uint8_t *rr_ptr(uint32_t a)
{
    uint32_t p = a & 0x1FFFFFFF;
    if (p < 0x800000) return rr_ram + (p & 0x1FFFFF);
    if ((p & 0xFFFFFC00) == 0x1F800000) return rr_scratch + (p & 0x3FF);
    return 0;
}

#define RR_LONG __attribute__((long_call))

#ifdef RR_NWRAM
#define RR_PIN __attribute__((section(".nwram.text"), target("arm")))
#else
#define RR_PIN __attribute__((aligned(2048)))
#endif

#ifdef RR_NWRAM
#define RR_NWGEN __attribute__((section(".nwram.text.gen"), noinline))
#define RR_NWGEN_ARM __attribute__((section(".nwram.text.gen"), noinline, target("arm")))
#else
#define RR_NWGEN
#define RR_NWGEN_ARM __attribute__((noinline, target("arm")))
#endif
#define RR_HOT __attribute__((section(".itcm.text.rrhot"), long_call, noinline))
#define RR_HOT_ARM __attribute__((section(".itcm.text.rrhot"), long_call, noinline, target("arm")))

#define RR_MRAM_ARM __attribute__((noinline, target("arm"), aligned(2048)))
RR_LONG uint32_t rr_mr32(uint32_t a); RR_LONG uint32_t rr_mr16(uint32_t a); RR_LONG uint32_t rr_mr8(uint32_t a);
RR_LONG void rr_mw32(uint32_t a, uint32_t v); RR_LONG void rr_mw16(uint32_t a, uint32_t v); RR_LONG void rr_mw8(uint32_t a, uint32_t v);

#define RR_LIKELY(x) __builtin_expect(!!(x), 1)
#define RR_FAST(a, p) \
    uint32_t p_ = (a) & 0x1FFFFFFF; uint8_t *p = 0; \
    if (RR_LIKELY(p_ < 0x800000)) p = rr_ram + (p_ & 0x1FFFFF); \
    else if ((p_ & 0xFFFFFC00) == 0x1F800000) p = rr_scratch + (p_ & 0x3FF)
static inline uint32_t mr32_i(uint32_t a) { RR_FAST(a, p); return p ? *(uint32_t *)p : rr_io_read(a, 4); }
static inline uint32_t mr16_i(uint32_t a) { RR_FAST(a, p); return p ? *(uint16_t *)p : rr_io_read(a, 2) & 0xFFFF; }
static inline uint32_t mr8_i(uint32_t a) { RR_FAST(a, p); return p ? *p : rr_io_read(a, 1) & 0xFF; }
#ifdef WATCH_ADDR
void rr_watch_hit(uint32_t v);
#ifndef WATCH_ONLY8
#ifdef WATCH_EXACT
#define RR_WATCH(a, v) do { if (((a) & 0x1FFFFF) == ((WATCH_ADDR) & 0x1FFFFF)) rr_watch_hit(v); } while (0)
#else
#define RR_WATCH(a, v) do { if (((a) & 0x1FFFFC) == ((WATCH_ADDR) & 0x1FFFFC)) rr_watch_hit(v); } while (0)
#endif
#else
#define RR_WATCH(a, v) ((void)0)
#endif
#else
#define RR_WATCH(a, v) ((void)0)
#endif
static inline void mw32_i(uint32_t a, uint32_t v) { RR_WATCH(a, v); RR_FAST(a, p); if (p) *(uint32_t *)p = v; else rr_io_write(a, v, 4); }
static inline void mw16_i(uint32_t a, uint32_t v) { RR_WATCH(a, v); RR_FAST(a, p); if (p) *(uint16_t *)p = (uint16_t)v; else rr_io_write(a, v & 0xFFFF, 2); }
static inline void mw8_i(uint32_t a, uint32_t v) {
#if defined(WATCH_ADDR) && !defined(WATCH_NO8)
    if (((a) & 0x1FFFFF) == ((WATCH_ADDR) & 0x1FFFFF) && !(v & 0xFF)) rr_watch_hit(0x10000u | mr8_i(0x8010C019u) << 8);
#endif
    RR_FAST(a, p); if (p) *p = (uint8_t)v; else rr_io_write(a, v & 0xFF, 1); }

#ifdef RR_GEN
#define MR32 rr_mr32
#define MR16 rr_mr16
#define MR8 rr_mr8
#define MW32 rr_mw32
#define MW16 rr_mw16
#define MW8 rr_mw8
#else
#define MR32 mr32_i
#define MR16 mr16_i
#define MR8 mr8_i
#define MW32 mw32_i
#define MW16 mw16_i
#define MW8 mw8_i
#endif
static inline int32_t MR16S(uint32_t a) { return (int16_t)MR16(a); }
static inline int32_t MR8S(uint32_t a) { return (int8_t)MR8(a); }

#define MR32F mr32_i
#define MR16F mr16_i
#define MR8F mr8_i
#define MW32F mw32_i
#define MW16F mw16_i
#define MW8F mw8_i
static inline int32_t MR16SF(uint32_t a) { return (int16_t)mr16_i(a); }
static inline int32_t MR8SF(uint32_t a) { return (int8_t)mr8_i(a); }

static inline uint32_t rr_lwl(uint32_t rt, uint32_t a)
{
    uint32_t w = MR32(a & ~3u);
    switch (a & 3) {
    case 0: return (rt & 0x00FFFFFF) | (w << 24);
    case 1: return (rt & 0x0000FFFF) | (w << 16);
    case 2: return (rt & 0x000000FF) | (w << 8);
    default: return w;
    }
}
static inline uint32_t rr_lwr(uint32_t rt, uint32_t a)
{
    uint32_t w = MR32(a & ~3u);
    switch (a & 3) {
    case 0: return w;
    case 1: return (rt & 0xFF000000) | (w >> 8);
    case 2: return (rt & 0xFFFF0000) | (w >> 16);
    default: return (rt & 0xFFFFFF00) | (w >> 24);
    }
}
static inline void rr_swl(uint32_t rt, uint32_t a)
{
    uint32_t al = a & ~3u, w = MR32(al);
    switch (a & 3) {
    case 0: w = (w & 0xFFFFFF00) | (rt >> 24); break;
    case 1: w = (w & 0xFFFF0000) | (rt >> 16); break;
    case 2: w = (w & 0xFF000000) | (rt >> 8); break;
    default: w = rt;
    }
    MW32(al, w);
}
static inline void rr_swr(uint32_t rt, uint32_t a)
{
    uint32_t al = a & ~3u, w = MR32(al);
    switch (a & 3) {
    case 0: w = rt; break;
    case 1: w = (w & 0x000000FF) | (rt << 8); break;
    case 2: w = (w & 0x0000FFFF) | (rt << 16); break;
    default: w = (w & 0x00FFFFFF) | (rt << 24);
    }
    MW32(al, w);
}

static inline void rr_div(R3K *c, uint32_t a, uint32_t b)
{
    int32_t n = (int32_t)a, d = (int32_t)b;
    if (d == 0) { c->hi = a; c->lo = n >= 0 ? 0xFFFFFFFFu : 1u; }
    else if (a == 0x80000000u && d == -1) { c->lo = 0x80000000u; c->hi = 0; }
    else { c->lo = (uint32_t)(n / d); c->hi = (uint32_t)(n % d); }
}
static inline void rr_divu(R3K *c, uint32_t a, uint32_t b)
{
    if (b == 0) { c->hi = a; c->lo = 0xFFFFFFFFu; }
    else { c->lo = a / b; c->hi = a % b; }
}

void rr_call(R3K *c, uint32_t addr);
void rr_resolve(R3K *c);
#define rr_jump(c, t) ((c)->jump_to = (t))
void rr_ncheck(R3K *c, rr_fn ref, rr_fn nat, uint32_t addr);

#define RR_AFTER_CALL(ret) do { \
        if (c->jump_to) rr_resolve(c); \
        if (c->ret_to) { if (c->ret_to == (ret)) c->ret_to = 0; else return; } \
    } while (0)

void rr_syscall(R3K *c, uint32_t pc);
void rr_break(R3K *c, uint32_t pc);
void rr_unknown(R3K *c, uint32_t pc, uint32_t w);
uint32_t rr_cop0_read(R3K *c, int r);
void rr_cop0_write(R3K *c, int r, uint32_t v);
void rr_rfe(R3K *c);

RR_LONG void gte_cmd(R3K *c, uint32_t op);
RR_LONG uint32_t gte_read_data(R3K *c, int r);
RR_LONG uint32_t gte_read_ctrl(R3K *c, int r);
RR_LONG void gte_write_data(R3K *c, int r, uint32_t v);
RR_LONG void gte_write_ctrl(R3K *c, int r, uint32_t v);

void rr_bios(R3K *c, uint32_t table);

void rr_fatal(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));

uint32_t hw_sysclk(void);
extern volatile uint32_t rr_prof[4];
extern volatile uint32_t rr_timed[4];
#ifdef RR_PROF
#define PROF_BEGIN() uint32_t prof_t0_ = hw_sysclk()
#define PROF_END(k) (rr_prof[k] += hw_sysclk() - prof_t0_)
#else
#define PROF_BEGIN() do { } while (0)
#define PROF_END(k) do { } while (0)
#endif

extern volatile int rr_irq_flag;
extern volatile uint32_t rr_loop_pc;
extern volatile uint32_t rr_fn_pc;
void irq_poll(void);
#define RR_LOOP_CHECK(pc) do { if (rr_irq_flag) { rr_loop_pc = (pc); irq_poll(); } } while (0)

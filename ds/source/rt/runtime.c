#include <nds.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "rr.h"

#define TRACE_RA 0x8005FBCCu
typedef struct { uint32_t fn, a1, t0, a0, lp; } trace_t;
static trace_t trace[8];
static volatile uint32_t trace_n;

static volatile uint32_t chain_n;
volatile uint32_t dbg_fps10;
volatile uint32_t rr_spin_us;

ARM_CODE __attribute__((noinline)) void rr_cp15(uint32_t *o)
{
    uint32_t v;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v)); o[0] = v;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 0" : "=r"(v)); o[1] = v;
    __asm__ volatile("mrc p15, 0, %0, c2, c0, 1" : "=r"(v)); o[2] = v;
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(v)); o[3] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(v)); o[4] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c1, 0" : "=r"(v)); o[5] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c2, 0" : "=r"(v)); o[6] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c3, 0" : "=r"(v)); o[7] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c4, 0" : "=r"(v)); o[8] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c5, 0" : "=r"(v)); o[9] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c6, 0" : "=r"(v)); o[10] = v;
    __asm__ volatile("mrc p15, 0, %0, c6, c7, 0" : "=r"(v)); o[11] = v;
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 3" : "=r"(v)); o[12] = v;
}

ARM_CODE __attribute__((noinline, aligned(32))) void rr_spin(uint32_t n) { __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(n) : : "cc"); }
static volatile uint32_t dbg_pct[4], dbg_tpct[4];
uint32_t disp_pc[256], disp_n[256];

uint8_t rr_ram[0x200000] __attribute__((aligned(1024)));
DTCM_BSS uint8_t rr_scratch[0x400] __attribute__((aligned(32)));

#define FAST ARM_CODE ITCM_CODE __attribute__((noinline))
FAST uint32_t rr_mr32(uint32_t a) { return mr32_i(a); }
FAST uint32_t rr_mr16(uint32_t a) { return mr16_i(a); }
FAST uint32_t rr_mr8(uint32_t a) { return mr8_i(a); }
FAST void rr_mw32(uint32_t a, uint32_t v) { mw32_i(a, v); }
FAST void rr_mw16(uint32_t a, uint32_t v) { mw16_i(a, v); }
FAST void rr_mw8(uint32_t a, uint32_t v) { mw8_i(a, v); }

#ifdef WATCH_ADDR

volatile uint32_t rr_watch[4 + 3 * 256] = { 0x48435457u, 0x31524557u };
void rr_watch_hit(uint32_t v)
{
    extern uint32_t hw_frames(void);
    uint32_t n = rr_watch[2]++ & 255;
    rr_watch[4 + 3 * n] = rr_fn_pc; rr_watch[5 + 3 * n] = v; rr_watch[6 + 3 * n] = hw_frames();
}
#endif

void rr_fatal(const char *fmt, ...)
{
    va_list ap;
    char msg[192];
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    { extern void logo_fatal(void); logo_fatal(); }
    printf("\nFATAL: %s", msg);
    for (char *q = msg; *q; q++) if (*q == '\n' || *q == '%') *q = ' ';
    msg[80] = 0;
    strcat(msg, "\n");
    nocashMessage("rr4 FATAL:\n");
    nocashMessage(msg);
    while (1) swiWaitForVBlank();
}

static const rr_entry *find(const rr_entry *t, int n, uint32_t a)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (t[m].addr == a) return &t[m];
        if (t[m].addr < a) lo = m + 1; else hi = m - 1;
    }
    return 0;
}

volatile uint32_t dbg_calls, dbg_last_call, dbg_last_io, dbg_io_count, dbg_last_io_val;

static u16 *dbg_fb;
static const uint16_t hexfont[16] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249,
    0x7BEF, 0x7BCF, 0x7BED, 0x6BAE, 0x7927, 0x6B6E, 0x79E7, 0x79E4 };
static void put_hex(int row, uint32_t v)
{
    int y0 = 4 + row * 26;
    for (int d = 0; d < 8; d++) {
        uint16_t g = hexfont[(v >> (28 - 4 * d)) & 15];
        int x0 = 8 + d * 30;
        for (int py = 0; py < 15; py++)
            for (int px = 0; px < 9; px++) {
                int bit = 14 - ((py / 3) * 3 + px / 3);
                dbg_fb[(y0 + py) * 256 + x0 + px] = ((g >> bit) & 1) ? 0xFFFF : 0x8000 | RGB15(0, 0, 6);
            }
    }
}

static PrintConsole status_con;
static void st_put(int row, int col, const char *s)
{
    u16 *map = status_con.fontBgMap;
    for (; *s && col < 32; s++, col++)
        map[row * 32 + col] = (u16)((*s + status_con.fontCharOffset - status_con.font.asciiOffset) | (status_con.fontPalIndex << 12));
}
static void st_hex(int row, int col, uint32_t v)
{
    char b[9];
    for (int i = 7; i >= 0; i--, v >>= 4) b[i] = "0123456789ABCDEF"[v & 15];
    b[8] = 0;
    st_put(row, col, b);
}
void rr_debug_init(void) { (void)st_hex; }

static void status_rows(void)
{
    extern volatile uint32_t gpu_frames, gpu_prims_frame, irq_count, cd_sectors_read;
    static int tick;
    if (++tick % 30) return;
    int cx, cy;
    consoleGetCursor(NULL, &cx, &cy);

    for (int r = 0; r < 5; r++) { consoleSetCursor(NULL, 0, r); consolePrintString("                                "); }
    consoleSetCursor(NULL, 0, 0); consolePrintString("call ");  consolePrintUnsigned(dbg_calls, 16);
    consolePrintString(" ");      consolePrintUnsigned(dbg_last_call, 16);
    extern R3K rr_cpu;
    consoleSetCursor(NULL, 0, 1); consolePrintString("fn   ");  consolePrintUnsigned(rr_fn_pc, 16);
    consolePrintString(" ra");    consolePrintUnsigned(rr_cpu.r[31], 16);

    uint32_t mode = *(uint16_t *)(rr_ram + 0xF4A4A), sub = *(uint16_t *)(rr_ram + 0xF3806);
    uint32_t mv = *(uint32_t *)(rr_ram + 0xAC4EC) & 0xFF;
    consoleSetCursor(NULL, 0, 2); consolePrintString("gpuf ");  consolePrintUnsigned(gpu_frames, 16);
    consolePrintString(" m");     consolePrintUnsigned((mode << 16) | (sub << 8) | mv, 16);
    consolePrintString(" fps");   consolePrintUnsigned(dbg_fps10, 10);
    (void)gpu_prims_frame; (void)cd_sectors_read;
    extern int irq_state(void);
    consoleSetCursor(NULL, 0, 3); consolePrintString("irq  ");  consolePrintUnsigned(irq_count, 16);
    consolePrintString(" lp");    consolePrintUnsigned(rr_loop_pc, 16);
    consolePrintString(" s");     consolePrintUnsigned((uint32_t)irq_state(), 10);
    extern volatile uint32_t gpu_bench10;
    consoleSetCursor(NULL, 0, 4); consolePrintString("bench "); consolePrintUnsigned(gpu_bench10, 10);
    consolePrintString(" m%");    consolePrintUnsigned(dbg_tpct[0], 10);
    consolePrintString(" w%");    consolePrintUnsigned(dbg_tpct[1], 10);
    consolePrintString(" a%");    consolePrintUnsigned(dbg_tpct[2], 10);
    consolePrintString(" b%");    consolePrintUnsigned(dbg_tpct[3], 10);
    consolePrintString(" g");     consolePrintUnsigned(dbg_pct[0], 10);
    consolePrintString(" t");     consolePrintUnsigned(dbg_pct[1], 10);

    extern volatile uint32_t vst_waits, vst_late;
    consoleSetCursor(NULL, 0, 5); consolePrintString("vw"); consolePrintUnsigned(vst_waits, 10);
    consolePrintString(" vl"); consolePrintUnsigned(vst_late, 10);
    { extern volatile uint32_t dq_quads, dq_fall, t3_loads, t3_dslots;
      static uint32_t q0, f0, l0, fr0, qd, fd, ld, i0, c0, bz; extern volatile uint32_t gpu_frames, gpu_idle_clk; extern uint32_t hw_sysclk(void);
      if (gpu_frames - fr0 >= 100) { qd = (dq_quads - q0) / 100; fd = (dq_fall - f0) / 100; ld = (t3_loads - l0) / 100; { static uint32_t d0; bz = (t3_dslots - d0) / 100; d0 = t3_dslots; }
          q0 = dq_quads; f0 = dq_fall; l0 = t3_loads; fr0 = gpu_frames; }
      consolePrintString(" q"); consolePrintUnsigned(qd, 10); consolePrintString(" f"); consolePrintUnsigned(fd, 10);
      consolePrintString(" m"); consolePrintUnsigned(ld, 10);
      consolePrintString(" b"); consolePrintUnsigned(bz, 10); consolePrintString("  "); }
#ifdef T3_CHECK
    { extern volatile int32_t t3_err, t3_errx, t3_erry, t3_n;
      consoleSetCursor(NULL, 0, 6); consolePrintString("T3 e"); consolePrintUnsigned((uint32_t)t3_err, 10);
      consolePrintString(" at "); consolePrintUnsigned((uint32_t)t3_errx & 0xFFFF, 16); consolePrintString(",");
      consolePrintUnsigned((uint32_t)t3_erry & 0xFFFF, 16); consolePrintString(" n"); consolePrintUnsigned((uint32_t)t3_n, 10);
      { extern volatile uint32_t dq_main_log[3]; consolePrintString(" m"); consolePrintUnsigned(dq_main_log[0], 16); consolePrintString(","); consolePrintUnsigned(dq_main_log[1], 16);
        consolePrintString(" w"); consolePrintUnsigned(dq_main_log[2], 16); }
      consolePrintString("     "); }
#endif
    consolePrintString("    ");
    consoleSetCursor(NULL, cx, cy);
}

static char *hex8(char *p, uint32_t v)
{
    for (int i = 7; i >= 0; i--) p[i] = "0123456789ABCDEF"[(v >> (4 * (7 - i))) & 15];
    return p + 8;
}
static char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static void status_log(void)
{
    extern volatile uint32_t gpu_frames, irq_count;
    extern R3K rr_cpu;
    extern int irq_state(void);
    uint32_t mode = *(uint16_t *)(rr_ram + 0xF4A4A), sub = *(uint16_t *)(rr_ram + 0xF3806);

    char b[96], *p = b;
    p = str(p, "rr4 call "); p = hex8(p, dbg_calls); p = str(p, " last "); p = hex8(p, dbg_last_call);
    p = str(p, " fn "); p = hex8(p, rr_fn_pc); p = str(p, " ra "); p = hex8(p, rr_cpu.r[31]);
    *p++ = '\n';
    *p = 0;
    nocashMessage(b);
    p = b;
    p = str(p, "rr4 f "); p = hex8(p, gpu_frames); p = str(p, " m "); p = hex8(p, mode << 16 | sub << 8);
    p = str(p, " irq "); p = hex8(p, irq_count); p = str(p, " lp "); p = hex8(p, rr_loop_pc);
    p = str(p, " s"); *p++ = (char)('0' + irq_state());
    *p++ = '\n';
    *p = 0;
    nocashMessage(b);
}

static void status_trace(void)
{
    static int tick;
    if (++tick % 120) return;
    int cx, cy;
    consoleGetCursor(NULL, &cx, &cy);
    uint32_t n = trace_n == 1 ? chain_n : trace_n;
    consoleSetCursor(NULL, 0, 5); consolePrintString(trace_n == 1 ? "chain " : "trace "); consolePrintUnsigned(n, 16);
    consolePrintString(trace_n == 1 ? " fn/ra/t2/lp      " : " fn/a1/t0/lp      ");
    for (int i = 0; i < 8; i++) {
        trace_t e = trace[(n + i) & 7];
        consoleSetCursor(NULL, 0, 6 + i);
        consolePrintUnsigned(e.fn, 16); consolePrintString(" ");
        consolePrintUnsigned(trace_n == 1 ? e.a1 : (e.a1 & 0xFFFF), 16); consolePrintString(" ");
        consolePrintUnsigned(e.t0 & 0xFFFFFF, 16); consolePrintString(" ");
        consolePrintUnsigned(e.lp & 0xFFFFFF, 16);
    }
    consoleSetCursor(NULL, 0, 14); consolePrintString("a0 "); consolePrintUnsigned(trace[(n - 1) & 7].a0, 16);
    consolePrintString("                    ");
    consoleSetCursor(NULL, cx, cy);
}

#define SAMPLES 256
uint32_t prof_pc[SAMPLES], prof_hits[SAMPLES], prof_total;
static void sample_pc(void)
{
    extern volatile uint32_t gpu_frames;
#ifndef ROLL_PROF
    if (gpu_frames < 0x580 || gpu_frames >= 0x600) return;
#endif
    (void)gpu_frames;
    uint32_t pc = rr_fn_pc, h = (pc >> 2) & (SAMPLES - 1);
    prof_total++;
    for (int i = 0; i < SAMPLES; i++, h = (h + 1) & (SAMPLES - 1)) {
        if (prof_pc[h] == pc) { prof_hits[h]++; return; }
        if (!prof_pc[h]) { prof_pc[h] = pc; prof_hits[h] = 1; return; }
    }
}

#ifdef PROF_DUMP

void rr_prof_show(void)
{
    timerStop(0);
    irqDisable(IRQ_VBLANK);
    static uint32_t pc[SAMPLES], hits[SAMPLES];
    int n = 0;
    for (int i = 0; i < SAMPLES; i++) if (prof_pc[i]) { pc[n] = prof_pc[i]; hits[n] = prof_hits[i]; n++; }
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++)
        if (hits[j] > hits[i]) { uint32_t t = hits[i]; hits[i] = hits[j]; hits[j] = t; t = pc[i]; pc[i] = pc[j]; pc[j] = t; }
    for (int page = 0;; page = (page + 1) % ((n + 33) / 34)) {
        char b[40];
        for (int r = 0; r < 17; r++) {
            consoleSetCursor(NULL, 0, r);
            b[0] = 0;
            for (int c = 0; c < 2; c++) {
                int k = page * 34 + r * 2 + c;
                char e[20];
                if (k < n) snprintf(e, sizeof e, "%06lX %5lu   ", (unsigned long)(pc[k] & 0xFFFFFF), (unsigned long)hits[k]);
                else snprintf(e, sizeof e, "               ");
                strcat(b, e);
            }
            consolePrintString(b);
        }
        consoleSetCursor(NULL, 0, 17); { char t[32]; snprintf(t, sizeof t, "PAGE %d of %d  total %lu   ", page + 1, (n + 33) / 34, (unsigned long)prof_total); consolePrintString(t); }
        for (int f = 0; f < 240; f++) { while (REG_VCOUNT != 192) { } while (REG_VCOUNT == 192) { } }
    }
}
#endif

void rr_profile_start(void)
{
#if defined(ROLL_PROF) || defined(PROF_DUMP) || defined(DISP_TIME) || defined(PROF_SAMPLE)
    timerStart(0, ClockDivider_1024, TIMER_FREQ_1024(997), sample_pc);
#else
    (void)sample_pc;
#endif
}

void rr_debug_vblank(void)
{
    {
        extern volatile uint32_t movie_dispcnt;
        if (movie_dispcnt) { REG_DISPCNT = movie_dispcnt; movie_dispcnt = 0; }
        extern void gpu_bot_vblank(void); gpu_bot_vblank();
    }
#ifdef RR_TRACE
    status_trace();
    {
        static int sec;
        if (++sec >= 60) { sec = 0; status_log(); }
    }
#else
    (void)status_trace; (void)status_log;
#endif
    {
        extern volatile uint32_t gpu_frames;
        static uint32_t sec_ticks, sec_last;
        if (++sec_ticks >= 60) { sec_ticks = 0; dbg_fps10 = (gpu_frames - sec_last) * 10; sec_last = gpu_frames; }
    }
    {
        static uint32_t ticks;
        static uint32_t clk0;
        if (++ticks >= 300) {
            ticks = 0;
            uint32_t now = hw_sysclk(), span = now - clk0;
            clk0 = now;
            for (int k = 0; k < 4; k++) { dbg_pct[k] = span ? (uint32_t)((uint64_t)rr_prof[k] * 100 / span) : 0; rr_prof[k] = 0; }
            for (int k = 0; k < 4; k++) { dbg_tpct[k] = span ? (uint32_t)((uint64_t)rr_timed[k] * 100 / span) : 0; rr_timed[k] = 0; }
        }
    }
    static uint32_t frame;
#ifdef DISP_TIME
    static volatile uint32_t vbd[8] = { 0x444C4256u, 0x31304742u }; uint32_t q0_ = hw_sysclk();
#endif
    extern void hw_vblank(void);
    hw_vblank();
#ifdef DISP_TIME
    uint32_t q1_ = hw_sysclk();
#endif
    extern void gpu_vst_vblank(void);
    gpu_vst_vblank();
#ifdef DISP_TIME
    uint32_t q2_ = hw_sysclk();
#endif
    status_rows();
#ifdef DISP_TIME
    uint32_t q3_ = hw_sysclk(); vbd[2]++; vbd[3] += (q1_ - q0_) / 33; vbd[4] += (q2_ - q1_) / 33; vbd[5] += (q3_ - q2_) / 33;
#endif
    frame++;
    if (!dbg_fb) return;
    put_hex(0, frame);
    put_hex(1, dbg_calls);
    put_hex(2, dbg_last_call);
    put_hex(3, dbg_io_count);
    put_hex(4, dbg_last_io);
    put_hex(5, dbg_last_io_val);
    extern volatile uint32_t cd_sectors_read, irq_count;
    put_hex(6, (cd_sectors_read & 0xFFFF) | 0xC0000000 | ((irq_count & 0xFFF) << 16));
}

static rr_fn lookup(R3K *c, uint32_t addr)
{
    for (int i = 0; i < rr_module_count; i++) {
        const rr_module *m = &rr_modules[i];
        if (addr < m->base || addr >= m->end) continue;
        if (i > 0) {
            const uint32_t *ram = (const uint32_t *)rr_ptr(m->base);
            if (ram[0] != m->sig[0] || ram[1] != m->sig[1] || ram[2] != m->sig[2] || ram[3] != m->sig[3]) continue;
        }
        const rr_entry *e = find(m->tab, m->count, addr);
        if (e) return e->fn;
        rr_fatal("no function at %08lX\n(module %d; add it to\ntools/extra_starts.txt)\nra=%08lX", addr, i, c->r[31]);
    }
    {
        const uint32_t *o = (const uint32_t *)rr_ptr(0x801146F0), *t = (const uint32_t *)rr_ptr(addr & ~3u);
        if (o && t)
            rr_fatal("o %08lX %08lX %08lX\nt %08lX %08lX %08lX\nout of code %08lX ra %08lX",
                     o[0], o[1], o[2], t[0], t[1], t[2], addr, c->r[31]);
    }
    rr_fatal("call outside code: %08lX\nra=%08lX", addr, c->r[31]);
}

RR_PIN void rr_call(R3K *c, uint32_t addr)
{
#ifdef RR_TRACE
    if (c->r[31] == TRACE_RA) {
        trace_t *e = &trace[trace_n & 7];
        e->fn = addr; e->a1 = c->r[5]; e->t0 = c->r[8]; e->a0 = c->r[4];
        e->lp = MR32(c->r[4] + 116);
        trace_n++;
    }
#endif
    for (;;) {

        if (rr_irq_flag) irq_poll();
        dbg_calls++; dbg_last_call = addr;
#ifdef CHK_CALL
        { static int hits; if (addr == CHK_CALL && ++hits >= 300)
            rr_fatal("CHK_CALL %08lX x%d\nra=%08lX", (unsigned long)addr, hits, (unsigned long)c->r[31]); }
#endif
        addr &= 0x9FFFFFFF;
        c->jump_to = 0;
#ifdef RR_TRACE
        if (trace_n == 1)
#else
        if (0)
#endif
        {
            trace_t *e = &trace[chain_n & 7];
            e->fn = addr; e->a1 = c->r[31]; e->t0 = c->r[5]; e->a0 = c->r[4];
            e->lp = MR32(0x1F80007C);
            chain_n++;
        }
        {
            extern volatile uint32_t gpu_frames;
            if (gpu_frames >= 0x580 && gpu_frames < 0x600) {
                uint32_t h = (addr >> 2) & 255;
                for (int i = 0; i < 256; i++, h = (h + 1) & 255) {
                    if (disp_pc[h] == addr) { disp_n[h]++; break; }
                    if (!disp_pc[h]) { disp_pc[h] = addr; disp_n[h] = 1; break; }
                }
            }
        }
        if (addr == 0xA0 || addr == 0xB0 || addr == 0xC0) rr_bios(c, addr);
        else {
            PROF_BEGIN();
            rr_fn fn = lookup(c, addr);
            PROF_END(2);
#ifdef DISP_TIME
            {
                extern uint32_t ov_pc[32], ov_t[32], ov_n[32];
                uint32_t t0 = hw_sysclk();
                fn(c);
                uint32_t d = hw_sysclk() - t0; int k;
                for (k = 0; k < 32 && ov_pc[k] && ov_pc[k] != addr; k++) ;
                if (k < 32) { ov_pc[k] = addr; ov_t[k] += d; ov_n[k]++; }
            }
#else
            fn(c);
#endif
        }
        if (c->ret_to || !c->jump_to) return;
        addr = c->jump_to;
    }
}

void rr_resolve(R3K *c)
{
    uint32_t a = c->jump_to;
    c->jump_to = 0;
    rr_call(c, a);
}

void rr_syscall(R3K *c, uint32_t pc)
{

    extern int irq_critical(int enter);
    extern void irq_poll(void);
    switch (c->r[4]) {
    case 1: c->r[2] = (uint32_t)irq_critical(1); break;
    case 2: irq_critical(0); irq_poll(); break;
    default: rr_fatal("syscall a0=%lu at %08lX", c->r[4], pc);
    }
}

void rr_break(R3K *c, uint32_t pc) { rr_fatal("break at %08lX (ra %08lX)", pc, c->r[31]); }
void rr_unknown(R3K *c, uint32_t pc, uint32_t w) { rr_fatal("unknown op %08lX at %08lX\nra=%08lX", w, pc, c->r[31]); }

uint32_t rr_cop0_read(R3K *c, int r) { return c->cop0[r & 15]; }
void rr_cop0_write(R3K *c, int r, uint32_t v) { c->cop0[r & 15] = v; }
void rr_rfe(R3K *c) { uint32_t sr = c->cop0[12]; c->cop0[12] = (sr & ~0xFu) | ((sr >> 2) & 0xFu); }

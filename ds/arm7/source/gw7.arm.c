#include <nds.h>
#include <stdint.h>
#include <string.h>
#include "../../source/rt/gw.inc"

static GwShared *G;
static GwState st7;
static uint32_t *QE7;
#define STG_WORDS 1024
static uint32_t stg[STG_WORDS + 64] __attribute__((aligned(32)));
static uint32_t *stg_p;
static uint32_t *stg_main;
static uint32_t pkbuf[256];
static uint32_t clk7(void)
{
    uint32_t hi, lo;
    do { hi = TIMER_DATA(2); lo = TIMER_DATA(1); } while (hi != TIMER_DATA(2));
    return hi << 16 | lo;
}

static uint32_t *stg_lim;
#ifdef GW7_PROF
static uint32_t clk7(void);
static uint32_t fl_t;
#endif
static void gw7_flush(void)
{
    uint32_t n = (uint32_t)(stg_p - stg);
#ifdef GW7_PROF
    uint32_t t0 = clk7();
#endif
    if (n) memcpy(stg_main, stg, n * 4);
#ifdef GW7_PROF
    fl_t += clk7() - t0;
#endif
    stg_main += n;
    stg_p = stg;
    int32_t room = (int32_t)(QE7 - stg_main) - 64;
    stg_lim = stg + (room < 0 ? 0 : room < STG_WORDS ? room : STG_WORDS);
}
static uint32_t *gw7_full(int n)
{
    gw7_flush();
    if (stg_p + n <= stg_lim) return stg_p;
    st7.q_over++;
    return G->scratch;
}
static inline uint32_t *gw_qopen(int n)
{
    if (__builtin_expect(stg_p + n > stg_lim, 0)) return gw7_full(n);
    return stg_p;
}
static inline void gw_qclose(uint32_t *p)
{
    if (p >= stg && p <= stg + STG_WORDS + 64) stg_p = p;
}
static inline uint32_t *gw7_final(uint32_t *p)
{
    return (p >= stg && p < stg + STG_WORDS + 64) ? stg_main + (p - stg) : p;
}

static inline void gw7_burst16(uint32_t *d, const uint32_t *s)
{
    __asm__ volatile("ldmia %0!, {r4-r11}\n\tstmia %1!, {r4-r11}\n\tldmia %0!, {r4-r11}\n\tstmia %1!, {r4-r11}"
                     : "+r"(s), "+r"(d) : : "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "memory");
}

static uint32_t hw_buf[16], hw_lo, hw_hi, hw_prev;
static inline uint32_t gw7_hdr(const uint8_t *ram, uint32_t a)
{
    if (a - hw_lo < hw_hi - hw_lo) { hw_prev = a; return hw_buf[(a - hw_lo) >> 2]; }
    uint32_t lo = a + 4 == hw_prev && a >= 60 ? a - 60 : a;
    if (lo > 0x200000 - 64) lo = 0x200000 - 64;
    gw7_burst16(hw_buf, (const uint32_t *)(ram + lo));
    hw_lo = lo; hw_hi = lo + 64; hw_prev = a;
    return hw_buf[(a - lo) >> 2];
}
#define GW_HDR(ram, a) gw7_hdr((ram), (a))

static inline const uint32_t *gw7_fetch(const uint32_t *p, uint32_t n)
{
    uint32_t off = (uint32_t)((const uint8_t *)p - G->ram);
    if (off >= hw_lo && off + 4 * n <= hw_hi) return hw_buf + ((off - hw_lo) >> 2);
    uint32_t *d = pkbuf;
    const uint32_t *s = p;
    uint32_t k = n >> 3;
    while (k--) {
        __asm__ volatile("ldmia %0!, {r4-r11}\n\tstmia %1!, {r4-r11}" : "+r"(s), "+r"(d) : : "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "memory");
    }
    for (k = n & 7; k; k--) *d++ = *s++;
    return pkbuf;
}

#define PRS 256
static uint32_t prs_z[PRS], prs_n0, prs_k;
static uint8_t prs_v[PRS];
static void gw7_prim_flush(void)
{
    if (prs_k) { memcpy(&G->prim_z[prs_n0], prs_z, prs_k * 4); memcpy(&G->prim_nv[prs_n0], prs_v, prs_k); }
    prs_n0 += prs_k; prs_k = 0;
}
#define GW_PRIM_PUT(n, z, v) do { if (prs_k == PRS) gw7_prim_flush(); prs_z[prs_k] = (uint32_t)(z); prs_v[prs_k++] = (v); } while (0)
#ifdef GW7_PROF
static uint32_t pb_t;
#define GW_PB(k) (pb_t = clk7())
#define GW_PE(k) (G->prof7[k] += clk7() - pb_t)
#endif
#define GW_STOP() (G->stop)
#define GW_FN
#define GW_S (&st7)
#define GW_G G
#define GW_PBAND (G->pband)
#define GW_TOK_PUB(v) ((void)0)
#define GW_FINAL(p) gw7_final(p)
#define GW_FETCH(p, n) gw7_fetch((p), (n))
#define GW_IMPL
#include "../../source/rt/gw.inc"

void gw7_set(uint32_t addr)
{
    G = (GwShared *)addr;
    TIMER_DATA(1) = 0; TIMER_DATA(2) = 0;
    TIMER_CR(2) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(1) = TIMER_ENABLE | TIMER_DIV_1;
}
int gw7_pending(void) { return G && G->tail != G->head; }

void gw7_run(void)
{
    while (G->tail != G->head) {
        uint32_t t = G->tail;
        uint32_t v0 = REG_VCOUNT, c0 = clk7();
        G->lat_t += (v0 + 263 - G->post_vc[t % GW_JOBS]) % 263;
        st7 = G->st;
        stg_main = G->q; QE7 = G->q_end; stg_p = stg;
        gw7_flush();
        prs_n0 = st7.prim_n; prs_k = 0;
        hw_lo = hw_hi = 0;
        uint32_t r = gw_walk(G->ram, G->madr[t % GW_JOBS]);
        while ((((uintptr_t)stg_main + 4 * (uintptr_t)(stg_p - stg)) & 31) && stg_main + (stg_p - stg) < QE7)
            *stg_p++ = 0;
        gw7_flush();
        gw7_prim_flush();
        G->q = stg_main;
        G->st = st7;
        uint32_t d = (clk7() - c0) / 2144;
        G->busy_t += d;
        if (d > G->busy_max) G->busy_max = d;
        (void)v0;
        if (r) {
            G->resume = r; G->stop_job = t;
            G->tail = G->head;
            IPC_SendSync(1);
            return;
        }
#ifdef GW7_PROF
        G->prof7[3] += fl_t; fl_t = 0;
#endif
        G->tail = t + 1;
        IPC_SendSync(1);
    }
}

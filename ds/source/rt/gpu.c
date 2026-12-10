#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rr.h"
#include "gw.inc"
#ifdef GPU_NOGX
#error "NOGX: not supported since the drawing code moved to rt/gw.inc"
#endif
#ifdef DATA_PAD
static volatile uint8_t data_pad[DATA_PAD];
#endif

#define GPU_HOT ARM_CODE ITCM_CODE

#if defined(RR_NWRAM) && !defined(GPU_NONW)
#define GPU_NW __attribute__((section(".nwram.text"), noinline, target("arm")))
#else
#define GPU_NW
#endif
#ifdef GPU_NOGX

static volatile uint32_t gx_sink;
#undef GFX_COLOR
#undef GFX_TEX_COORD
#undef GFX_VERTEX16
#undef GFX_POLY_FORMAT
#undef GFX_TEX_FORMAT
#undef GFX_PAL_FORMAT
#undef GFX_BEGIN
#undef GFX_END
#define GFX_COLOR gx_sink
#define GFX_TEX_COORD gx_sink
#define GFX_VERTEX16 gx_sink
#define GFX_POLY_FORMAT gx_sink
#define GFX_TEX_FORMAT gx_sink
#define GFX_PAL_FORMAT gx_sink
#define GFX_BEGIN gx_sink
#define GFX_END gx_sink
#define GX_VTX_XY gx_sink
#define GFX_VTX16_2(a, b) (gx_sink = (a), gx_sink = (b))
static void gxq_kick(int swap) { if (swap >= 0) glFlush(swap); }
static void gxq_sync(void) { }
#else

#define GXQ_WORDS (192 * 1024 / 4)
#define GXQ_DMA 1
static uint32_t gxq_buf[2][GXQ_WORDS] __attribute__((aligned(1024)));
static int gxq_cur;
static uint32_t *gxq_p = gxq_buf[0], *gxq_hdr, *gxq_end = gxq_buf[0] + GXQ_WORDS - 8;
static int gxq_slot = 4;
static uint32_t *gxq_tch;
static volatile uint32_t gx_sink;
static void gxq_kick(int swap);

static uint32_t gxq_h;
static uint32_t gxq_wait, gxq_words, gpu_walk_t;

#define BUDGET_P 2040
#define BUDGET_V 5700
GwShared gw_sh __attribute__((aligned(32)));
static GwShared *gw_u;
static void gw_take_(int site), gw_init(void);
#define gw_take() gw_take_(__LINE__)
static uint32_t gw_fe_last;
static uint32_t gw_res_t, gw_fe_t, gw_wait_max;
static uint32_t gw_steal_t, gw_vw_t, gw_kick_t;
#ifndef GWA_AB
#define GWA_AB 1
#endif
volatile int gw_async = GWA_AB;
static int gw_out;
static int gw_arm7_ok;
static uint32_t gw_wait_t, gw_jobs;
static uint32_t dbg_drop;
#ifdef EVLOG

static struct { uint32_t f, a, n; char k; } ev[6];
__attribute__((noinline)) static void ev_note(char k, uint32_t a, uint32_t n)
{
    extern volatile uint32_t gpu_frames;
    for (int i = 0; i < 6; i++) if (ev[i].k == k && ev[i].f == gpu_frames) { ev[i].n += n; return; }
    for (int i = 5; i > 0; i--) ev[i] = ev[i - 1];
    ev[0].f = gpu_frames; ev[0].a = a; ev[0].n = n; ev[0].k = k;
}
__attribute__((noinline)) static void ev_show(void)
{
    extern volatile uint32_t gpu_frames;
    static uint32_t last;
    if (gpu_frames - last < 15) return;
    last = gpu_frames;
    int cx, cy;
    consoleGetCursor(NULL, &cx, &cy);
    extern volatile uint32_t vst_late;
    consoleSetCursor(NULL, 0, 17); consolePrintString("EV now f"); consolePrintUnsigned(gpu_frames, 16);
    consolePrintString(" late"); consolePrintUnsigned(vst_late, 10); consolePrintString("      ");
    for (int i = 0; i < 6; i++) {
        consoleSetCursor(NULL, 0, 18 + i); consolePrintString("                                ");
        if (!ev[i].k) continue;
        consoleSetCursor(NULL, 0, 18 + i);
        char s[2] = { ev[i].k, 0 }; consolePrintString(s);
        consolePrintString(" f"); consolePrintUnsigned(ev[i].f, 16);
        consolePrintString(" n"); consolePrintUnsigned(ev[i].n, 10);
        consolePrintString(" a"); consolePrintUnsigned(ev[i].a, 16);
    }
    consoleSetCursor(NULL, cx, cy);
}
#define EV(k, a, n) ev_note((k), (a), (n))
#else
#define EV(k, a, n) ((void)0)
#endif
static void prim_trim(uint32_t tot_v, uint32_t tot_p)
{
    int32_t ov = (int32_t)tot_v - BUDGET_V, op = (int32_t)tot_p - BUDGET_P;
    int n = (int)gw_sh.st.prim_n;
    for (int pass = 0; pass < 2 && (ov > 0 || op > 0); pass++)
        for (int i = 0; i < n && (ov > 0 || op > 0); i++) {
            int line = gw_sh.prim_nv[i] & 0x80;
            if ((pass == 0) != (line != 0)) continue;
            *gw_sh.prim_z[i] = GW_W ? 0xF000 : 0x7FFF;
            ov -= gw_sh.prim_nv[i] & 0x7F; op--; dbg_drop++; EV('P', 0, 1);
        }
}
static uint32_t dbg_vtx_max, dbg_prim_max, dbg_ram_max, dbg_over;
GPU_HOT __attribute__((noinline)) static uint32_t *gxq_at(uint32_t id)
{
    if (__builtin_expect(gxq_p >= gxq_end, 0)) gxq_kick(-1);
    if (gxq_slot == 4) { if (gxq_hdr) *gxq_hdr = gxq_h; gxq_hdr = gxq_p++; gxq_h = 0; gxq_slot = 0; }
    gxq_h |= id << (8 * gxq_slot++);
    return gxq_p++;
}

static struct { const uint32_t *p; uint32_t n; } gch[8];
static volatile uint32_t gch_h, gch_t;
static void gch_go(void)
{
    uint32_t h = gch_h;
    if (h == gch_t) return;
    DMA_SRC(GXQ_DMA) = (uint32_t)gch[h & 7].p;
    DMA_DEST(GXQ_DMA) = (uint32_t)&GFX_FIFO;
    DMA_CR(GXQ_DMA) = DMA_FIFO | DMA_IRQ_REQ | gch[h & 7].n;
}
static void gch_irq(void) { gch_h++; gch_go(); }
__attribute__((noinline)) static void gch_poll(void)
{
    int ime = enterCriticalSection();
    if (!(DMA_CR(GXQ_DMA) & DMA_BUSY) && (REG_IF & IRQ_DMA1) && gch_h != gch_t) { REG_IF = IRQ_DMA1; gch_irq(); }
    leaveCriticalSection(ime);
}
static int gch_has(const uint32_t *lo, const uint32_t *hi)
{
    for (uint32_t i = gch_h; i != gch_t; i++) if (gch[i & 7].p >= lo && gch[i & 7].p < hi) return 1;
    return 0;
}
static void gch_wait_buf(const uint32_t *lo, const uint32_t *hi) { while (gch_has(lo, hi)) gch_poll(); }
__attribute__((noinline)) static void gch_add(const uint32_t *p, uint32_t n)
{
    if (!n) return;
    while (gch_t - gch_h >= 8) gch_poll();
    DC_FlushRange(p, n * 4);
    int ime = enterCriticalSection();
    gch[gch_t & 7].p = p; gch[gch_t & 7].n = n; gch_t++;
    if (gch_t - gch_h == 1) gch_go();
    leaveCriticalSection(ime);
}
#if T5_DIRECT
static void dq_chain(void);
#endif
static void gxq_kick2(int swap, int dq);
__attribute__((noinline)) static void gxq_kick(int swap) { gxq_kick2(swap, 0); }

static void swap_wait(void);
__attribute__((noinline)) static void gxq_kick2(int swap, int dq)
{
    swap_wait();
    if (swap >= 0 && !dq) *gxq_at(0x50) = (uint32_t)swap;
    if (gxq_hdr) *gxq_hdr = gxq_h;
    gxq_hdr = NULL;
    uint32_t *b = gxq_buf[gxq_cur];
    uint32_t words = (uint32_t)(gxq_p - b);
    extern uint32_t hw_sysclk(void);
    if (GFX_CONTROL & BIT(13)) { dbg_ram_max++; GFX_CONTROL |= BIT(13); EV('R', 0, 1); }
    gxq_words += words;
    gch_add(b, words);
#if T5_DIRECT
    if (dq) {
        static uint32_t sw[2][8] __attribute__((aligned(32)));
        dq_chain();
        if (swap >= 0) { sw[gxq_cur][0] = 0x50; sw[gxq_cur][1] = (uint32_t)swap; gch_add(sw[gxq_cur], 2); }
    }
#else
    (void)dq;
#endif
    gw_sh.st.prim_n = 0;
    gxq_cur ^= 1;
    uint32_t t0 = hw_sysclk();
    gch_wait_buf(gxq_buf[gxq_cur], gxq_buf[gxq_cur] + GXQ_WORDS);
    gxq_wait += hw_sysclk() - t0;
    gxq_p = gxq_buf[gxq_cur]; gxq_end = gxq_p + GXQ_WORDS - 8; gxq_slot = 4;
    gxq_tch = gxq_p;
}

#ifndef GXT_AB
#define GXT_AB 1
#endif
volatile int gxq_touch_on = GXT_AB;
static inline __attribute__((always_inline)) uint32_t *gxq_open(int n)
{
    if (gxq_hdr) { *gxq_hdr = gxq_h; gxq_hdr = NULL; }
    gxq_slot = 4;
    if (__builtin_expect(gxq_p + n >= gxq_end, 0)) gxq_kick(-1);
    if (gxq_touch_on) {
        uint32_t *e = gxq_p + n;
        if (gxq_tch < gxq_p) gxq_tch = (uint32_t *)((uintptr_t)gxq_p & ~31u);
        while (gxq_tch < e) { (void)*(volatile uint32_t *)gxq_tch; gxq_tch += 8; }
    }
    return gxq_p;
}
static inline __attribute__((always_inline)) void gxq_close(uint32_t *p) { gxq_p = p; }

static void gxq_sync(void)
{
    while (gch_h != gch_t) gch_poll();
    while (DMA_CR(GXQ_DMA) & DMA_BUSY) { }
    while (GFX_STATUS & BIT(27)) { }
}
#undef GFX_COLOR
#undef GFX_TEX_COORD
#undef GFX_POLY_FORMAT
#undef GFX_TEX_FORMAT
#undef GFX_PAL_FORMAT
#undef GFX_BEGIN
#undef GFX_END
#define GFX_COLOR (*gxq_at(0x20))
#define GFX_TEX_COORD (*gxq_at(0x22))
#define GFX_POLY_FORMAT (*gxq_at(0x29))
#define GFX_TEX_FORMAT (*gxq_at(0x2A))
#define GFX_PAL_FORMAT (*gxq_at(0x2B))
#define GFX_BEGIN (*gxq_at(0x40))
#define GFX_END gx_sink
#define GX_VTX_XY (*gxq_at(0x25))
#define GFX_VTX16_2(a, b) do { uint32_t *p_ = gxq_at(0x23); *p_ = (a); *gxq_p++ = (b); } while (0)
#endif
void gpu_gp0(uint32_t v);
static void frame_end(void);

volatile uint32_t gpu_bench10;

static uint32_t setup_key, cur_tex_param = 0xFFFFFFFF, cur_pal_off = 0xFFFFFFFF, cur_poly_fmt = 0xFFFFFFFF;

#define SETUP_N GW_SET_N
typedef GwSetup SetupEnt;
#define setup_tab (gw_sh.set)
#define setup_gen (gw_sh.set_gen)

#ifndef SET_DROP
#define SET_DROP 1
#endif
static void set_drop(int c0, int c1, uint32_t poff)
{
    uint32_t g = setup_gen;
    for (int i = 0; i < SETUP_N; i++) {
        SetupEnt *e = &setup_tab[i];
        if (e->gen != g) continue;
        int c = (int)((e->param & 0xFFFF) >> 9);
        if ((c >= c0 && c < c1) || (poff != 0xFFFFFFFFu && e->off == poff && (e->key & 0x180) < 0x100)) e->gen = 0;
    }
}
static uint32_t hot_pc[16], hot_n[16], hot_total;
static uint32_t gte_at_start[64], gte_top_op[6], gte_top_n[6];
static uint32_t top_disp[12], top_disp_n[12];

volatile uint32_t gpu_frames, gpu_prims, gpu_prims_frame, gpu_uploads, gpu_tex_builds;

static uint16_t *page[2][16];
static int page_fail;

static uint32_t blk_gen[32][16];
#ifndef FILL_MEMO
#define FILL_MEMO 1
#endif
#ifdef VLOG
volatile uint32_t vlog[4 + 64 * 4] = { 0x474F4C56u, 0x31303042u };
#endif
volatile uint32_t fill_inval, fill_skips, fill_n, fill_px, copy_n, copy_px, copy_skips, res_k[8], res_kn[8], copy_last[6];
static uint32_t page_allocs;
static uint16_t *page_get(int x, int y, int alloc)
{
    uint16_t **p = &page[(y >> 8) & 1][(x >> 6) & 15];
    if (!*p && alloc) {
        page_allocs++;
        *p = calloc(64 * 256, 2);
        if (!*p && !page_fail++) printf("gpu: out of memory for VRAM page\n");
    }
    return *p;
}
static void vram_put(int x, int y, uint16_t v)
{
    x &= 1023; y &= 511;
    uint16_t *p = page_get(x, y, 1);
    blk_gen[y >> 4][x >> 6]++;
    if (p) p[(y & 255) * 64 + (x & 63)] = v;
}
static uint16_t vram_get(int x, int y)
{
    x &= 1023; y &= 511;
    uint16_t *p = page_get(x, y, 0);
    return p ? p[(y & 255) * 64 + (x & 63)] : 0;
}

#define CELLS 128
#define UNIT 4096

typedef struct { int32_t key; uint32_t used, frame; uint8_t span, low; uint16_t vbox; uint8_t dirty; } cell_t;
static cell_t cells[CELLS];
volatile uint32_t gpu_tex_misses;

#define WCELL0 120
#define WHALF 16384

static uint32_t win_used_frame;
#ifdef MISS_CHECK
#define MISS_CELL (WCELL0 - 1)
static uint32_t miss_param;
static void miss_check_init(void)
{
    uint8_t m = VRAM_D_CR; VRAM_D_CR = VRAM_ENABLE | 0;
    uint16_t *d = (uint16_t *)(0x06800000 + (MISS_CELL >> 5) * 0x20000) + (MISS_CELL & 31) * (4096 / 2);
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) d[y * 8 + x] = ((x >> 2) ^ (y >> 2)) ? (0x8000 | 31 | 31 << 10) : (0x8000 | 31 << 5);
    VRAM_D_CR = m ? m : (VRAM_ENABLE | VRAM_D_TEXTURE_SLOT3);
    miss_param = ((uint32_t)(MISS_CELL * 4096) >> 3) | 7u << 26 | 1u << 16 | 1u << 17;
}
static int cell_ok(int i) { extern volatile uint32_t gpu_frames; return i != MISS_CELL && (i < WCELL0 || gpu_frames - win_used_frame > 2); }
#else

#define BLANK_CELL (WCELL0 - 1)
#ifndef TREE_ZERO0
#define TREE_ZERO0 0
#endif
extern volatile int panel_trees;
static uint32_t blank_param;
static void blank_init(void)
{
    uint8_t m = VRAM_D_CR; VRAM_D_CR = VRAM_ENABLE | 0;
    uint16_t *d = (uint16_t *)(0x06800000 + (BLANK_CELL >> 5) * 0x20000) + (BLANK_CELL & 31) * (4096 / 2);
    for (int i = 0; i < 64; i++) d[i] = 0x0000;
    VRAM_D_CR = m ? m : (VRAM_ENABLE | VRAM_D_TEXTURE_SLOT3);
    blank_param = ((uint32_t)(BLANK_CELL * 4096) >> 3) | 7u << 26 | 1u << 16 | 1u << 17;
}
static int cell_ok(int i) { extern volatile uint32_t gpu_frames; return i != BLANK_CELL && (i < WCELL0 || gpu_frames - win_used_frame > 2); }
#endif
static uint32_t tex_clock;
static uint32_t tex_fail_frame; static int tex_fail_n[4];

#ifndef TEX_HALF
#define TEX_HALF 1
#endif

#ifndef TEX_INPLACE
#define TEX_INPLACE 1
#endif

#ifndef TEX_RSHIFT
#define TEX_RSHIFT 2
#endif
#define TEX_RD (256 >> TEX_RSHIFT)
volatile uint32_t tex_model_pages;
static uint32_t tex_full_pages;
static inline int tex_full(int tpage) { return (int)((tex_full_pages >> (tpage & 31)) & 1); }

static int tex_race; static uint32_t tex_spr_pages;
static inline int tex_key_full(int tpage, uint32_t clut)
{
    if (!tex_race) return 1;
#ifndef SPR_FULL
#define SPR_FULL 1
#endif
    if (SPR_FULL && ((tex_spr_pages >> (tpage & 31)) & 1)) return 1;
#ifdef CAR_ALL_FULL
    (void)clut; return tex_full(tpage);
#else
    extern uint32_t pl_key[], pl_n;
    uint32_t key = (uint32_t)(tpage & 31) | (clut & 0xFFFF) << 8;
    for (uint32_t i = 0; i < pl_n; i++) if (pl_key[i] == key) return 1;
    return 0;
#endif
}
static uint32_t tex_rm_idle = 8;
static int tex_req_low;
static int tex_req_hi;

static volatile uint8_t *bank_cr(int cell)
{
    static volatile uint8_t *const cr[4] = { &VRAM_A_CR, &VRAM_B_CR, &VRAM_C_CR, &VRAM_D_CR };
    return cr[cell >> 5];
}
static uint16_t *bank_lcd(int cell) { return (uint16_t *)(0x06800000 + (cell >> 5) * 0x20000); }
static uint8_t bank_tex_mode(int cell)
{
    static const uint8_t m[4] = { VRAM_A_TEXTURE_SLOT0, VRAM_B_TEXTURE_SLOT1, VRAM_C_TEXTURE_SLOT2, VRAM_D_TEXTURE_SLOT3 };
    return m[cell >> 5];
}
static uint16_t *unit_lcd(int cell) { return bank_lcd(cell) + (cell & 31) * (UNIT / 2); }

#ifndef VSTAGE_AB
#define VSTAGE_AB 1
#endif
#ifndef VST_PAL
#define VST_PAL 1
#endif
#ifndef VST_RMDIRECT
#define VST_RMDIRECT 1
#endif
#define VST_BYTES (256 * 1024)
#define VST_JOBS 512
#define VST_CHUNK 8192
#define VST_LAST 205
static uint8_t vst_buf[VST_BYTES] __attribute__((aligned(32)));
static struct { uint8_t *dst; const uint8_t *src; uint32_t len; volatile uint8_t *cr; } vst_job[VST_JOBS];
static volatile uint32_t vst_n, vst_done, vst_commit;
static uint32_t vst_used;
volatile uint32_t vst_late;
volatile uint32_t vst_waits;
static void vst_wait_all(void)
{
    vst_commit = vst_n;
    while (vst_done != vst_commit) swiWaitForVBlank();
}
static void *vst_alloc(uint32_t len)
{
    if (vst_done == vst_n) {
        int ime = enterCriticalSection();
        if (vst_done == vst_n) { vst_n = vst_done = vst_commit = 0; vst_used = 0; }
        leaveCriticalSection(ime);
    }
    uint32_t jobs = (len + VST_CHUNK - 1) / VST_CHUNK;
    if (vst_used + len > VST_BYTES || vst_n + jobs > VST_JOBS) {
        vst_wait_all();
        int ime = enterCriticalSection();
        vst_n = vst_done = vst_commit = 0; vst_used = 0;
        leaveCriticalSection(ime);
    }
    void *p = vst_buf + vst_used;
    vst_used = (vst_used + len + 31) & ~31u;
    return p;
}
static void vst_add(void *dst, const void *src, uint32_t len, volatile uint8_t *cr)
{
    DC_FlushRange(src, len);
    for (uint32_t o = 0; o < len; o += VST_CHUNK) {
        uint32_t n = vst_n;
        vst_job[n].dst = (uint8_t *)dst + o; vst_job[n].src = (const uint8_t *)src + o;
        vst_job[n].len = len - o < VST_CHUNK ? len - o : VST_CHUNK; vst_job[n].cr = cr;
        vst_n = n + 1;
    }
}

#ifndef SWAP_DEFER
#define SWAP_DEFER 1
#endif
static volatile int32_t swap_defer = -1;
static uint32_t swap_words[2] __attribute__((aligned(32)));
static void gch_add(const uint32_t *p, uint32_t n);
static void swap_issue(void)
{
    swap_words[0] = 0x50; swap_words[1] = (uint32_t)swap_defer;
    swap_defer = -1;
    gch_add(swap_words, 2);
}
void gpu_vst_vblank(void)
{
    uint32_t i = vst_done, c = vst_commit;
    while (i < c) {
        if (REG_VCOUNT < 192 || REG_VCOUNT > VST_LAST) { vst_late++; break; }
        volatile uint8_t *cr = vst_job[i].cr;
        uint8_t m = *cr;
        *cr = VRAM_ENABLE | 0;
        memcpy(vst_job[i].dst, vst_job[i].src, vst_job[i].len);
        *cr = m;
        vst_done = ++i;
    }
    if (swap_defer >= 0 && vst_done == vst_commit) swap_issue();
}
static void swap_wait(void)
{
    while (swap_defer >= 0) {
        if (REG_IME) swiWaitForVBlank();
        else { while (REG_VCOUNT < 192 || REG_VCOUNT > VST_LAST) { } gpu_vst_vblank(); }
    }
}

#ifndef WIN_GUARD
#define WIN_GUARD 1
#endif
static struct { uint32_t key, gen, param, hgen; uint8_t half; } wmap[128];
static uint32_t wgen = 1, whalf, wnext, wgen_h[2] = { 1, 1 }, whalf_used[2];volatile uint32_t gpu_win_builds, gpu_win_guard;
static inline int wmap_ok(int i) { return wmap[i].gen == wgen && (!WIN_GUARD || wmap[i].hgen == wgen_h[wmap[i].half]); }

GPU_NW static uint32_t wtex_get(uint32_t tpage, int depth, uint32_t wkey)
{
    if (depth > 2) depth = 2;
    uint32_t key = (wkey & 0x803FFFFFu) | (tpage & 31) << 22 | (uint32_t)depth << 27;
    uint32_t h = (key * 2654435761u) >> 25, p;
    for (p = 0; p < 128; p++, h = (h + 1) & 127) {
        if (!wmap_ok((int)h)) break;
        if (wmap[h].key == key) { extern volatile uint32_t gpu_frames; win_used_frame = gpu_frames; whalf_used[wmap[h].half] = gpu_frames; return wmap[h].param; }
    }
    uint32_t lw = (wkey >> 16) & 7, lh = (wkey >> 19) & 7, W = 8u << lw, H = 8u << lh;
    uint32_t X = wkey & 0xFF, Y = (wkey >> 8) & 0xFF;
    uint32_t hpr = W >> (2 - depth);
    uint32_t bytes = (hpr * H * 2 + 7) & ~7u;
    if (bytes > WHALF) return 0;
    {
        extern volatile uint32_t gpu_frames;
        win_used_frame = gpu_frames;
        int lent = 0;
        for (int j = 0; j < CELLS; j++)
            if (cells[j].key >= 0 && j + cells[j].span > WCELL0) {
                if (cells[j].frame + 1 >= gpu_frames && cells[j].frame) return 0;
                cells[j].key = -1; lent = 1;
            }
        if (lent) setup_gen++;
    }
    if (p == 128 || wnext + bytes > WHALF) {
        extern volatile uint32_t gpu_frames;
        if (WIN_GUARD) {
            if (whalf_used[whalf ^ 1] == gpu_frames && wnext < WHALF) { gpu_win_guard++; return 0; }
            whalf ^= 1; wnext = 0; wgen_h[whalf]++; setup_gen++;
            if (p == 128) wgen++;
        }
        else { whalf ^= 1; wnext = 0; wgen++; setup_gen++; }
        h = (key * 2654435761u) >> 25;
        for (p = 0; p < 128 && wmap_ok((int)h); p++) h = (h + 1) & 127;
        if (p == 128) return 0;
    }
    volatile uint8_t *cr = bank_cr(WCELL0);
    uint8_t mode = 0;
    uint16_t *real = (uint16_t *)((uint8_t *)unit_lcd(WCELL0) + whalf * WHALF + wnext), *dst;
    if (VSTAGE_AB) dst = vst_alloc(bytes);
    else { mode = *cr; *cr = VRAM_ENABLE | 0; dst = real; }
    int bx = (int)(tpage & 15) * 64 + (int)(X >> (2 - depth)), by = (int)(tpage >> 4 & 1) * 256 + (int)Y;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t i = 0; i < hpr; ) {
            int px = (bx + (int)i) & 1023, n = 64 - (px & 63);
            if (n > (int)(hpr - i)) n = (int)(hpr - i);
            const uint16_t *pg = page_get(px, by + (int)y, 0);
            uint16_t *d = dst + y * hpr + i;
            if (!pg) { for (int k = 0; k < n; k++) d[k] = 0; }
            else {
                pg += ((by + (int)y) & 255) * 64 + (px & 63);
                if (depth == 2) for (int k = 0; k < n; k++) d[k] = pg[k] ? (uint16_t)(pg[k] | 0x8000) : 0;
                else for (int k = 0; k < n; k++) d[k] = pg[k];
            }
            i += (uint32_t)n;
        }
    if (VSTAGE_AB) vst_add(real, dst, bytes, cr);
    else *cr = mode ? mode : (uint8_t)(VRAM_ENABLE | bank_tex_mode(WCELL0));
    uint32_t fmt = depth == 0 ? 3 : depth == 1 ? 4 : 7;
    uint32_t param = ((WCELL0 * UNIT + whalf * WHALF + wnext) >> 3) | lw << 20 | lh << 23 | fmt << 26 | 1u << 16 | 1u << 17;
    wnext += bytes;
    wmap[h].key = key; wmap[h].gen = wgen; wmap[h].param = param;
    wmap[h].half = (uint8_t)whalf; wmap[h].hgen = wgen_h[whalf];
    { extern volatile uint32_t gpu_frames; whalf_used[whalf] = gpu_frames; }
    gpu_win_builds++;
    return param;
}
#define ZU_N 64
static struct { uint32_t key; uint16_t band; uint8_t ok, used; } zu[ZU_N];
static void tex_invalidate_rect(int x, int y, int w, int h)
{

    setup_key = 0; cur_tex_param = 0xFFFFFFFF; cur_pal_off = 0xFFFFFFFF; cur_poly_fmt = 0xFFFFFFFF;
    tex_fail_frame = 0;
    for (int i = 0; i < SETUP_N; i++) {
        SetupEnt *e = &setup_tab[i];
        if (e->gen != setup_gen) continue;
        int tp = (int)(e->key & 31), d = (int)((e->key >> 7) & 3);
        int tx = (tp & 15) * 64, ty = (tp >> 4) * 256, tw = 64 << (d > 2 ? 2 : d);
        int c = (int)((e->key >> 9) & 0x7FFF), cx = (c & 0x3F) * 16, cy = (c >> 6) & 0x1FF, cw = d ? 256 : 16;
        if ((x < tx + tw && tx < x + w && y < ty + 256 && ty < y + h) ||
            (d < 2 && x < cx + cw && cx < x + w && y <= cy && cy < y + h)) e->gen = 0;
    }
    for (int i = 0; i < 128; i++) {
        uint32_t k = wmap[i].key;
        if (!wmap_ok(i)) continue;
        int d = (int)(k >> 27) & 3, tp = (int)(k >> 22) & 31;
        int tx = (tp & 15) * 64 + (int)((k & 0xFF) >> (2 - d)), tw = (8 << ((k >> 16) & 7)) >> (2 - d);
        int ty = (tp >> 4) * 256 + (int)((k >> 8) & 0xFF), th = 8 << ((k >> 19) & 7);
        if (x < tx + tw && tx < x + w && y < ty + th && ty < y + h) wmap[i].gen = 0;
    }
    for (int i = 0; i < ZU_N; i++) {
        if (!zu[i].ok) continue;
        int tp = (int)(zu[i].key & 31), d = (int)((zu[i].key >> 5) & 3);
        int tx = (tp & 15) * 64, ty = (tp >> 4) * 256, tw = 64 << d;
        if (x < tx + tw && tx < x + w && y < ty + 256 && ty < y + h) zu[i].ok = 0;
    }
    for (int i = 0; i < CELLS; i++) {
        if (cells[i].key < 0) continue;
        int tp = cells[i].key & 31, depth = (cells[i].key >> 5) & 3;
        int tx = (tp & 15) * 64, ty = (tp >> 4) * 256, tw = depth == 3 ? 64 : 64 << depth, th = 256;
        int c = cells[i].key >> 7, cx = (c & 0x3F) * 16, cy = (c >> 6) & 0x1FF;
        if (depth == 3) { ty += cells[i].vbox & 0xFF; th = 8 << ((cells[i].vbox >> 8) & 7); }
        if (depth == 0) { ty += cells[i].vbox & 0xFF; th = 32 << ((cells[i].vbox >> 8) & 3); }
        if ((x < tx + tw && tx < x + w && y < ty + th && ty < y + h) ||
            (depth == 3 && x < cx + 16 && cx < x + w && y <= cy && cy < y + h)) {
            if (TEX_INPLACE) cells[i].dirty = 1; else cells[i].key = -1;
        }
    }
}

static inline uint32_t atex_alpha(uint16_t c);

#ifndef ZFIX_AB
#define ZFIX_AB 1
#endif
#ifndef ZF_WAIT
#define ZF_WAIT 8
#endif
volatile uint32_t gpu_zfix_tex, gpu_zfix_pal, gpu_zfix_fall;
#ifdef A7LOG
uint32_t a7p[4];
uint32_t a7r[3];
uint32_t a7f[3];
uint32_t a7l[8];
#endif
#ifdef OT_LOG
uint32_t ot_draw[8], ot_draw_n, ot_seq[8], ot_seq_n, ot_clr[8][2], ot_clr_n;
#endif
#ifdef FARCAP
volatile int32_t far_cap = 448;
#ifndef FADE0
#define FADE0 1
#endif
volatile int32_t fade_on = FADE0, fade_pct = 25;
#ifndef SC_BOOST
#define SC_BOOST 0
#endif
int sc_boost;
#ifndef FAR_FIX0
#define FAR_FIX0 256
#endif
volatile int32_t far_fix = FAR_FIX0;
#endif
static const uint8_t *tex_rmap;
static uint32_t tex_rkey;
GPU_NW static int clut_remap(uint32_t clut, int depth, uint8_t *r)
{
    if (!ZFIX_AB) return 0;
    int x = (int)(clut & 0x3F) * 16, y = (int)(clut >> 6) & 0x1FF, n = depth ? 256 : 16, k0 = -1;
    uint16_t c[256];
    for (int i = 0; i < n; i += 16) {
        int xx = (x + i) & 1023;
        const uint16_t *p = page_get(xx, y, 0);
        if (p) memcpy(&c[i], p + (y & 255) * 64 + (xx & 63), 32); else memset(&c[i], 0, 32);
    }
    for (int i = 1; i < n; i++) if (c[i] == 0) { k0 = i; break; }
    if (k0 < 0) return 0;
    uint32_t h = 0;
    for (int i = 0; i < n; i++) {
        int z = c[i] == 0;
        r[i] = z ? 0 : (uint8_t)i;
        if (z) h = depth ? (h ^ (uint32_t)i) * 0x9E3779B1u : h | 1u << i;
    }
    if (c[0]) r[0] = (uint8_t)k0;

    tex_rkey = depth ? (h >> 16 ^ h) & 0xFFFF : h & 0xFFFF;
    return 1;
}

volatile uint32_t gpu_zscan;
GPU_NW static int zero_used(int tpage, int depth, uint32_t band, const uint8_t *r)
{
    uint32_t key = (uint32_t)(tpage & 31) | (uint32_t)depth << 5 | tex_rkey << 7;
    if (depth) band = 0;
    unsigned s = (key * 2654435761u ^ band * 40503u) >> 26;
    if (zu[s].ok && zu[s].key == key && zu[s].band == band) return zu[s].used;
    gpu_zscan++;
    int bx = (tpage & 15) * 64, by = (tpage >> 4 & 1) * 256, used = 0;
    if (depth == 0) {
        uint32_t zm = 0;
        for (int i = 1; i < 16; i++) if (!r[i]) zm |= 1u << i;
        int Y = (int)(band & 0xFF), H = 32 << ((band >> 8) & 3);
        for (int v = Y; v < Y + H && v < 256 && !used; v++) {
            uint16_t *p = page_get(bx, by + v, 0);
            if (!p) continue;
            p += v * 64;
            for (int k = 0; k < 64; k++) {
                uint32_t q = p[k];
                if ((zm >> (q & 15) | zm >> (q >> 4 & 15) | zm >> (q >> 8 & 15) | zm >> (q >> 12)) & 1) { used = 1; break; }
            }
        }
    }
    else
        for (int y = 0; y < 256 && !used; y++)
            for (int part = 0; part < 2 && !used; part++) {
                uint16_t *p = page_get(bx + part * 64, by + y, 0);
                if (!p) continue;
                p += y * 64;
                for (int k = 0; k < 64; k++) {
                    uint32_t q = p[k], a = q & 255, b = q >> 8;
                    if ((a && !r[a]) || (b && !r[b])) { used = 1; break; }
                }
            }
    zu[s].key = key; zu[s].band = (uint16_t)band; zu[s].ok = 1; zu[s].used = (uint8_t)used;
    return used;
}

#ifdef TP_STAT
volatile uint32_t tp_stat[8] = { 0x54535054u, 0x31544154u };
#endif
GPU_NW static int tex_get(int tpage, int depth, uint32_t clut, uint32_t vbox, uint32_t *vb_out)
{
#ifdef TP_STAT
    if (depth != 3) tp_stat[4] |= 1u << (tpage & 31);
#endif
    extern volatile uint32_t gpu_frames;
    int add = depth == 3;
    if (depth > 2 && !add) depth = 2;
    if (!add && depth) vbox = 0;
    const uint8_t *rm = (!add && depth < 2) ? tex_rmap : NULL;
    int full = !TEX_HALF || add || tex_key_full(tpage, clut);
    if (!full && depth == 0) vbox = 0x300;
    int Y = (int)(vbox & 0xFF), H = add ? 8 << ((vbox >> 8) & 7) : 32 << ((vbox >> 8) & 3);
    int key = (tpage & 31) | depth << 5 | (add ? (int)(clut & 0x7FFF) << 7 : 0) | (rm ? (int)tex_rkey << 7 | 1 << 23 : 0) | (full ? 0 : 1 << 24);
    int n = add ? (H >= 32 ? H / 16 : 1) : !full ? (((TEX_RD * TEX_RD / 2) << depth) + UNIT - 1) / UNIT : depth ? 16 << (depth - 1) : H / 32;
    if (vb_out) *vb_out = vbox;

#ifndef ADD_BLOCK
#define ADD_BLOCK 120
#endif
    static uint32_t add_block;
    if (add && gpu_frames < add_block) return -1;
    tex_clock++;

    int best = -1; uint32_t best_age = 0;
    static int8_t khint[64];
    unsigned kh = ((uint32_t)key * 2654435761u ^ vbox * 40503u) >> 26;
    for (int j = -1; j < CELLS; j++) {
        int i = j < 0 ? khint[kh] : j;
        if (i < 0 || cells[i].key != key) continue;
        int hit = cells[i].vbox == vbox;
        if (!hit && !add && depth == 0) {
            int a2 = cells[i].vbox & 0xFF, h2 = 32 << ((cells[i].vbox >> 8) & 3);
            hit = a2 <= Y && Y + H <= a2 + h2;
        }
        if (hit) {
            if (tex_req_hi) cells[i].low = 2;
            else if (!tex_req_low && cells[i].low == 1) cells[i].low = 0;
            for (int k = 0; k < cells[i].span; k++) { cells[i + k].used = tex_clock; cells[i + k].frame = gpu_frames; }
            if (vb_out) *vb_out = cells[i].vbox;
            khint[kh] = (int8_t)i;
            if (!cells[i].dirty) return i;

            best = i; n = cells[i].span; vbox = cells[i].vbox;
            Y = (int)(vbox & 0xFF); H = add ? 8 << ((vbox >> 8) & 7) : 32 << ((vbox >> 8) & 3);
            goto build;
        }
    }

    int cls = add ? 3 : tex_req_hi ? 2 : tex_req_low ? 1 : 0;
    if (tex_fail_frame != gpu_frames) { tex_fail_frame = gpu_frames; for (int c = 0; c < 4; c++) tex_fail_n[c] = 0x7FFF; }
    if (n >= tex_fail_n[cls]) {
        if (!add && !rm) { gpu_tex_misses++; add_block = gpu_frames + ADD_BLOCK; }
        return -1;
    }
    static int8_t headof[CELLS];
    memset(headof, -1, sizeof headof);
    for (int j = 0; j < CELLS; j++) if (cells[j].key >= 0) for (int k = 0; k < cells[j].span && j + k < CELLS; k++) headof[j + k] = (int8_t)j;
    for (int pass = 0; pass < (add || tex_req_low ? 1 : tex_req_hi ? 3 : 2) && best < 0; pass++)
    for (int i = 0; i < CELLS; i += n) {
        if ((i & 31) + n > 32) continue;
        {
            int ok = 1;
            for (int k = 0; k < n && ok; k++) ok = cell_ok(i + k);
            if (!ok) continue;
        }
        uint32_t newest = 0; int any = 0, busy = 0;
        for (int k = 0; k < n; k++) {
            if (rm && cells[i + k].frame + tex_rm_idle >= gpu_frames && cells[i + k].frame) { busy = 1; break; }
            if (cells[i + k].frame + 1 >= gpu_frames && cells[i + k].frame) {

                int head = headof[i + k];
                if (add || cells[i + k].frame == gpu_frames || (head < 0 || (((cells[head].key >> 5) & 3) != 3 && !(pass == 1 && cells[head].low == 1) && !(pass == 2 && cells[head].low != 2)))) { busy = 1; break; }
            }
            if (cells[i + k].key >= 0) { any = 1; if (cells[i + k].used > newest) newest = cells[i + k].used; }
        }
        if (busy) continue;
        uint32_t age = any ? tex_clock - newest : 0xFFFFFFFF;
        if (best < 0 || age > best_age) { best = i; best_age = age; }
    }
    if (best < 0) {
        if (!add && !rm) { gpu_tex_misses++; add_block = gpu_frames + ADD_BLOCK; }
        if (n < tex_fail_n[cls]) tex_fail_n[cls] = n;
        return -1;
    }
    if (add) {
        int busy = 0;
        for (int k = 0; k < CELLS; k++) if (cell_ok(k) && cells[k].frame + 1 >= gpu_frames && cells[k].frame) busy++;
        if (busy + n + 16 > WCELL0) return -1;
    }
    if (SET_DROP) {
        int lo = best;
        for (int j = 0; j < best; j++) if (cells[j].key >= 0 && j + cells[j].span > best && j < lo) lo = j;
        set_drop(lo, best + n, 0xFFFFFFFFu);
    }
    for (int j = 0; j < CELLS; j++)
        if (cells[j].key >= 0 && j < best + n && j + cells[j].span > best) cells[j].key = -1;
    for (int k = 0; k < n; k++) { cells[best + k].key = -1; cells[best + k].frame = gpu_frames; }
    cells[best].span = (uint8_t)n;
    if (!SET_DROP) setup_gen++;
    if (best + n > WCELL0) { wgen++; wnext = WHALF; }
    cells[best].vbox = (uint16_t)vbox;
    cells[best].low = (uint8_t)(tex_req_hi ? 2 : tex_req_low);
build: ;
    cells[best].dirty = 0;

    volatile uint8_t *cr = bank_cr(best);
    uint8_t mode = 0;
    uint16_t *real = unit_lcd(best), *dst;
    if (VSTAGE_AB) dst = vst_alloc((uint32_t)n * UNIT);
    else { mode = *cr; *cr = VRAM_ENABLE | 0; dst = real; }
    int bx = (tpage & 15) * 64, by = (tpage >> 4 & 1) * 256;
    if (add) {
        uint8_t a3[16];
        int cx = (int)(clut & 0x3F) * 16, cy = (int)(clut >> 6) & 0x1FF;
        for (int i = 0; i < 16; i++) a3[i] = (uint8_t)(i | atex_alpha(vram_get(cx + i, cy)) << 5);
        for (int y = 0; y < H; y++) {
            uint16_t *src = page_get(bx, by + Y + y, 0), *d = dst + y * 128;
            if (!src) { memset(d, 0, 256); continue; }
            src += ((Y + y) & 255) * 64;
            for (int k = 0; k < 64; k++) {
                uint32_t s = src[k];
                d[2 * k] = (uint16_t)(a3[s & 15] | a3[s >> 4 & 15] << 8);
                d[2 * k + 1] = (uint16_t)(a3[s >> 8 & 15] | a3[s >> 12] << 8);
            }
        }
    }
    else if (!full && TEX_RSHIFT != 1) {
        const int st = 1 << TEX_RSHIFT;
        for (int y = 0; y < TEX_RD; y++) {
            uint16_t *sp[4];
            for (int part = 0; part < (1 << depth); part++) { sp[part] = page_get(bx + part * 64, by + y * st, 0); if (sp[part]) sp[part] += ((y * st) & 255) * 64; }
            uint16_t *d = dst + y * ((TEX_RD / 4) << depth);
            for (int k = 0; k < ((TEX_RD / 4) << depth); k++) {
                uint32_t o = 0;
                if (depth == 0) for (int j = 0; j < 4; j++) {
                    uint32_t u = (uint32_t)(4 * k + j) * st, s = sp[0] ? (sp[0][u >> 2] >> ((u & 3) * 4)) & 15 : 0;
                    o |= (rm ? rm[s] : s) << (4 * j);
                }
                else if (depth == 1) for (int j = 0; j < 2; j++) {
                    uint32_t u = (uint32_t)(2 * k + j) * st, h = u >> 1;
                    uint16_t *p = sp[h >> 6];
                    uint32_t s = p ? (p[h & 63] >> ((u & 1) * 8)) & 255 : 0;
                    o |= (rm ? rm[s] : s) << (8 * j);
                }
                else { uint32_t u = (uint32_t)k * st; uint16_t *p = sp[u >> 6]; uint32_t s = p ? p[u & 63] : 0; o = s ? (s | 0x8000) : 0; }
                d[k] = (uint16_t)o;
            }
        }
    }
    else if (!full) {
        int parts = 1 << depth;
        for (int y = 0; y < 128; y++) {
            uint16_t *d = dst + y * (depth == 2 ? 128 : 32 << depth);
            for (int part = 0; part < parts; part++) {
                uint16_t *src = page_get(bx + part * 64, by + 2 * y, 0);
                uint16_t *dd = d + part * 32;
                if (!src) { memset(dd, 0, 64); continue; }
                src += 2 * y * 64;
                if (depth == 0) for (int k = 0; k < 32; k++) {
                    uint32_t s0 = src[2 * k], s1 = src[2 * k + 1];
                    uint32_t a = s0 & 15, b = s0 >> 8 & 15, e = s1 & 15, f = s1 >> 8 & 15;
                    if (rm) { a = rm[a]; b = rm[b]; e = rm[e]; f = rm[f]; }
                    dd[k] = (uint16_t)(a | b << 4 | e << 8 | f << 12);
                }
                else if (depth == 1) for (int k = 0; k < 32; k++) {
                    uint32_t a = src[2 * k] & 255, b = src[2 * k + 1] & 255;
                    if (rm) { a = rm[a]; b = rm[b]; }
                    dd[k] = (uint16_t)(a | b << 8);
                }
                else for (int k = 0; k < 32; k++) { uint32_t s = src[2 * k]; dd[k] = s ? (uint16_t)(s | 0x8000) : 0; }
            }
        }
    }
    else if (depth == 0)
        for (int v = Y; v < Y + H && v < 256; v++) {
            uint16_t *src = page_get(bx, by + v, 0), *d = dst + (v & (H - 1)) * 64;
            if (!src) { memset(d, 0, 128); continue; }
            if (rm) { src += v * 64; for (int k = 0; k < 64; k++) { uint32_t s = src[k]; d[k] = (uint16_t)(rm[s & 15] | rm[s >> 4 & 15] << 4 | rm[s >> 8 & 15] << 8 | rm[s >> 12] << 12); } }
            else memcpy(d, src + v * 64, 128);
        }
    else {
        int parts = 1 << depth;
        for (int y = 0; y < 256; y++)
            for (int part = 0; part < parts; part++) {
                uint16_t *src = page_get(bx + part * 64, by + y, 0);
                uint16_t *d = dst + y * 64 * parts + part * 64;
                if (!src) { memset(d, 0, 128); continue; }
                src += y * 64;
                if (depth < 2 && rm) for (int k = 0; k < 64; k++) { uint32_t s = src[k]; d[k] = (uint16_t)(rm[s & 255] | rm[s >> 8] << 8); }
                else if (depth < 2) memcpy(d, src, 128);
                else for (int k = 0; k < 64; k++) d[k] = src[k] ? (src[k] | 0x8000) : 0;
            }
    }
    if (VSTAGE_AB) vst_add(real, dst, (uint32_t)n * UNIT, cr);
    else *cr = mode ? mode : (VRAM_ENABLE | bank_tex_mode(best));
    cells[best].key = key;
    cells[best].used = tex_clock;
    gpu_tex_builds++;
    if (rm) gpu_zfix_tex++;
    return best;
}

#define PSLOT4 1536
#define PSLOT8 32
#define PMAP 4096
static struct { int32_t key; uint32_t frame; uint8_t zero0; } pslot[PSLOT4 + PSLOT8];
static uint16_t pmap[PMAP];
static uint32_t pmap_ins, pclock4, pclock8;
volatile uint32_t gpu_pal_uploads, gpu_pal_full;
static void pal_invalidate_rows(int y, int h)
{
    for (int i = 0; i < PSLOT4 + PSLOT8; i++) {
        int row = (pslot[i].key >> 6) & 0x1FF;
        if (pslot[i].key >= 0 && row >= y && row < y + h) pslot[i].key = -1;
    }
}
static uint32_t pal_off(int s) { return s < PSLOT4 ? (uint32_t)s * 32 : 49152 + (uint32_t)(s - PSLOT4) * 512; }
static void pal_touch(uint32_t off)
{
    int s = off < 49152 ? (int)(off >> 5) : PSLOT4 + (int)((off - 49152) >> 9);
    pslot[s].frame = gpu_frames;
}

static inline uint16_t add_norm(uint16_t c)
{
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, m = r > g ? r : g;
    m = m > b ? m : b;
    if (!(c & 0x8000) || !m) return c;
    return (uint16_t)(r * 31 / m | (g * 31 / m) << 5 | (b * 31 / m) << 10);
}
static inline uint32_t atex_alpha(uint16_t c)
{
    if (!c) return 0;
    if (!(c & 0x8000)) return 7;
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, m = r > g ? r : g;
    m = m > b ? m : b;
    return (uint32_t)(m * 7 + 15) / 31;
}

GPU_NW static uint32_t pal_get_(uint32_t clut, int depth, int *zero0, const uint8_t *rm, uint32_t pk);
static uint32_t pal_get(uint32_t clut, int depth, int *zero0) { return pal_get_(clut, depth, zero0, NULL, 0); }
GPU_NW static uint32_t pal_get_(uint32_t clut, int depth, int *zero0, const uint8_t *rm, uint32_t pk)
{
    extern volatile uint32_t gpu_frames;
    int x = (clut & 0x3F) * 16, y = (clut >> 6) & 0x1FF;
    int add = depth == 3;
    if (add) depth = 0;
    int32_t key = (depth ? 0x10000 : 0) | (add ? 0x20000 : 0) | (rm ? 0x40000 | (int32_t)(pk & 0xFF) << 19 : 0) | (y << 6) | (clut & 0x3F);
    uint32_t h = ((uint32_t)key * 2654435761u) >> 20;
    for (int probe = 0; probe < PMAP && pmap[h]; probe++, h = (h + 1) & (PMAP - 1)) {
        int s = pmap[h] - 1;
        if (pslot[s].key == key) { pslot[s].frame = gpu_frames; *zero0 = pslot[s].zero0; return pal_off(s); }
    }
    if (pmap_ins >= PMAP / 2) {
        memset(pmap, 0, sizeof pmap); pmap_ins = 0;
        for (int s = 0; s < PSLOT4 + PSLOT8; s++) if (pslot[s].key >= 0) {
            uint32_t g = ((uint32_t)pslot[s].key * 2654435761u) >> 20;
            while (pmap[g]) g = (g + 1) & (PMAP - 1);
            pmap[g] = (uint16_t)(s + 1); pmap_ins++;
        }
        h = ((uint32_t)key * 2654435761u) >> 20;
        while (pmap[h]) h = (h + 1) & (PMAP - 1);
    }

    int s = -1, n = depth ? PSLOT8 : PSLOT4, base = depth ? PSLOT4 : 0;
    uint32_t *clk = depth ? &pclock8 : &pclock4;
    for (int k = 0; k < n; k++) {
        int c = base + (int)((*clk + (uint32_t)k) % (uint32_t)n);
        if (pslot[c].key < 0 || pslot[c].frame + 1 < gpu_frames) { s = c; *clk = (uint32_t)(c - base + 1); break; }
    }
    if (s < 0) { gpu_pal_full++; s = base + (int)(*clk % (uint32_t)n); }
    if (pslot[s].key >= 0) {
        if (SET_DROP) set_drop(0, 0, pal_off(s));
        else setup_gen++;
    }
    uint32_t off = pal_off(s);
    int colors = depth ? 256 : 16;
    uint8_t mode = 0;
    uint16_t *real = (uint16_t *)(0x06880000 + off), *d;
    if (VSTAGE_AB && VST_PAL) d = vst_alloc((uint32_t)colors * 2);
    else { mode = VRAM_E_CR; VRAM_E_CR = VRAM_ENABLE | 0; d = real; }
    for (int i = 0; i < colors; ) {
        int px = (x + i) & 1023, nn = 64 - (px & 63);
        if (nn > colors - i) nn = colors - i;
        uint16_t *pg = page_get(px, y, 0);
        if (pg) memcpy(d + i, pg + (y & 255) * 64 + (px & 63), nn * 2);
        else memset(d + i, 0, nn * 2);
        i += nn;
    }
    if (add) for (int i = 0; i < 16; i++) d[i] = add_norm(d[i]);
    if (rm) {
        static uint16_t tmp[256];
        memcpy(tmp, d, colors * 2);
        for (int i = 0; i < colors; i++) d[i] = 0;
        for (int i = 0; i < colors; i++) if (tmp[i]) d[rm[i]] = tmp[i];
        gpu_zfix_pal++;
    }
    int z0 = rm ? d[0] == 0 : vram_get(x, y) == 0;
    if (VSTAGE_AB && VST_PAL) vst_add(real, d, (uint32_t)colors * 2, &VRAM_E_CR);
    if (!(VSTAGE_AB && VST_PAL)) VRAM_E_CR = mode ? mode : (VRAM_ENABLE | VRAM_E_TEX_PALETTE);
    gpu_pal_uploads++;
    *zero0 = z0;
    pslot[s].key = key; pslot[s].frame = gpu_frames; pslot[s].zero0 = (uint8_t)*zero0;
    pmap[h] = (uint16_t)(s + 1); pmap_ins++;
    return off;
}

#ifndef ADD_AB
#define ADD_AB 1
#endif
volatile int add_tex_on = ADD_AB;

static struct { uint32_t key, vbox; } aband[16];
static uint32_t aband_next;
static uint32_t band_union(uint32_t a, uint32_t b)
{
    uint32_t la = (a >> 8) & 7, lb = (b >> 8) & 7, ya = a & 0xFF, yb = b & 0xFF;
    uint32_t lo = ya < yb ? ya : yb, ea = ya + (8u << la), eb = yb + (8u << lb), hi = (ea > eb ? ea : eb) - 1, l = 0;
    while (l < 5 && (lo >> (3 + l)) != (hi >> (3 + l))) l++;
    return (lo & ~((8u << l) - 1)) | l << 8;
}
GPU_NW static uint32_t atex_param(uint32_t tpage, uint32_t clut, uint32_t vkey)
{
    if (!add_tex_on) return 0;
    uint32_t k = (tpage & 31) | (clut & 0x7FFF) << 5 | 0x80000000u, vb = vkey & 0x7FF;
    int i;
    for (i = 0; i < 16 && aband[i].key != k; i++) ;
    if (i == 16) { i = (int)(aband_next++ & 15); aband[i].key = k; aband[i].vbox = vb; }
    else if (band_union(aband[i].vbox, vb) != aband[i].vbox) aband[i].vbox = band_union(aband[i].vbox, vb);
    vb = aband[i].vbox;
    vkey = vb;
    int cell = tex_get((int)(tpage & 31), 3, clut, vb, NULL);
    if (cell < 0) return 0;
    return (uint32_t)(cell * UNIT) >> 3 | TEXTURE_SIZE_256 << 20 | ((vkey >> 8) & 7) << 23 | 1u << 17 | 1u << 26;
}

static int disp_w = 320, disp_h = 240;
static void set_projection(void)
{
    gxq_sync();

    m4x4 m;
    memset(&m, 0, sizeof m);
    m.m[0] = (int32_t)(((int64_t)2 << 24) / disp_w);
    m.m[5] = -(int32_t)(((int64_t)2 << 24) / disp_h);
    m.m[10] = GW_OTZ ? 600 : 4096;
    m.m[12] = -4096;
    m.m[13] = 4096;
    m.m[15] = 4096;
    if (GW_W) { m.m[8] = m.m[12]; m.m[9] = m.m[13]; m.m[12] = m.m[13] = 0; m.m[10] = 0; m.m[11] = 4096; m.m[15] = 0; }
    glMatrixMode(GL_PROJECTION);
    glLoadMatrix4x4(&m);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glViewport(0, 0, 255, 191);

    gw_sh.st.fb_w = disp_w; gw_sh.st.fb_h = disp_h;
    gw_sh.st.vp_a = gw_sh.st.vp_b = 0xFFFFFFFFu;
}

void gpu_init(void)
{
#ifdef DATA_PAD
    data_pad[0] = 1;
#endif
    videoSetMode(MODE_0_3D);
    vramSetBankA(VRAM_A_TEXTURE_SLOT0);
    vramSetBankB(VRAM_B_TEXTURE_SLOT1);
    vramSetBankC(VRAM_C_TEXTURE_SLOT2);
    vramSetBankD(VRAM_D_TEXTURE_SLOT3);
    vramSetBankE(VRAM_E_TEX_PALETTE);
    glInit();
    glEnable(GL_TEXTURE_2D | GL_BLEND);
    if (TEX_HALF) {
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        MATRIX_SCALE = 4096 >> TEX_RSHIFT; MATRIX_SCALE = 4096 >> TEX_RSHIFT; MATRIX_SCALE = 4096;
        glMatrixMode(GL_MODELVIEW);
    }
#ifdef CLEAR_MAGENTA
    glClearColor(31, 0, 31, 31);
#else
    glClearColor(0, 0, 0, 31);
#endif
    glClearPolyID(63);
    glClearDepth(0x7FFF);
    glViewport(0, 0, 255, 191);
    for (int i = 0; i < CELLS; i++) cells[i].key = -1;
    for (int i = 0; i < PSLOT4 + PSLOT8; i++) pslot[i].key = -1;
    set_projection();
    gw_init();
#ifndef MISS_CHECK
    blank_init();
#endif
#ifdef MISS_CHECK
    miss_check_init();
#endif
#ifdef GPU_TEST_PATTERN

    gpu_gp0(0xE3000000); gpu_gp0(0xE4000000 | 239 << 10 | 319); gpu_gp0(0xE5000000);
    gpu_gp0(0x280000FF); gpu_gp0(20 | 20 << 16); gpu_gp0(150 | 20 << 16); gpu_gp0(20 | 120 << 16); gpu_gp0(150 | 120 << 16);
    gpu_gp0(0x3000FF00); gpu_gp0(160 | 60 << 16); gpu_gp0(0x00FF0000); gpu_gp0(300 | 60 << 16); gpu_gp0(0x00FFFFFF); gpu_gp0(230 | 220 << 16);
    frame_end();
    for (int i = 0; i < 90; i++) swiWaitForVBlank();
#endif
}

volatile uint32_t gpu_last_flip_ds;
static void frame_end_(void);
static void hud_frame(void);
#if T5_DIRECT
static uint32_t dq_posted_polys(void);
static void dq_resolve(void);
static uint32_t dq_seen;
static void dq_frame_log(void);
static void dq_chain(void);
#endif
static void frame_end(void)
{
    extern uint32_t hw_sysclk(void);
    uint32_t t0 = hw_sysclk();
    frame_end_();
    gw_fe_t += hw_sysclk() - t0;
    extern void xa_update(void), spu_frame(void);
    xa_update();
    spu_frame();
}

uint32_t hw_sysclk(void);
#ifndef HUD_EVERY
#define HUD_EVERY 2
#endif
#ifndef HUD_TOP
#define HUD_TOP 1
#endif
#ifndef HUD_PREF0
#define HUD_PREF0 1
#endif
volatile int hud_pref = HUD_PREF0;
static int hud_shown = -1;
static uint8_t hud_buf[256 * 192] __attribute__((aligned(32)));
static uint8_t hud_map[32768];
static int hud_ncol, hud_full;
static uint32_t hud_sig[4];
static struct { uint32_t magic[2]; uint16_t map[32 * 32]; } hud_con = { { 0x4D4E4F43u, 0x3130504Du } };
#define hud_dummy (hud_con.map)

volatile uint32_t hud_stat[24] = { 0x53445548u, 0x31544154u };
#define HUD_BG RGB15(31, 23, 0)

#ifndef GW_SCR_YEL
#define GW_SCR_YEL 0x00BEFFu
#endif
#ifndef BOT_COL
#define BOT_COL 1
#endif
static uint32_t bot_base = 0;
volatile uint16_t gpu_bot_target = 0;
static uint16_t bot_cur = 0;
static inline uint16_t ps1_rgb15(uint32_t c) { return (uint16_t)RGB15((c & 255) >> 3, (c >> 8 & 255) >> 3, (c >> 16 & 255) >> 3); }
void gpu_bot_vblank(void)
{
    uint16_t t = gpu_bot_target, c = bot_cur;
    if (c == t) return;
    int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, tr = t & 31, tg = t >> 5 & 31, tb = t >> 10 & 31;
    r += (tr > r) - (tr < r); g += (tg > g) - (tg < g); b += (tb > b) - (tb < b);
    bot_cur = (uint16_t)RGB15(r, g, b);
    if (hud_shown == 1) BG_PALETTE_SUB[0] = bot_cur;
}

static void hud_mode(int on)
{
    extern void panel_hud(int on, uint16_t *dummy);
    if (on) {
        panel_hud(1, hud_dummy);
        vramSetBankI(VRAM_I_SUB_BG_0x06208000);
        REG_DISPCNT_SUB = MODE_5_2D | DISPLAY_BG3_ACTIVE;
        REG_BG3CNT_SUB = BG_BMP8_256x256 | BG_BMP_BASE(0) | BG_PRIORITY(0);
        REG_BG3PA_SUB = 256; REG_BG3PB_SUB = 0; REG_BG3PC_SUB = 0; REG_BG3PD_SUB = 256;
        REG_BG3X_SUB = 0; REG_BG3Y_SUB = 0;
        memset(hud_map, 0, sizeof hud_map); hud_ncol = 0; hud_full = 0;
        BG_PALETTE_SUB[0] = bot_cur;
        memset(hud_buf, 0, sizeof hud_buf);
        for (int i = 0; i < 256 * 192 / 4; i++) ((volatile uint32_t *)BG_GFX_SUB)[i] = 0;
        memset(hud_sig, 0xFF, sizeof hud_sig);
    }
    else panel_hud(0, 0);
}

static inline uint8_t hud_idx(uint32_t c)
{
    c &= 0x7FFF;
    uint8_t i = hud_map[c];
    if (!i) {
        if (hud_ncol >= 255) { hud_full = 1; return 255; }
        i = (uint8_t)++hud_ncol; hud_map[c] = i; BG_PALETTE_SUB[i] = (uint16_t)c;
    }
    return i;
}
static inline uint32_t hud_mod(uint32_t t, uint32_t col)
{
    uint32_t r = (t & 31) * (col & 0xFF) >> 7, g = ((t >> 5) & 31) * ((col >> 8) & 0xFF) >> 7, b = ((t >> 10) & 31) * ((col >> 16) & 0xFF) >> 7;
    return (r > 31 ? 31 : r) | (g > 31 ? 31 : g) << 5 | (b > 31 ? 31 : b) << 10;
}
static inline uint32_t hud_c24(uint32_t c) { return ((c >> 3) & 31) | ((c >> 11) & 31) << 5 | ((c >> 19) & 31) << 10; }

static void hud_dst(const int16_t *g, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = g[4] & ~3; *y0 = g[5];
    *x1 = (g[4] + (g[2] - g[0]) * g[6] / 2 + 3) & ~3; *y1 = g[5] + (g[3] - g[1]) * g[6] / 2;
    if (*x1 > 256) *x1 = 256;
    if (*y1 > 192) *y1 = 192;
}

#define HUD_DEC_N 64
typedef struct { uint32_t k0, k2, k3, k4; uint8_t *px; } HudDec;
static HudDec hud_dec[HUD_DEC_N];
static int hud_dec_next;
static void hud_dec_clear(void) { for (int i = 0; i < HUD_DEC_N; i++) hud_dec[i].k2 = 0; }
static const uint8_t *hud_decode(const uint32_t *r, int w, int h)
{
    uint32_t k0 = r[0] & 0xFFFF0F0Fu, k2 = r[2], k3 = r[3], k4 = r[4] & 0xFFFFFF;
    for (int i = 0; i < HUD_DEC_N; i++)
        if (hud_dec[i].k2 == k2 && hud_dec[i].k0 == k0 && hud_dec[i].k3 == k3 && hud_dec[i].k4 == k4) return hud_dec[i].px;
    HudDec *e = &hud_dec[hud_dec_next];
    hud_dec_next = (hud_dec_next + 1) % HUD_DEC_N;
    free(e->px); e->k2 = 0;
    uint8_t *px = e->px = malloc((size_t)(w * h));
    if (!px) return 0;
    uint32_t cmd = (r[0] >> 8) & 7, tp = r[0] >> 16, uv = r[3], col = r[4];
    int raw = cmd & 1, depth = (tp >> 7) & 3, xb = (tp & 15) * 64, yb = ((tp >> 4) & 1) * 256;
    int cx = ((uv >> 16) & 0x3F) * 16, cy = (uv >> 22) & 0x1FF;
    uint8_t lut[256];
    if (depth < 2)
        for (int k = 0; k < (depth ? 256 : 16); k++) {
            uint32_t t = vram_get(cx + k, cy);
            lut[k] = t ? hud_idx(raw ? t : hud_mod(t, col)) : 0;
        }
    for (int sy = 0; sy < h; sy++) {
        int v = (int)((uv >> 8) + sy) & 0xFF;
        uint8_t *d = px + sy * w;
        for (int sx = 0; sx < w; sx++) {
            uint32_t u = ((uv & 0xFF) + sx) & 0xFF, t;
            if (depth == 0) d[sx] = lut[(vram_get(xb + (u >> 2), yb + v) >> ((u & 3) * 4)) & 15];
            else if (depth == 1) d[sx] = lut[(vram_get(xb + (u >> 1), yb + v) >> ((u & 1) * 8)) & 0xFF];
            else d[sx] = (t = vram_get(xb + u, yb + v)) ? hud_idx(raw ? t : hud_mod(t, col)) : 0;
        }
    }
    e->k0 = k0; e->k2 = k2; e->k3 = k3; e->k4 = k4; hud_stat[12]++;
    return px;
}

static inline int hud_div(int n, int sc)
{
    return sc == 2 ? n >> 1 : sc == 4 ? n >> 2 : (int)(((uint32_t)n * 0xAAABu) >> 17);
}
static void hud_sprite(const uint32_t *r, const int16_t *g, int bx0, int by0, int bx1, int by1)
{
    int x = (int16_t)r[1], y = (int16_t)(r[1] >> 16), w = r[2] & 0xFFFF, h = r[2] >> 16, sc = g[6];
    int X0 = g[4] + (x - g[0]) * sc / 2, X1 = g[4] + (x + w - g[0]) * sc / 2;
    int Y0 = g[5] + (y - g[1]) * sc / 2, Y1 = g[5] + (y + h - g[1]) * sc / 2;
    if (X0 < bx0) X0 = bx0;
    if (Y0 < by0) Y0 = by0;
    if (X1 > bx1) X1 = bx1;
    if (Y1 > by1) Y1 = by1;
    if (X0 >= X1 || Y0 >= Y1) return;
    if (!(r[0] & 0x400)) {
        uint8_t i = hud_idx(hud_c24(r[4]));
        for (int Y = Y0; Y < Y1; Y++) memset(hud_buf + Y * 256 + X0, i, X1 - X0);
        return;
    }
    if (w * h > 128 * 128) return;
    const uint8_t *px = hud_decode(r, w, h);
    if (!px) return;
    uint8_t cu[256];
    for (int X = X0; X < X1; X++) { int sx = hud_div(2 * (X - g[4]) + 1, sc) + g[0] - x; cu[X] = (uint8_t)(sx < 0 ? 0 : sx >= w ? w - 1 : sx); }
    for (int Y = Y0; Y < Y1; Y++) {
        int sy = hud_div(2 * (Y - g[5]) + 1, sc) + g[1] - y;
        if (sy < 0 || sy >= h) continue;
        const uint8_t *s = px + sy * w; hud_stat[14] += (uint32_t)(X1 - X0);
        uint8_t *d = hud_buf + Y * 256;
        for (int X = X0; X < X1; X++) { uint8_t e = s[cu[X]]; if (e) d[X] = e; }
    }
}

static void hud_poly(const uint32_t *r, const int16_t *g, int bx0, int by0, int bx1, int by1)
{
    int n = (r[0] >> 8) & 7, sc = g[6], vx[4], vy[4], x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999;
    if (n < 3 || n > 4) return;
    for (int i = 0; i < n; i++) {
        vx[i] = 2 * g[4] + ((int16_t)r[1 + i] - g[0]) * sc; vy[i] = 2 * g[5] + ((int16_t)(r[1 + i] >> 16) - g[1]) * sc;
        x0 = vx[i] < x0 ? vx[i] : x0; y0 = vy[i] < y0 ? vy[i] : y0; x1 = vx[i] > x1 ? vx[i] : x1; y1 = vy[i] > y1 ? vy[i] : y1;
    }
    x0 = x0 / 2; y0 = y0 / 2; x1 = (x1 + 1) / 2; y1 = (y1 + 1) / 2;
    if (x0 < bx0) x0 = bx0;
    if (y0 < by0) y0 = by0;
    if (x1 > bx1) x1 = bx1;
    if (y1 > by1) y1 = by1;
    uint8_t i = hud_idx(hud_c24(r[5]));
    static const int ord4[4] = { 0, 1, 3, 2 }, ord3[3] = { 0, 1, 2 };
    const int *o = n == 4 ? ord4 : ord3;
    for (int Y = y0; Y < y1; Y++) {
        int py = 2 * Y + 1, lo = 99999, hi = -99999;
        for (int e = 0; e < n; e++) {
            int a = o[e], b = o[(e + 1) % n];
            if ((py < vy[a]) == (py < vy[b])) continue;
            int xe = vx[a] + (py - vy[a]) * (vx[b] - vx[a]) / (vy[b] - vy[a]);
            lo = xe < lo ? xe : lo; hi = xe > hi ? xe : hi;
        }
        if (lo > hi) continue;
        int xa = lo / 2, xb = (hi + 1) / 2;
        if (xa < x0) xa = x0;
        if (xb > x1) xb = x1;
        if (xb <= xa && xa < x1) xb = xa + 1;
        for (int X = xa; X < xb; X++) hud_buf[Y * 256 + X] = i;
    }
}

static uint32_t hud_prev[4][GW_HUD_MAX][8];
static int hud_prev_n[4] = { -1, -1, -1, -1 };

static void hud_dirty(int (*dr)[4], int *nd, const uint32_t *r, const int16_t *g, const int *box)
{
    int sc = g[6], o[4];
    if ((r[0] & 15) == 1) {
        int x = (int16_t)r[1], y = (int16_t)(r[1] >> 16), w = r[2] & 0xFFFF, h = r[2] >> 16;
        o[0] = g[4] + (x - g[0]) * sc / 2; o[1] = g[5] + (y - g[1]) * sc / 2;
        o[2] = g[4] + (x + w - g[0]) * sc / 2 + 1; o[3] = g[5] + (y + h - g[1]) * sc / 2 + 1;
    }
    else {
        o[0] = o[1] = 9999; o[2] = o[3] = -9999;
        for (int i = 0; i < ((r[0] >> 8) & 7) && i < 4; i++) {
            int X = g[4] + ((int16_t)r[1 + i] - g[0]) * sc / 2, Y = g[5] + ((int16_t)(r[1 + i] >> 16) - g[1]) * sc / 2;
            o[0] = X < o[0] ? X : o[0]; o[1] = Y < o[1] ? Y : o[1]; o[2] = X > o[2] ? X : o[2]; o[3] = Y > o[3] ? Y : o[3];
        }
        o[0] -= 1; o[1] -= 1; o[2] += 2; o[3] += 2;
    }
    if (o[0] < box[0]) o[0] = box[0];
    if (o[1] < box[1]) o[1] = box[1];
    if (o[2] > box[2]) o[2] = box[2];
    if (o[3] > box[3]) o[3] = box[3];
    if (o[0] >= o[2] || o[1] >= o[3]) return;
    int *d = 0;
    for (int j = 0; j < *nd && !d; j++)
        if (o[0] <= dr[j][2] && dr[j][0] <= o[2] && o[1] <= dr[j][3] && dr[j][1] <= o[3]) d = dr[j];
    if (!d && *nd < 8) { memcpy(dr[(*nd)++], o, sizeof o); return; }
    if (!d) d = dr[7];
    if (o[0] < d[0]) d[0] = o[0];
    if (o[1] < d[1]) d[1] = o[1];
    if (o[2] > d[2]) d[2] = o[2];
    if (o[3] > d[3]) d[3] = o[3];
}

static void hud_frame(void)
{
    GwState *s = &gw_sh.st;
    int want = hud_pref != 0;
    if (want != hud_shown) { hud_mode(want); hud_shown = want; }
    uint32_t n = s->hud_n;
    if (n > GW_HUD_MAX) n = GW_HUD_MAX;
    int seen = s->hud_seen;

    { extern volatile uint32_t ts_run; int course = ts_run != 0; ts_run = 0;
      static uint32_t unseen = 1000; unseen = seen || course ? 0 : unseen + 1; int r = unseen < 90;
      if (r != tex_race) {
          tex_race = r; setup_gen++;

          if (r) { extern void tex_model_reset(void); s->spr_pages = 0; tex_model_reset(); }
      } }
    {
        if (s->scr_kind) bot_base = s->scr_base;
        gpu_bot_target = BOT_COL ? ps1_rgb15(tex_race ? s->scr_ref : s->scr_col) : HUD_BG;
        s->scr_col = s->scr_base = bot_base; s->scr_ref = GW_SCR_YEL; s->scr_kind = 0;
    }
    s->hud_n = 0; s->hud_seen = 0; s->hud_pref = want;
    s->hud_on = want && seen && !HUD_TOP;
    { uint32_t sp = gw_u ? gw_u->st.spr_pages : 0; if (sp != tex_spr_pages) { tex_spr_pages = sp; setup_gen++; } }
    { extern volatile uint32_t dbg_fps10, rr_spin_us; hud_stat[17] = dbg_fps10; hud_stat[18] = rr_spin_us; hud_stat[19] = gpu_tex_misses; hud_stat[20] = gpu_tex_builds; hud_stat[21] = gpu_uploads; hud_stat[22] = gpu_prims_frame; { extern volatile uint32_t cd_sectors_read; hud_stat[23] = cd_sectors_read; } hud_stat[7] = (uint32_t)hud_stat; }
    if (!want) return;
    uint32_t t0 = hw_sysclk();
    const uint32_t *rec = (const uint32_t *)memUncached((void *)gw_sh.hud);
    static int seen_was, tick, rr;
    if (hud_full) { memset(hud_map, 0, sizeof hud_map); hud_ncol = 0; hud_full = 0; memset(hud_sig, 0xFF, sizeof hud_sig); hud_dec_clear(); }
    if ((seen && !seen_was) || !(++tick & 255)) hud_dec_clear();
    seen_was = seen;
    uint32_t sig[4] = { 0x811C9DC5u, 0x811C9DC5u, 0x811C9DC5u, 0x811C9DC5u };
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t *r = rec + k * 8;
        uint32_t p = (r[0] >> 4) & 3;
        for (int j = 0; j < 6; j++) sig[p] = (sig[p] ^ r[j]) * 16777619u;
    }
    int drawn = 0;
    static uint32_t hud_alt;
    if (HUD_EVERY > 1 && (++hud_alt % HUD_EVERY)) drawn = 4;

    for (int q = 0; q < 4 && drawn < 4 && (!drawn || hw_sysclk() - t0 < 20000); q++) {
        int p = (rr + q) & 3;
        if (sig[p] == hud_sig[p]) continue;
        if (hud_sig[p] == 0xFFFFFFFFu) hud_prev_n[p] = -1;
        hud_sig[p] = sig[p]; hud_stat[5]++; drawn++; rr = p + 1;
        uint32_t tq = hw_sysclk();
        const int16_t *g = gw_hud_reg[p];
        int box[4];
        hud_dst(g, &box[0], &box[1], &box[2], &box[3]);
        static uint32_t cur[GW_HUD_MAX][8];
        int cn = 0, pn = hud_prev_n[p];
        for (uint32_t k = 0; k < n; k++)
            if (((rec[k * 8] >> 4) & 3) == (uint32_t)p) memcpy(cur[cn++], rec + k * 8, 32);

        int dr[8][4], nd = 0;
        if (pn < 0) { memcpy(dr[0], box, sizeof box); nd = 1; }
        else for (int i = 0; i < (cn > pn ? cn : pn); i++) {
            if (i < cn && i < pn && !memcmp(cur[i], hud_prev[p][i], 32)) continue;
            if (i < pn) hud_dirty(dr, &nd, hud_prev[p][i], g, box);
            if (i < cn) hud_dirty(dr, &nd, cur[i], g, box);
        }
        hud_stat[15] += (uint32_t)nd;
        for (int j = 0; j < nd; j++) {
            int x0 = dr[j][0] & ~3, y0 = dr[j][1], x1 = (dr[j][2] + 3) & ~3, y1 = dr[j][3];
            if (x0 < box[0]) x0 = box[0];
            if (x1 > box[2]) x1 = box[2];
            for (int Y = y0; Y < y1; Y++) memset(hud_buf + Y * 256 + x0, 0, x1 - x0);
            for (int k = 0; k < cn; k++) {
                if ((cur[k][0] & 15) == 1) hud_sprite(cur[k], g, x0, y0, x1, y1);
                else if ((cur[k][0] & 15) == 2) hud_poly(cur[k], g, x0, y0, x1, y1);
            }
            for (int Y = y0; Y < y1; Y++) {
                const uint32_t *a = (const uint32_t *)(hud_buf + Y * 256 + x0);
                volatile uint32_t *d = (volatile uint32_t *)((uint8_t *)BG_GFX_SUB + Y * 256 + x0);
                for (int x = 0; x < (x1 - x0) / 4; x++) d[x] = a[x];
            }
        }
        memcpy(hud_prev[p], cur, (size_t)cn * 32); hud_prev_n[p] = cn;
        hud_stat[8 + p] += hw_sysclk() - tq;
    }
    if (n) { hud_stat[2] = n; hud_stat[3] += hw_sysclk() - t0; hud_stat[4]++; }
    hud_stat[6] = hud_ncol; hud_stat[7] = (uint32_t)hud_stat; hud_stat[16] = (uint32_t)hud_prev;
}
volatile uint32_t prof_fe[4];
#ifdef GW_BIG
static GwBig gw_big_last[8];
#endif
#ifdef DISP_TIME
uint32_t ov_pc[32], ov_t[32], ov_n[32];
#endif
static uint32_t fhist[5], fprev;
GPU_NW static void frame_end_(void)
{
    extern uint32_t hw_frames(void);
#ifdef SLOW_TEST2
    if (hw_frames() > 13000) { uint32_t f0 = hw_frames(); while (hw_frames() - f0 < SLOW_TEST2) { } }
#endif
#ifdef EVLOG
    { static uint32_t qo; uint32_t q = gw_sh.st.q_over; if (q != qo) { EV('Q', 0, q - qo); qo = q; }

      static uint32_t bo; uint32_t bn = gw_sh.st.big_n; if (bn != bo) { EV('B', gw_sh.st.big_w0, bn - bo); EV('b', gw_sh.st.big_tp, 0); bo = bn; }
      ev_show(); }
#endif
    { extern uint32_t hw_sysclk(void); uint32_t now = hw_sysclk(), ms10 = (now - fprev) / 3350; fprev = now;
      if (gpu_frames >= 0x580 && gpu_frames < 0x600) fhist[ms10 < 334 ? 0 : ms10 < 360 ? 1 : ms10 < 400 ? 2 : ms10 < 450 ? 3 : 4]++; }
    gw_take();
#ifdef GW_BIG
    memcpy(gw_big_last, gw_big, sizeof gw_big); memset(gw_big, 0, sizeof gw_big);
#endif
#ifdef GW_SIG
    { extern uint32_t gw_rgn_buf[], gw_rgn_n; static volatile uint32_t out[8 + 512] = { 0x42474953u, 0x31303030u };
      if (gw_rgn_n) {
          uint32_t sum = 0, bx = (GW_SIG & 15) * 64, by = (GW_SIG >> 4 & 1) * 256;
          for (uint32_t y = 0; y < 256; y++) { uint16_t *p = page_get((int)bx, (int)(by + y), 0); if (p) for (int k = 0; k < 64; k++) sum = sum * 31 + p[(y & 255) * 64 + k]; }
          uint32_t cl = gw_rgn_buf[0] >> 16, cs = 0; int cx = (int)(cl & 0x3F) * 16, cy = (int)(cl >> 6) & 0x1FF;
          for (int i = 0; i < 16; i++) cs = cs * 31 + vram_get(cx + i, cy);
          out[2] = gpu_frames; out[3] = gw_rgn_n; out[4] = sum; out[5] = cs;
          memcpy((void *)&out[8], gw_rgn_buf, gw_rgn_n * 16); }
      gw_rgn_n = 0; }
#endif
#ifdef GW_RGN
    { extern uint32_t gw_rgn_buf[], gw_rgn_n; static volatile uint32_t out[4 + 512] = { 0x424E4752u, 0x31303030u };
      if (gw_rgn_n > 1) { out[2] = gpu_frames; out[3] = gw_rgn_n; memcpy((void *)&out[4], gw_rgn_buf, gw_rgn_n * 16); }
      gw_rgn_n = 0; }
#endif
    hud_frame();
    { extern void tex_model_frame(void); tex_model_frame(); }
    if (tex_model_pages != tex_full_pages) { tex_full_pages = tex_model_pages; setup_gen++; }
    { extern uint32_t pl_ver; static uint32_t pv; if (pl_ver != pv) { pv = pl_ver; setup_gen++; } }
    GwState *s = &gw_sh.st;
    uint32_t pf = s->prims_frame, vf = s->vtx_frame;
#if T5_DIRECT
    { uint32_t dp = dq_posted_polys(); vf += 4 * dp; pf += dp; if (dp) dq_resolve(); }
#endif
    prim_trim(vf, pf);
    vst_commit = vst_n;

    int defer = SWAP_DEFER && REG_IME && vst_done != vst_commit;
    { extern volatile uint32_t vst_waits; if (vst_done != vst_commit && !defer) vst_waits++;
      extern uint32_t hw_sysclk(void); uint32_t tv = hw_sysclk();
      while (!defer && vst_done != vst_commit) {
          if (REG_IME) swiWaitForVBlank();
          else { while (REG_VCOUNT < 192 || REG_VCOUNT > VST_LAST) { } gpu_vst_vblank(); }
      }
      gw_vw_t += hw_sysclk() - tv; }
    { extern uint32_t hw_sysclk(void); uint32_t tk = hw_sysclk();
#if T5_DIRECT
    int dqp = dq_posted_polys() != 0;
    dq_seen = 0; dq_frame_log();
    gxq_kick2(GL_TRANS_MANUALSORT | (GW_W ? GL_WBUFFERING : 0), dqp);
#else
    if (defer) {
        gxq_kick(-1);
        int ime = enterCriticalSection();
        swap_defer = GL_TRANS_MANUALSORT | (GW_W ? GL_WBUFFERING : 0);
        if (vst_done == vst_commit) swap_issue();
        leaveCriticalSection(ime);
    }
    else gxq_kick(GL_TRANS_MANUALSORT | (GW_W ? GL_WBUFFERING : 0));
#endif
    gw_kick_t += hw_sysclk() - tk; }
    gpu_frames++;
    gpu_prims = s->prims; gpu_prims_frame = pf;
    s->frame_no = gpu_frames;
#ifdef FARCAP
    {

        static uint32_t n, slow, fast;
        int is_slow = hw_frames() - gpu_last_flip_ds > 2;
        if (is_slow) slow++;

        static volatile int32_t *ff_u; if (!ff_u) ff_u = (volatile int32_t *)memUncached((void *)&far_fix);
        extern volatile int subcut; extern volatile int subcut_k;
        {

            static volatile int *sc_u; if (!sc_u) sc_u = (volatile int *)memUncached((void *)&subcut_k);
            static uint32_t bn, bslow, bfast; extern int sc_boost; int boost = sc_boost;
            if (is_slow) bslow++;
            if (++bn >= 15) {
                if (bslow >= 4) { if (boost < SC_BOOST) boost++; bfast = 0; }
                else if (bslow == 0 && ++bfast >= 2) { if (boost > 0) boost--; bfast = 0; }
                bn = bslow = 0;
            }
            sc_boost = boost; int sc = *sc_u + boost; subcut = sc > 3 ? 3 : sc;
        }
        if (*ff_u) { far_cap = *ff_u; n = slow = 0; }
        else if (++n >= 15) {
            if (slow >= 4) { far_cap -= 16; if (far_cap < FARCAP) far_cap = FARCAP; fast = 0; }
            else if (slow == 0 && ++fast >= 2) { far_cap += 16; if (far_cap > 448) far_cap = 448; fast = 0; }
            n = 0; slow = 0;
        }
    }
#endif
#ifndef T3_KNOB
    { extern void panel_touch(void); panel_touch(); }
#endif
#if T5_DIRECT && defined(T3_KNOB)
    {
        extern volatile int t5_3d, t5_direct;
        static int was;
        int down = (keysCurrent() & KEY_TOUCH) != 0;
        if (down && !was) { t5_3d ^= 1; t5_direct = t5_3d; }
        was = down;
    }
#endif
    gpu_last_flip_ds = hw_frames();
    { extern volatile uint32_t vb_since_flip; vb_since_flip = 0; }
#ifdef OT_LOG
    {   extern uint32_t ot_draw[8], ot_draw_n, ot_seq[8], ot_seq_n, ot_clr[8][2], ot_clr_n;
        static uint32_t seq_last[8], seq_last_n;
        if (ot_seq_n) { memcpy(seq_last, ot_seq, sizeof seq_last); seq_last_n = ot_seq_n; }
        ot_seq_n = 0;
        if (gpu_frames % 30 == 0) {
            int cx, cy; consoleGetCursor(NULL, &cx, &cy);
            char b[40];
            for (int r = 16; r < 24; r++) { consoleSetCursor(NULL, 0, r); consolePrintString("                                "); }
            for (uint32_t i = 0; i < ot_clr_n && i < 4; i++) { consoleSetCursor(NULL, (i & 1) * 16, 16 + i / 2);
                snprintf(b, sizeof b, "C%06lX n%lu", (unsigned long)ot_clr[i][0], (unsigned long)ot_clr[i][1]); consolePrintString(b); }
            for (uint32_t i = 0; i < ot_draw_n && i < 8; i++) { consoleSetCursor(NULL, (i & 1) * 16, 18 + i / 2);
                snprintf(b, sizeof b, "%lu:D%06lX", (unsigned long)i, (unsigned long)ot_draw[i]); consolePrintString(b); }
            consoleSetCursor(NULL, 0, 23); consolePrintString("seq");
            for (uint32_t i = 0; i < seq_last_n; i++) { snprintf(b, sizeof b, " %lu", (unsigned long)seq_last[i]); consolePrintString(b); }
            consoleSetCursor(NULL, cx, cy);
        }
    }
#endif
    if (gpu_frames % 60 == 1) {
        extern volatile uint32_t irq_count, cd_sectors_read;
        extern uint32_t gte_cmd_count[64];
        printf("f%lu p%lu tex%lu miss%lu cd%lu rtp%lu z%lu/%lu/%lu w%lu/%lu fi%lu\n", gpu_frames, pf,
               gpu_tex_builds, gpu_tex_misses, cd_sectors_read, gte_cmd_count[0x01] + gte_cmd_count[0x30],
               gpu_zfix_tex, gpu_zscan, gpu_zfix_fall, gpu_win_builds, gpu_win_guard, fill_inval);
#if defined(M3_CHECK) && defined(A7LOG)
        { void m3_check_print(void); m3_check_print(); }
#endif
#ifdef M3_PROF
        { extern uint32_t m3p_t[8], m3p_n[8];

          static volatile uint32_t m3s[12] = { 0x5052334Du, 0x31534F46u };
          extern volatile uint32_t dbg_fps10, cc7_hit, cc7_miss, rtp_hit, rtp_miss;
          m3s[10] = rtp_hit; m3s[11] = rtp_miss; rtp_hit = rtp_miss = 0;
          m3s[2]++; m3s[3] = dbg_fps10; m3s[4] = m3p_t[7] / 60 / 33; m3s[5] = m3p_n[7] / 60; m3s[6] = m3p_t[6] / 60 / 33; m3s[7] = m3p_n[6] / 60;
          m3s[8] = cc7_hit; m3s[9] = cc7_miss; cc7_hit = cc7_miss = 0;
          printf("M3");
          for (int i = 0; i < 8; i++) { printf(" %lu/%lu", m3p_t[i] / 60 / 33, m3p_n[i] / 60); m3p_t[i] = m3p_n[i] = 0; }
          printf("\n"); }
#endif
#ifdef A7LOG
        { extern uint32_t a7l[8];
          printf("A7 b%lu w%lu mw%lu j%lu st%lu fe%lu rs%lu lt%lu\n", a7l[0], a7l[1], a7l[2], a7l[3], a7l[4], a7l[5], a7l[6], a7l[7]);
          extern uint32_t a7f[3]; printf("FE steal%lu vwait%lu kick%lu\n", a7f[0], a7f[1], a7f[2]);
          extern uint32_t a7r[3]; printf("RS tok%lu hit%lu tex%lu\n", a7r[0], a7r[1], a7r[2]); printf("FL n%lu px%lu sk%lu\n", fill_n, fill_px, fill_skips); printf("CP n%lu px%lu sk%lu\n", copy_n, copy_px, copy_skips); printf("CQ %lX %lX %lX\n", copy_last[0], copy_last[1], copy_last[2]); printf("CR %lX %lX %lX\n", copy_last[3], copy_last[4], copy_last[5]); for (int q_ = 0; q_ < 8; q_++) { printf("K%d %lu/%lu\n", q_, res_k[q_] / 33, res_kn[q_]); res_k[q_] = res_kn[q_] = 0; }
#ifdef GW7_PROF
          extern uint32_t a7p[4]; printf("P7 po%lu li%lu fe%lu x%lu\n", a7p[0], a7p[1], a7p[2], a7p[3]);
#endif
        }
#endif
#ifdef FARCAP
        { extern volatile int subcut, subcut_k; extern volatile uint32_t dbg_fps10;
          extern volatile int32_t m3_far;
          extern int sc_boost; printf("KN far%ld sc%d+%d=%d car%ld fps%lu\n", (long)far_cap, *(volatile int *)memUncached((void *)&subcut_k), sc_boost, subcut, (long)*(volatile int32_t *)memUncached((void *)&m3_far), dbg_fps10); }
#endif
        (void)irq_count;
    }
    {

        static uint32_t t0;
        extern uint32_t gte_cmd_count[64];
        if (gpu_frames == 0x580) { t0 = hw_frames(); memcpy(gte_at_start, gte_cmd_count, sizeof gte_at_start); }
#ifdef PROF_DUMP
        if (gpu_frames == 0x600) { extern void rr_prof_show(void); rr_prof_show(); }
#endif
        if (gpu_frames == 0x600) {
            uint32_t d[64];
            for (int i = 0; i < 64; i++) d[i] = gte_cmd_count[i] - gte_at_start[i];
            for (int k = 0; k < 6; k++) {
                int best = 0;
                for (int i = 1; i < 64; i++) if (d[i] > d[best]) best = i;
                gte_top_op[k] = best; gte_top_n[k] = d[best]; d[best] = 0;
            }
        }
        if (gpu_frames == 0x600 && hw_frames() > t0) {
            gpu_bench10 = 128 * 600 / (hw_frames() - t0);

            extern uint32_t disp_pc[256], disp_n[256];
            for (int k = 0; k < 12; k++) {
                int best = -1;
                for (int i = 0; i < 256; i++) if (disp_pc[i] && (best < 0 || disp_n[i] > disp_n[best])) best = i;
                if (best < 0) break;
                top_disp[k] = disp_pc[best]; top_disp_n[k] = disp_n[best]; disp_n[best] = 0; disp_pc[best] = 0;
            }
            extern uint32_t prof_pc[256], prof_hits[256], prof_total;
            hot_total = prof_total;
            for (int k = 0; k < 16; k++) {
                int best = -1;
                for (int i = 0; i < 256; i++) if (prof_pc[i] && (best < 0 || prof_hits[i] > prof_hits[best])) best = i;
                if (best < 0) break;
                hot_pc[k] = prof_pc[best]; hot_n[k] = prof_hits[best];
                prof_hits[best] = 0; prof_pc[best] = 0;
            }
        }
    }
    if (gpu_frames > 1200 && gpu_frames % 120 == 0) {
        printf("r f%lu p%lu area%d,%d-%d,%d off%d,%d\n", gpu_frames, pf,
               s->area_x0, s->area_y0, s->area_x1, s->area_y1, s->off_x, s->off_y);
        (void)top_disp; (void)top_disp_n;
        printf("gxq wait %lu us/f words %lu/f walk %lu us/f\n", gxq_wait / 120 / 33, gxq_words / 120, gpu_walk_t / 120 / 33);
        printf("arm7 %s jobs %lu wait %lu us/f busy %lu us/f\n", gw_async && gw_arm7_ok ? "on" : "off", gw_jobs / 120,
               gw_wait_t / 120 / 33, gw_u->busy_t * 64 / 120);
        printf("lim prim%lu vtx%lu over%lu drop%lu\n", dbg_prim_max, dbg_vtx_max, dbg_over, dbg_drop / 120);
        uint32_t ram_seen = dbg_ram_max;
        dbg_prim_max = dbg_vtx_max = dbg_over = dbg_ram_max = dbg_drop = 0;
        gxq_wait = gxq_words = gpu_walk_t = 0;
#ifdef A7LOG
        { extern uint32_t a7l[8];
          a7l[0] = gw_u->busy_t * 64 / 120; a7l[1] = gw_wait_t / 120 / 33; a7l[2] = gw_wait_max / 33; a7l[3] = gw_u->busy_max * 64;
          a7l[4] = gw_u->steals; a7l[5] = gw_fe_t / 120 / 33; a7l[6] = gw_res_t / 120 / 33; a7l[7] = gw_u->lat_t / 120;
          { extern uint32_t a7r[3], rs_tok, rs_hit, rs_tex_t; a7r[0] = rs_tok / 120; a7r[1] = rs_hit / 120; a7r[2] = rs_tex_t / 120 / 33; rs_tok = rs_hit = rs_tex_t = 0; }
          extern uint32_t a7f[3]; a7f[0] = gw_steal_t / 120 / 33; a7f[1] = gw_vw_t / 120 / 33; a7f[2] = gw_kick_t / 120 / 33;
#ifdef GW7_PROF
          extern uint32_t a7p[4]; for (int k = 0; k < 4; k++) { a7p[k] = gw_u->prof7[k] / 120 / 33; gw_u->prof7[k] = 0; }
#endif
        }
#endif
        gw_steal_t = gw_vw_t = gw_kick_t = 0;
        printf("max wait %lu job %lu us steals %lu\n", gw_wait_max / 33, gw_u->busy_max * 64, gw_u->steals); gw_wait_max = 0; gw_u->busy_max = 0; gw_u->steals = 0;
        { extern volatile uint32_t prof_fe[4]; prof_fe[0] = gw_fe_t / 120 / 33; prof_fe[1] = gw_res_t / 120 / 33; prof_fe[2] = gw_u->busy_t * 64 / 120; prof_fe[3] = gw_wait_t / 120 / 33; }
        printf("fe %lu res %lu us/f hist %lu %lu %lu %lu %lu\n", gw_fe_t / 120 / 33, gw_res_t / 120 / 33, fhist[0], fhist[1], fhist[2], fhist[3], fhist[4]); gw_u->lat_t = 0;
        gw_fe_last = gw_fe_t / 120 / 33;
        gw_wait_t = gw_jobs = 0; gw_fe_t = gw_res_t = 0; gw_u->busy_t = 0;
#ifdef M3_CHECK
        { void m3_check_print(void); m3_check_print(); }
#endif
        printf(" ot%lu nodes%lu words%lu bad%lu uns%lu qov%lu\n", s->ot_walks, s->ot_nodes, s->gp0_words,
               s->bad_nodes, s->unsupported, s->q_over);
        printf("gx overflow %lu/120 frames\n", ram_seen);
#ifdef MODEL_CHECK
        { void model_check_print(void); model_check_print(); }
#endif
#ifdef TRK_CHECK
        { void trk6_check_print(void); trk6_check_print(); }
#endif
#ifdef DISP_TIME
        { extern uint32_t ov_pc[32], ov_t[32], ov_n[32];

          static volatile uint32_t pb[52] = { 0x464F5250u, 0x314B4C42u };
          pb[2]++; { extern volatile uint32_t prof_fe[4]; for (int q = 0; q < 4; q++) pb[47 + q] = prof_fe[q]; }
          printf("OV");
          for (int r = 0; r < 8; r++) { int bst = -1; for (int q = 0; q < 32; q++) if (ov_pc[q] && ov_pc[q] != 0xFFFFFFFF && (bst < 0 || ov_t[q] > ov_t[bst])) bst = q;
            if (bst < 0) { pb[3 + r * 3] = 0; continue; }
            pb[3 + r * 3] = ov_pc[bst]; pb[4 + r * 3] = ov_t[bst] / 120 / 33; pb[5 + r * 3] = ov_n[bst] / 120;
            if (r < 6) printf(" %05lX:%lu/%lu", ov_pc[bst] & 0xFFFFF, ov_t[bst] / 120 / 33, ov_n[bst] / 120); ov_t[bst] = 0; ov_pc[bst] = 0xFFFFFFFF; }
          { extern uint32_t subt_t[10], subt_n[10]; printf("\nSUB"); for (int q = 0; q < 10; q++) { pb[27 + q * 2] = subt_t[q] / 120 / 33; pb[28 + q * 2] = subt_n[q] / 120; printf(" %lu/%lu", subt_t[q] / 120 / 33, subt_n[q] / 120); subt_t[q] = subt_n[q] = 0; }
            extern uint32_t vc_hit, vc_miss; printf(" vc %lu/%lu", vc_hit / 120, vc_miss / 120); vc_hit = vc_miss = 0; }
          printf("\n"); memset(ov_pc, 0, sizeof ov_pc); memset(ov_t, 0, sizeof ov_t); memset(ov_n, 0, sizeof ov_n); }
#endif
#ifdef GW_BIG
        for (int k = 4; k < 8; k++) printf("C%08lX %08lX #%lX\n", gw_big_last[k].w0, gw_big_last[k].w1, gw_big_last[k].x1);
#endif
#ifdef ROLL_PROF
        {
            extern uint32_t prof_pc[256], prof_hits[256], prof_total;
            hot_total = prof_total; prof_total = 0;
            memset(hot_pc, 0, sizeof hot_pc);
            for (int k = 0; k < 16; k++) {
                int best = -1;
                for (int i = 0; i < 256; i++) if (prof_pc[i] && (best < 0 || prof_hits[i] > prof_hits[best])) best = i;
                if (best < 0) break;
                hot_pc[k] = prof_pc[best]; hot_n[k] = prof_hits[best];
                prof_hits[best] = 0; prof_pc[best] = 0;
            }
            memset(prof_pc, 0, sizeof prof_pc); memset(prof_hits, 0, sizeof prof_hits);
        }
#endif
        { static volatile uint32_t hb[36] = { 0x42544F48u, 0x3130304Bu };
          hb[2]++; hb[3] = hot_total; for (int k = 0; k < 16; k++) { hb[4 + 2 * k] = hot_pc[k]; hb[5 + 2 * k] = hot_n[k]; } }
        printf("hot/%lu", hot_total);
        for (int k = 0; k < 16 && hot_pc[k]; k++) printf(" %05lX:%lu", hot_pc[k] & 0xFFFFF, hot_n[k]);
        printf("\n");
    }
    s->ot_walks = s->ot_nodes = s->gp0_words = 0;
    if (vf > dbg_vtx_max) dbg_vtx_max = vf;
    if (pf > dbg_prim_max) dbg_prim_max = pf;
    if (vf > 6144 || pf > 2048) dbg_over++;
    s->vtx_frame = 0;
    s->prims_frame = 0;
    s->depth_z = GW_OTZ ? GW_Z_TOP : 4000; s->z_floor = -27000; s->ot_n = 0; s->ot_seen = 0;
    s->vp_a = s->vp_b = 0xFFFFFFFFu;
    s->setup_key = 0; s->last_valid = 0; s->cur_poly_fmt = 0xFFFFFFFF; s->tex_on = 1;
    cur_tex_param = 0xFFFFFFFF; cur_pal_off = 0xFFFFFFFF;
}

typedef struct { uint32_t *q, *h, hd; int s; } GxB;
static inline __attribute__((always_inline)) void gb_open(GxB *b, int n)
{
#ifndef GPU_NOGX
    b->q = gxq_open(n);
#else
    (void)n; b->q = NULL;
#endif
    b->h = NULL; b->hd = 0; b->s = 4;
}
static inline __attribute__((always_inline)) void gb1(GxB *b, uint32_t id, uint32_t p)
{
#ifndef GPU_NOGX
    if (b->s == 4) { if (b->h) *b->h = b->hd; b->h = b->q++; b->hd = 0; b->s = 0; }
    b->hd |= id << (8 * b->s++);
    *b->q++ = p;
#else
    (void)b; (void)id; gx_sink = p;
#endif
}
static inline __attribute__((always_inline)) void gb2(GxB *b, uint32_t id, uint32_t p0, uint32_t p1)
{
    gb1(b, id, p0);
#ifndef GPU_NOGX
    *b->q++ = p1;
#else
    gx_sink = p1;
#endif
}
static inline __attribute__((always_inline)) void gb_close(GxB *b)
{
#ifndef GPU_NOGX
    if (b->h) *b->h = b->hd;
    gxq_close(b->q);
#else
    (void)b;
#endif
}

#if defined(GW_BIG) || defined(EVLOG) || defined(GW_NOITCM)
#if defined(RR_NWRAM) && defined(GW_NOITCM) && !defined(GPU_NONW)
#define GW_FN GPU_NW ARM_CODE
#else
#define GW_FN __attribute__((noinline))
#endif
#else
#define GW_FN GPU_HOT
#endif
#define GW_FN_COLD __attribute__((noinline))
#define GW_S (&gw_sh.st)
#define GW_G (&gw_sh)
#define GW_PBAND (gw_u->pband)
#define GW_TOK_PUB(v) ((void)0)
#define GW_UNC(p) ((volatile uint32_t *)memUncached((void *)(p)))
#define GW_FINAL(p) (p)
#define GW_FETCH(p, n) (p)
#define gw_qopen(n) gxq_open(n)
#define gw_qclose(p) gxq_close(p)
#define GW_IMPL
#include "gw.inc"
#undef GW_IMPL

static int img_x, img_y, img_w, img_h, img_i, img_n;
static int rd_x, rd_y, rd_w, rd_h, rd_i, rd_n;
static uint32_t gw_e1;

typedef struct { uint32_t *p, hd; int n; } TokW;
static inline void tw_cmd(TokW *t, uint32_t id, uint32_t v) { t->hd |= id << (8 * t->n); t->p[1 + t->n] = v; t->n++; }
static inline void tw_end(TokW *t) { t->p[0] = t->hd; for (int i = 1 + t->n; i < 4; i++) t->p[i] = 0; }

GPU_NW static void set_mark(SetupEnt *e)
{
    if (e->frame == gpu_frames) return;
    e->frame = gpu_frames;
    int c = (int)((e->param & 0xFFFF) >> 9);
    if (c < CELLS && cells[c].key >= 0) {
        tex_clock++;
        for (int k = 0; k < cells[c].span; k++) { cells[c + k].used = tex_clock; cells[c + k].frame = gpu_frames; }
    }
    else if (c >= WCELL0 && c < CELLS) win_used_frame = gpu_frames;
    if ((e->key & 0x180) < 0x100) pal_touch(e->off);
}

#ifdef A7LOG
#define gw_tex gw_tex_
#endif
GPU_NW static void gw_tex(TokW *t, uint32_t tpage, uint32_t clut, uint32_t wkey, uint32_t aparam)
{
    int depth = (tpage >> 7) & 3;
    uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);

    SetupEnt *e = &setup_tab[(key ^ (key >> 9) ^ wkey ^ (wkey >> 11)) & (SETUP_N - 1)];
    uint32_t param, off = 0;
    if (e->key == key && e->wkey == wkey && e->gen == setup_gen) {
        param = e->param; off = e->off;
        set_mark(e);
#ifdef A7LOG
        extern uint32_t rs_hit; rs_hit++;
#endif
    }
    else if (aparam) {
        int zero0;
        param = aparam; off = pal_get(clut, 3, &zero0);
        e->key = key; e->wkey = wkey; e->gen = setup_gen; e->param = param; e->off = off; e->frame = gpu_frames;
    }
#ifndef MISS_CHECK
    else if (!panel_trees && depth < 2 && !tex_req_hi && !tex_req_low && TREE_ZERO0
             && vram_get((int)(clut & 0x3F) * 16, (int)(clut >> 6) & 0x1FF) == 0) {

        param = blank_param; off = 0;
        e->key = key; e->wkey = wkey; e->gen = setup_gen; e->param = param; e->off = off; e->frame = gpu_frames;
    }
#endif
    else {
        uint32_t wp = (wkey & 0x80000000u) ? wtex_get(tpage, depth, wkey) : 0;
        static uint8_t rmap[256], pswap[32];
        const uint8_t *rm = NULL;
        uint32_t pk = 0;
        int need_rm = 0;
        if (wp) param = wp;
        else {

            uint32_t band = (wkey & 0xE0000000u) == 0x20000000u ? wkey & 0x3FF : 0x300, vb = band;
            if (depth < 2 && clut_remap(clut, depth, rmap) && zero_used(tpage & 31, depth, band, rmap)) {
#ifndef MISS_CHECK
                extern volatile int panel_trees;
                if (!panel_trees) {
                    e->key = key; e->wkey = wkey; e->gen = setup_gen; e->param = blank_param; e->off = 0; e->frame = gpu_frames;
                    if (depth < 2) tw_cmd(t, 0x2B, 0);
                    tw_cmd(t, 0x2A, blank_param);
                    return;
                }
#endif
                rm = rmap; need_rm = 1;
                uint32_t ks = tex_rkey & ~1u;
                if (depth == 0 && !(tex_rkey & 1) && ks && !(ks & (ks - 1))) pswap[tpage & 31] = (uint8_t)__builtin_ctz(ks);
            }
            else if (ZFIX_AB && depth == 0 && pswap[tpage & 31] && vram_get((int)(clut & 0x3F) * 16, (int)(clut >> 6) & 0x1FF)) {

                uint32_t k = pswap[tpage & 31];
                for (int i = 0; i < 16; i++) rmap[i] = (uint8_t)i;
                rmap[0] = (uint8_t)k; rmap[k] = 0;
                tex_rkey = 1u << k; rm = rmap; pk = k;
            }
            int cell = -1;

            static struct { uint32_t k1, k2, frame; } zf[32];
            uint32_t zk1 = (tpage & 31) | (uint32_t)depth << 5 | (band & 0x3FF) << 7 | 1u << 31, zk2 = tex_rkey;
            unsigned zs = ((zk1 ^ zk2 * 40503u) * 2654435761u) >> 27;
            if (rm && zf[zs].k1 == zk1 && zf[zs].k2 == zk2 && gpu_frames - zf[zs].frame < ZF_WAIT) { rm = NULL; pk = 0; gpu_zfix_fall++; }
            if (rm) {

                int lo = tex_req_low, hi = tex_req_hi;
                uint32_t miss = gpu_tex_misses;
                tex_req_low = 1; tex_req_hi = 0; tex_rmap = rm;
                cell = tex_get(tpage & 31, depth, clut, band, &vb);
#ifndef TEX_RM_RETRY
#define TEX_RM_RETRY 1
#endif
#ifndef TEX_RM_IDLE2
#define TEX_RM_IDLE2 3
#endif
                if (cell < 0 && TEX_RM_RETRY && tex_fail_frame != gpu_frames) {
                    tex_req_low = 0; tex_rm_idle = TEX_RM_IDLE2;
                    cell = tex_get(tpage & 31, depth, clut, band, &vb);
                    tex_rm_idle = 8;
                }
                tex_req_low = lo; tex_req_hi = hi; tex_rmap = NULL;
                if (cell < 0) { rm = NULL; pk = 0; gpu_tex_misses = miss; gpu_zfix_fall++; vb = band; zf[zs].k1 = zk1; zf[zs].k2 = zk2; zf[zs].frame = gpu_frames; }
            }
#ifndef RM_BLANK
#define RM_BLANK 1
#endif
            if (RM_BLANK && need_rm && !rm) {

                e->key = key; e->wkey = wkey; e->gen = setup_gen; e->param = blank_param; e->off = 0; e->frame = gpu_frames;
                tw_cmd(t, 0x2B, 0);
                tw_cmd(t, 0x2A, blank_param);
                return;
            }
            if (!rm) cell = tex_get(tpage & 31, depth, clut, band, &vb);
            if (cell < 0) { EV('T', (tpage & 0x1FF) | (uint32_t)depth << 9 | (uint32_t)tex_req_hi << 12, 1);
#ifdef MISS_CHECK
                              tw_cmd(t, 0x2A, miss_param); return; }
#else
                              tw_cmd(t, 0x2A, 0); return; }
#endif
            uint32_t fmt = depth == 0 ? 3 : depth == 1 ? 4 : 7;
            uint32_t addr = (uint32_t)(cell * UNIT) >> 3;
            if (TEX_HALF && !tex_key_full(tpage, clut))
                param = addr | ((uint32_t)(5 - TEX_RSHIFT) << 20) | ((uint32_t)(5 - TEX_RSHIFT) << 23) | (fmt << 26) | 1u << 30;
            else if (depth == 0)
                param = addr | (TEXTURE_SIZE_256 << 20) | ((2 + ((vb >> 8) & 3)) << 23) | (fmt << 26) | 1u << 17;
            else param = addr | (TEXTURE_SIZE_256 << 20) | (TEXTURE_SIZE_256 << 23) | (fmt << 26);
        }
        if (depth < 2) {
            int zero0;
            off = pal_get_(clut, depth, &zero0, rm, pk);
            if (zero0) param |= GL_TEXTURE_COLOR0_TRANSPARENT;
        }
        e->key = key; e->wkey = wkey; e->gen = setup_gen; e->param = param; e->off = off; e->frame = gpu_frames;
    }

    if (depth < 2) tw_cmd(t, 0x2B, off >> 4);
    tw_cmd(t, 0x2A, param);
}
#ifdef A7LOG
#undef gw_tex
uint32_t rs_tok, rs_hit, rs_tex_t;
GPU_NW static void gw_tex(TokW *t, uint32_t tpage, uint32_t clut, uint32_t wkey, uint32_t aparam)
{
    extern uint32_t hw_sysclk(void);
    uint32_t t0 = hw_sysclk(); rs_tok++;
    gw_tex_(t, tpage, clut, wkey, aparam);
    rs_tex_t += hw_sysclk() - t0;
}
#endif

static uint32_t gw_res_done;
static intptr_t gw_uoff;
GPU_NW static void gw_resolve_range(GwShared *src, uint32_t from, uint32_t to, intptr_t woff)
{
    extern uint32_t hw_sysclk(void);
    uint32_t t0r = hw_sysclk();
    for (uint32_t i = from; i < to; i++) {
        GwTok tk = src->tok[i], *k = &tk;
        TokW t = { (uint32_t *)((intptr_t)k->pos + woff), 0, 0 };
#ifdef A7LOG
        uint32_t tk0_ = hw_sysclk();
#endif
        switch (k->kind & 0xFF) {
        case TK_TEX:
            if (k->kind & 0x10000) {
                uint32_t m = (k->kind >> 8) & 0xFF, ap = atex_param(k->a, k->b, k->c), alpha, wkey = k->c;
                if (ap) alpha = m >= 0x80 ? 31 : (m >> 2 < 1 ? 1 : m >> 2);
                else {
                    alpha = m >= 0x80 ? 16 : (m >> 2 < 1 ? 1 : m >> 2 > 16 ? 16 : m >> 2);
                    uint32_t y = k->c & 0xFF, h = 8u << ((k->c >> 8) & 7), l = 0;
                    if (h < 32) h = 32;
                    while ((32u << l) < h) l++;
                    if (y + h > 256) y = 256 - h;
                    wkey = 0x20000000u | y | l << 8;
                }
                tw_cmd(&t, 0x29, (k->d & ~(31u << 16)) | alpha << 16);
                gw_tex(&t, k->a, k->b, wkey, ap);
            }
            else { tex_req_low = (k->kind >> 24) & 1; tex_req_hi = (k->kind >> 25) & 1; gw_tex(&t, k->a, k->b, k->c, 0); tex_req_low = tex_req_hi = 0; }
            break;
        case TK_UNTEX:
            if (cur_tex_param) { tw_cmd(&t, 0x2A, 0); cur_tex_param = 0; }
            break;
        case TK_FILL: {
            int x = (int)(k->a & 0xFFFF), y = (int)(k->a >> 16), wd = (int)(k->b & 0xFFFF), ht = (int)(k->b >> 16);
            uint32_t c = k->c; fill_n++; fill_px += (k->b & 0xFFFF) * (k->b >> 16);
            uint16_t v = (uint16_t)(((c >> 3) & 0x1F) | ((c >> 11) & 0x1F) << 5 | ((c >> 19) & 0x1F) << 10);

            static struct { uint32_t a, b, c, sum, allocs; } fm[4];
            static uint32_t fm_i;
            int memo = FILL_MEMO && wd > 0 && ht > 0 && x + wd <= 1024 && y + ht <= 512;
            uint32_t sum = 0;
            int bx0 = x >> 6, bx1 = (x + wd - 1) >> 6, by0 = y >> 4, by1 = (y + ht - 1) >> 4;
            if (memo) {
                for (int by = by0; by <= by1; by++) for (int bx = bx0; bx <= bx1; bx++) sum += blk_gen[by][bx];
                int hit = 0;
                for (int i = 0; i < 4; i++)
                    if (fm[i].a == k->a && fm[i].b == k->b && fm[i].c == c && fm[i].sum == sum && fm[i].allocs == page_allocs) hit = 1;
                if (hit) { fill_skips++; break; }
            }

            uint32_t vw = v | (uint32_t)v << 16;
            for (int xx = x; xx < x + wd; ) {
                int rx = xx & 1023, n = 64 - (rx & 63);
                if (n > x + wd - xx) n = x + wd - xx;
                for (int yy = y; yy < y + ht; ) {
                    int ry = yy & 511, rows = 256 - (ry & 255);
                    if (rows > y + ht - yy) rows = y + ht - yy;
                    uint16_t *pg = page_get(rx, ry, 0);
                    if (pg) {
                        uint16_t *d = pg + (ry & 255) * 64 + (rx & 63);
                        int lead = ((uintptr_t)d & 2) ? 1 : 0, m = (n - lead) >> 1, tail = (n - lead) & 1;
                        for (int r = 0; r < rows; r++, d += 64) {
                            if (lead) d[0] = v;
                            uint32_t *q = (uint32_t *)(d + lead);
                            int i = m;
                            for (; i >= 4; i -= 4, q += 4) { q[0] = vw; q[1] = vw; q[2] = vw; q[3] = vw; }
                            for (; i > 0; i--) *q++ = vw;
                            if (tail) *(uint16_t *)q = v;
                        }
                    }
                    yy += rows;
                }
                xx += n;
            }
            if (wd > 0 && ht > 0 && x + wd <= 1024 && y + ht <= 512) {
                int bx0 = x >> 6, bx1 = (x + wd - 1) >> 6, by0 = y >> 4, by1 = (y + ht - 1) >> 4;
                for (int by = by0; by <= by1; by++) for (int bx = bx0; bx <= bx1; bx++) blk_gen[by][bx]++;
                if (memo) {
                    uint32_t i = 0;
                    while (i < 4 && !(fm[i].a == k->a && fm[i].b == k->b)) i++;
                    if (i == 4) i = fm_i++ & 3;
                    fm[i].a = k->a; fm[i].b = k->b; fm[i].c = c; fm[i].allocs = page_allocs;
                    fm[i].sum = sum + (uint32_t)((by1 - by0 + 1) * (bx1 - bx0 + 1));
                }
            }
            else page_allocs++;

#ifndef FILL_INVAL
#define FILL_INVAL 1
#endif
            if (FILL_INVAL && wd > 0 && ht > 0 && !(x + wd <= 320 && y + ht <= 480)) {
                tex_invalidate_rect(x, y, wd, ht);
                pal_invalidate_rows(y, ht);
                fill_inval++;
            }
            break;
        }
        case TK_COPY: {
#ifdef VLOG
            if (k->a != k->b) { extern volatile uint32_t vlog[]; uint32_t i = vlog[2]++ & 63; vlog[4 + i * 4] = gpu_frames | 1u << 28; vlog[5 + i * 4] = k->a; vlog[6 + i * 4] = k->b; vlog[7 + i * 4] = k->c; }
#endif
            int sx = k->a & 0x3FF, sy = (k->a >> 16) & 0x1FF, dx = k->b & 0x3FF, dy = (k->b >> 16) & 0x1FF;
            int w = k->c & 0x3FF, h = (k->c >> 16) & 0x1FF;
            if (!w) w = 1024;
            if (!h) h = 512;
            copy_n++; copy_px += (uint32_t)(w * h); copy_last[(copy_n & 1) * 3] = k->a; copy_last[(copy_n & 1) * 3 + 1] = k->b; copy_last[(copy_n & 1) * 3 + 2] = k->c;

            if (sx == dx && sy == dy) { copy_skips++; break; }
            int flat = sx + w <= 1024 && dx + w <= 1024 && sy + h <= 512 && dy + h <= 512;
            int apart = sx + w <= dx || dx + w <= sx || sy + h <= dy || dy + h <= sy;

            static struct { uint32_t a, b, c, ss, ds, allocs; } cm[4];
            static uint32_t cm_i;
            #define BLK_SUM(X, Y, W, H) ({ uint32_t s_ = 0; for (int by = (Y) >> 4; by <= ((Y) + (H) - 1) >> 4; by++) for (int bx = (X) >> 6; bx <= ((X) + (W) - 1) >> 6; bx++) s_ += blk_gen[by][bx]; s_; })
            if (FILL_MEMO && flat && apart) {
                uint32_t ss = BLK_SUM(sx, sy, w, h), ds = BLK_SUM(dx, dy, w, h);
                int hit = 0;
                for (int i = 0; i < 4; i++)
                    if (cm[i].a == k->a && cm[i].b == k->b && cm[i].c == k->c && cm[i].ss == ss && cm[i].ds == ds && cm[i].allocs == page_allocs) hit = 1;
                if (hit) { copy_skips++; break; }

                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; ) {
                        int n = 64 - ((sx + x) & 63), n2 = 64 - ((dx + x) & 63);
                        if (n2 < n) n = n2;
                        if (n > w - x) n = w - x;
                        uint16_t *sp = page_get(sx + x, sy + y, 0);
                        if (sp) {
                            uint16_t *dp = page_get(dx + x, dy + y, 1);
                            if (dp) memcpy(dp + ((dy + y) & 255) * 64 + ((dx + x) & 63), sp + ((sy + y) & 255) * 64 + ((sx + x) & 63), (size_t)n * 2);
                        }
                        x += n;
                    }
                for (int by = dy >> 4; by <= (dy + h - 1) >> 4; by++) for (int bx = dx >> 6; bx <= (dx + w - 1) >> 6; bx++) blk_gen[by][bx]++;
                uint32_t i = 0;
                while (i < 4 && !(cm[i].a == k->a && cm[i].b == k->b && cm[i].c == k->c)) i++;
                if (i == 4) i = cm_i++ & 3;
                cm[i].a = k->a; cm[i].b = k->b; cm[i].c = k->c; cm[i].allocs = page_allocs;
                cm[i].ss = BLK_SUM(sx, sy, w, h); cm[i].ds = BLK_SUM(dx, dy, w, h);
            }
            else
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    if (page_get(sx + x, sy + y, 0)) vram_put(dx + x, dy + y, vram_get(sx + x, sy + y));
            #undef BLK_SUM
            tex_invalidate_rect(dx, dy, w, h);
            pal_invalidate_rows(dy, h);
            break;
        }
        }
#ifdef A7LOG
        { uint32_t kk_ = k->kind & 0xFF; res_k[kk_ < 7 ? kk_ : 7] += hw_sysclk() - tk0_; res_kn[kk_ < 7 ? kk_ : 7]++; }
#endif
        tw_end(&t);
    }
    gw_res_done = to;
    gw_res_t += hw_sysclk() - t0r;
}

GPU_NW static void set_mark(SetupEnt *e);
GPU_NW static void gw_resolve(void)
{
    GwState *s = &gw_sh.st;
    if (s->tok_n > gw_res_done) gw_resolve_range(&gw_sh, gw_res_done, s->tok_n, 0);
    for (uint32_t i = 0; i < s->touch_n; i++) {
        SetupEnt *e = &setup_tab[gw_sh.touch[i]];
        if (e->gen == setup_gen) set_mark(e);
    }
    s->touch_n = 0;
    s->tok_n = 0; gw_res_done = 0;
    gw_e1 = s->texpage_e1;
}

#ifndef T5_DIRECT
#define T5_DIRECT 0
#endif
volatile int t5_direct = T5_DIRECT;
extern volatile int t5_3d;
volatile uint32_t dq_quads, dq_fall, t3_loads, t3_dslots;
#if T5_DIRECT
#define DQ_WORDS 0x8000
static uint32_t dq_buf[2][DQ_WORDS] __attribute__((aligned(32)));
static struct { uint32_t n, ot_top, ot_lo, ot_cnt, polys, last_key, last_wkey; int posted; uint32_t *h; int s; uint32_t ntok, last_pf, nq3, last_mk; } dq[2];
#define DQ_Q3 1500
static struct { uint32_t pos; uint16_t slot; } dq_q3[2][DQ_Q3];
#define DQ_TOK 1024
static struct { uint32_t pos, tpage, clut, wkey; } dq_tok[2][DQ_TOK];
static int dq_cur;
static uint32_t dq_main[2], dq_main_k, dq_seen;
static inline void dq_cmd(int b, uint32_t id)
{
    if (!dq[b].h || dq[b].s == 4) { dq[b].h = &dq_buf[b][dq[b].n++]; *dq[b].h = 0; dq[b].s = 0; }
    *dq[b].h |= id << (8 * dq[b].s++);
}
static inline void dq_par(int b, uint32_t v) { dq_buf[b][dq[b].n++] = v; }
static uint32_t dq_band(uint32_t tp, uint32_t lo, uint32_t hi)
{
    uint32_t ep = (gpu_frames >> 6) & 63, e = gw_u->pband[tp & 31];
    if ((e >> 10) == ep) {
        uint32_t a = e & 0xFF, h = 32u << ((e >> 8) & 3);
        if (a <= lo && hi < a + h) return 0x20000000u | (e & 0x3FF);
        lo = a < lo ? a : lo; hi = a + h - 1 > hi ? a + h - 1 : hi;
    }
    uint32_t a = lo, h = 32, l = 0;
    while (h < hi - lo + 1) { h <<= 1; l++; }
    if (a + h > 256) a = 256 - h;
    gw_u->pband[tp & 31] = (uint16_t)(a | l << 8 | ep << 10);
    return 0x20000000u | a | l << 8;
}
static void dq_open(int b)
{
    dq[b].n = 0; dq[b].h = NULL; dq[b].polys = 0; dq[b].last_key = 0; dq[b].posted = 0; dq[b].ntok = 0; dq[b].last_pf = GW_PF_OPAQUE; dq[b].nq3 = 0; dq[b].last_mk = ~0u;
    gch_wait_buf(dq_buf[b], dq_buf[b] + DQ_WORDS);
    dq_cmd(b, 0x60); dq_par(b, 0 | 0 << 8 | 255u << 16 | 191u << 24);
    dq_cmd(b, 0x10); dq_par(b, 0);
    dq_cmd(b, 0x16);
    int32_t m[16] = { 0 };
    m[0] = (int32_t)(((int64_t)2 << 24) / disp_w); m[5] = -(int32_t)(((int64_t)2 << 24) / disp_h);
    m[10] = GW_OTZ ? 600 : 4096; m[12] = -4096; m[13] = 4096; m[15] = 4096;
    if (GW_W) { m[8] = m[12]; m[9] = m[13]; m[12] = m[13] = 0; m[10] = 0; m[11] = 4096; m[15] = 0; }
    for (int i = 0; i < 16; i++) dq_par(b, (uint32_t)m[i]);
    dq_cmd(b, 0x10); dq_par(b, 1);
    dq_cmd(b, 0x29); dq_par(b, GW_PF_OPAQUE);
}

int gpu_t5_quad(uint32_t ot, uint32_t col, const uint32_t *xy, const uint32_t *uv)
{
    uint32_t cmd = col >> 24;
    if (!t5_direct || (cmd & 2) || !GW_OTZ || t5_3d) { dq_fall++; return 0; }
    int b = dq_cur;
    ot &= 0x1FFFFC;
    if (!dq[b].ot_cnt || ot - dq[b].ot_lo >= 4 * dq[b].ot_cnt) {
        if (dq[b].n && dq[b].ot_cnt) { dq_fall++; return 0; }
        uint32_t i;
        for (i = 0; i < 8; i++) { uint32_t n = gw_u->ot_cnt[i], top = gw_u->ot_top[i];
            if (n && ot <= top && ot >= top - 4 * (n - 1)) { dq[b].ot_top = top; dq[b].ot_lo = top - 4 * (n - 1); dq[b].ot_cnt = n; break; } }
        if (i == 8) { dq[b].ot_cnt = 0; dq_fall++; return 0; }
    }
    if (dq[b].n == 0) dq_open(b);
    if (dq[b].n + 40 > DQ_WORDS) { dq_fall++; return 0; }
    uint32_t tpage = uv[1] >> 16, clut = uv[0] >> 16;
    int depth = (tpage >> 7) & 3;
    {
        static uint8_t rtmp[256];
        uint32_t rk = tex_rkey;
        int see = depth < 2 && clut_remap(clut, depth, rtmp);
        tex_rkey = rk;
        if (see) { dq_fall++; return 0; }
    }
    uint32_t wkey = 0;
    if (depth == 0) {
        uint32_t lo = 255, hi = 0;
        for (int i = 0; i < 4; i++) { uint32_t v = (uv[i] >> 8) & 0xFF; lo = v < lo ? v : lo; hi = v > hi ? v : hi; }
        wkey = dq_band(tpage, lo, hi);
    }
    uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);
    if (key != dq[b].last_key || wkey != dq[b].last_wkey) {
        if (dq[b].ntok >= DQ_TOK) { dq_fall++; return 0; }
        dq[b].h = NULL;
        dq_tok[b][dq[b].ntok].pos = dq[b].n; dq_tok[b][dq[b].ntok].tpage = tpage;
        dq_tok[b][dq[b].ntok].clut = clut; dq_tok[b][dq[b].ntok].wkey = wkey;
        dq[b].ntok++;
        for (int i = 0; i < 4; i++) dq_buf[b][dq[b].n + i] = 0;
        dq[b].n += 4;
        dq[b].last_key = key; dq[b].last_wkey = wkey;
    }
    int slot = (int)((ot - dq[b].ot_lo) >> 2);
    int z = GW_Z_OT1 - (int)(dq[b].ot_cnt * GW_OTZ_K) + slot * GW_OTZ_K + GW_OTZ_K - 1;
    dq_cmd(b, 0x40); dq_par(b, GW_QUAD);
    dq_cmd(b, 0x20); dq_par(b, (cmd & 1) ? 0x7FFF : gw_col(col, 1));
    static const int ord[4] = { 0, 1, 3, 2 };
    for (int k = 0; k < 4; k++) {
        int i = ord[k];
        dq_cmd(b, 0x22); dq_par(b, ((uv[i] >> 8 & 0xFF) << 4 << 16) | ((uv[i] & 0xFF) << 4));
        int x = (int32_t)(xy[i] << 21) >> 21, y = (int32_t)(xy[i] << 5) >> 21;
        uint32_t v = GW_WS(((uint32_t)(y & 0xFFFF) << 16) | (x & 0xFFFF), GW_D(z));
        if (k == 0) { dq_cmd(b, 0x23); dq_par(b, v); dq_par(b, (uint32_t)(GW_D(z) & 0xFFFF)); }
        else { dq_cmd(b, 0x25); dq_par(b, v); }
    }
    dq[b].polys++; dq_quads++;
    return 1;
}

volatile int t5_3d = 1;
static int32_t t3_base[16];
static uint32_t t3_gen;
void gpu_t5_obj(const int32_t *r, int32_t tx, int32_t ty, int32_t tz, uint32_t h, int32_t ofx, int32_t ofy)
{
    int64_t W = disp_w, H = disp_h;
    t3_gen++;
    for (int i = 0; i < 3; i++) {
        int64_t r0 = r[i], r1 = r[3 + i], r2 = r[6 + i];
        t3_base[i * 4 + 0] = (int32_t)((2 * (((int64_t)ofx * r2) >> 16) + 2 * (int64_t)h * r0) / W - r2);
        t3_base[i * 4 + 1] = (int32_t)(r2 - (2 * (((int64_t)ofy * r2) >> 16) + 2 * (int64_t)h * r1) / H);
        t3_base[i * 4 + 2] = 0;
        t3_base[i * 4 + 3] = (int32_t)r2;
    }
    t3_base[12] = (int32_t)((2 * (((int64_t)ofx * tz) >> 16) + 2 * (int64_t)h * tx) / W - tz);
    t3_base[13] = (int32_t)(tz - (2 * (((int64_t)ofy * tz) >> 16) + 2 * (int64_t)h * ty) / H);
    t3_base[14] = 0;
    t3_base[15] = tz;
}

volatile int32_t t3_err, t3_errx, t3_erry, t3_n;
volatile uint32_t dq_main_log[3];
static void dq_frame_log(void) { dq_main_log[0] = dq_main[0]; dq_main_log[1] = dq_main[1]; dq_main_log[2] = gw_u->ot_first; }
void gpu_t3_check(uint32_t xy, uint32_t z, uint32_t sxy)
{
    int64_t v[4] = { (int16_t)xy, (int16_t)(xy >> 16), (int16_t)z, 4096 };
    int64_t c[4];
    for (int j = 0; j < 4; j++) { c[j] = 0; for (int i = 0; i < 4; i++) c[j] += v[i] * t3_base[i * 4 + j]; }
    if (c[3] <= 0) return;
    int64_t sx = ((c[0] + c[3]) * disp_w) / (2 * c[3]), sy = ((c[3] - c[1]) * disp_h) / (2 * c[3]);
    int32_t gx = (int16_t)sxy, gy = (int16_t)(sxy >> 16);
    int32_t e = (int32_t)((sx - gx < 0 ? gx - sx : sx - gx) + (sy - gy < 0 ? gy - sy : sy - gy));
    t3_n++;
    if (e > t3_err) { t3_err = e; t3_errx = gx; t3_erry = gy; }
}

#ifndef T3_CULL
#define T3_CULL 1
#endif

int gpu_t5_quad3(uint32_t ot, uint32_t col, const uint32_t *xy, const uint32_t *zz, const uint32_t *uv, int flip, const uint32_t *gc, uint32_t texwin)
{
    uint32_t cmd = col >> 24;
    if (!t5_3d || (cmd & 2) || !GW_OTZ || GW_W) { dq_fall++; return 0; }
    int b = dq_cur;
    ot &= 0x1FFFFC;
    if (!dq[b].ot_cnt || ot - dq[b].ot_lo >= 4 * dq[b].ot_cnt) {
        if (dq[b].n && dq[b].ot_cnt) { dq_fall++; return 0; }
        uint32_t i;
        for (i = 0; i < 8; i++) { uint32_t n = gw_u->ot_cnt[i], top = gw_u->ot_top[i];
            if (n && ot <= top && ot >= top - 4 * (n - 1)) { dq[b].ot_top = top; dq[b].ot_lo = top - 4 * (n - 1); dq[b].ot_cnt = n; break; } }
        if (i == 8) { dq[b].ot_cnt = 0; dq_fall++; return 0; }
    }
    if (dq[b].n == 0) dq_open(b);
    if (dq[b].n + 64 > DQ_WORDS) { dq_fall++; return 0; }
    uint32_t tpage = uv[1] >> 16, clut = uv[0] >> 16;
    int depth = (tpage >> 7) & 3;
    {   static uint8_t rtmp[256];
        static uint32_t see_key = ~0u, see_frame; static int see_val;
        uint32_t sk = (clut & 0xFFFF) | (uint32_t)depth << 16;
        if (sk != see_key || see_frame != gpu_frames) {
            uint32_t rk = tex_rkey; see_val = depth < 2 && clut_remap(clut, depth, rtmp); tex_rkey = rk;
            see_key = sk; see_frame = gpu_frames;
        }
        if (see_val) { dq_fall++; return 0; } }
    uint32_t wkey = 0;
    texwin &= 0xFFFFF;
    if (texwin & 0x3FF) {
        uint32_t uvw[4] = { uv[0] & 0xFFFF, uv[1] & 0xFFFF, uv[2] & 0xFFFF, uv[3] & 0xFFFF };
        wkey = gw_win_key(texwin, uvw, 4);
        if (!wkey) { dq_fall++; return 0; }
    } else if (depth == 0) {
        uint32_t lo = 255, hi = 0;
        for (int i = 0; i < 4; i++) { uint32_t v = (uv[i] >> 8) & 0xFF; lo = v < lo ? v : lo; hi = v > hi ? v : hi; }
        wkey = dq_band(tpage, lo, hi);
    }
    uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);
    if (key != dq[b].last_key || wkey != dq[b].last_wkey) {
        if (dq[b].ntok >= DQ_TOK) { dq_fall++; return 0; }
        dq[b].h = NULL;
        dq_tok[b][dq[b].ntok].pos = dq[b].n; dq_tok[b][dq[b].ntok].tpage = tpage;
        dq_tok[b][dq[b].ntok].clut = clut; dq_tok[b][dq[b].ntok].wkey = wkey;
        dq[b].ntok++;
        for (int i = 0; i < 4; i++) dq_buf[b][dq[b].n + i] = 0;
        dq[b].n += 4;
        dq[b].last_key = key; dq[b].last_wkey = wkey;
    }
    int slot = (int)((ot - dq[b].ot_lo) >> 2);
    if (dq[b].nq3 >= DQ_Q3) { dq_fall++; return 0; }
    {
        uint32_t side = T3_CULL ? (flip ? 3u - T3_CULL : (uint32_t)T3_CULL) : 3u;
        uint32_t pf = side << 6 | GW_POLY_ALPHA(31);
        if (pf != dq[b].last_pf) { dq_cmd(b, 0x29); dq_par(b, pf); dq[b].last_pf = pf; }
    }
#ifdef T3_ONEMTX
    uint32_t mk = t3_gen << 12;
#else
    uint32_t mk = t3_gen << 12 | (uint32_t)slot;
    {   static uint32_t seen[32], sg; if (sg != t3_gen) { memset(seen, 0, sizeof seen); sg = t3_gen; }
        uint32_t s5 = (uint32_t)slot & 1023; if (!(seen[s5 >> 5] >> (s5 & 31) & 1)) { seen[s5 >> 5] |= 1u << (s5 & 31); t3_dslots++; } }
#endif
    if (mk != dq[b].last_mk) {
        dq[b].last_mk = mk;
        dq_cmd(b, 0x10); dq_par(b, 0);
        dq_cmd(b, 0x16);
        dq_q3[b][dq[b].nq3].pos = dq[b].n; dq_q3[b][dq[b].nq3].slot = (uint16_t)slot; dq[b].nq3++;
        for (int i = 0; i < 16; i++) {
            int32_t v = t3_base[i];
            if ((i & 3) == 2) v = 0;
            dq_par(b, (uint32_t)v);
        }
        t3_loads++;
    }
    dq_cmd(b, 0x40); dq_par(b, GW_QUAD);
    if (!gc || (cmd & 1)) { dq_cmd(b, 0x20); dq_par(b, (cmd & 1) ? 0x7FFF : gw_col(col, 1)); gc = NULL; }
    static const int ord[4] = { 0, 1, 3, 2 };
    for (int k = 0; k < 4; k++) {
        int i = ord[k];
        if (gc) { dq_cmd(b, 0x20); dq_par(b, gw_col(gc[i], 1)); }
        dq_cmd(b, 0x22); dq_par(b, ((uv[i] >> 8 & 0xFF) << 4 << 16) | ((uv[i] & 0xFF) << 4));
        dq_cmd(b, 0x23); dq_par(b, xy[i]); dq_par(b, zz[i] & 0xFFFF);
    }
    dq[b].polys++; dq_quads++;
    return 1;
}
__attribute__((noinline)) static void dq_drawotag(uint32_t madr)
{
    madr &= 0x1FFFFC;
    if (!dq_seen)
        for (int k = 0; k < 8; k++) if (gw_u->ot_cnt[k] && gw_u->ot_top[k] == madr) {
            dq_seen = 1;
            if (dq_main[0] != madr && dq_main[1] != madr) dq_main[dq_main_k++ & 1] = madr;
            break;
        }
    int b = dq_cur;
    if (dq[b].n && dq[b].ot_top == madr) {
        dq[b].posted = 1;
        dq_cur ^= 1;
        if (dq[dq_cur].posted) dq[dq_cur].posted = 0;
        dq[dq_cur].n = 0; dq[dq_cur].ot_cnt = 0;
    }
}

static void dq_resolve(void)
{
    for (int b = 0; b < 2; b++) if (dq[b].posted && dq[b].nq3) {
        int32_t zb = 0x7FFFFFFF;
        for (int k = 0; k < 8; k++) if (gw_u->ot_cnt[k] && gw_u->ot_top[k] == dq[b].ot_top) { zb = gw_u->ot_zb[k]; break; }
        if (zb == 0x7FFFFFFF) { dq[b].posted = 0; continue; }
        for (uint32_t q = 0; q < dq[b].nq3; q++) {
            uint32_t *m = &dq_buf[b][dq_q3[b][q].pos];
            int64_t zc = (int64_t)(zb + dq_q3[b][q].slot * GW_OTZ_K + GW_OTZ_K - 1) * 600;
            for (int i = 0; i < 4; i++) m[i * 4 + 2] = (uint32_t)(int32_t)((zc * (int32_t)m[i * 4 + 3]) >> 24);
        }
    }
    for (int b = 0; b < 2; b++) if (dq[b].posted)
        for (uint32_t i = 0; i < dq[b].ntok; i++) {
            TokW t = { &dq_buf[b][dq_tok[b][i].pos], 0, 0 };
            gw_tex(&t, dq_tok[b][i].tpage, dq_tok[b][i].clut, dq_tok[b][i].wkey, 0);
            tw_end(&t);
        }
}
static uint32_t dq_posted_polys(void) { uint32_t p = 0; for (int b = 0; b < 2; b++) if (dq[b].posted) p += dq[b].polys; return p; }
static void dq_chain(void)
{
    for (int b = 0; b < 2; b++) {
        if (!dq[b].posted) continue;
        if (dq[b].h == &dq_buf[b][dq[b].n - 1]) dq_par(b, 0);
        gch_add(dq_buf[b], dq[b].n);
        dq[b].posted = 0; dq[b].n = 0; dq[b].ot_cnt = 0;
    }
}
#endif

#ifndef POLL_GAP
#define POLL_GAP 256
#endif
static inline void gw_poll_gap(void)
{
    for (int i = POLL_GAP; i > 0; i--) __asm__ volatile("nop");
}

__attribute__((noinline)) static void gw_take_(int site)
{
    if (!gw_out) return;
    extern uint32_t hw_sysclk(void);
    uint32_t t0 = hw_sysclk();

    if (gw_u->tail != gw_u->head) gw_u->stop = 1;
    while (gw_u->tail != gw_u->head) gw_poll_gap();
    uint32_t dt = hw_sysclk() - t0;
    gw_wait_t += dt;
    if (dt > gw_wait_max) gw_wait_max = dt;
    (void)site;
    gxq_p = gw_u->q; gxq_tch = gxq_p; gxq_slot = 4; gxq_hdr = NULL;
    gw_out = 0;
    gw_u->tok_pub = 0;
    uint32_t r = gw_u->resume;
    if (r) {
        uint32_t j = gw_u->stop_job, h = gw_u->head;
        gw_u->resume = 0;
        gw_u->steals++;
        uint32_t ts = hw_sysclk();
        gw_walk(rr_ram, (r & 0x1FFFFC) | 0x80000000u);
        for (uint32_t k = j + 1; k != h; k++) gw_walk(rr_ram, gw_u->madr[k % GW_JOBS]);
        gw_steal_t += hw_sysclk() - ts;
    }
    gw_u->stop = 0;
    gw_resolve();
}

static void gpu_idle(void)
{
    if (!gw_out) return;
    if (gw_u->tail == gw_u->head) gw_take();
}

#ifndef IDLE_STEAL
#define IDLE_STEAL 0
#endif
uint32_t gpu_idle_steals;
void gpu_idle_steal(void)
{
    if (!IDLE_STEAL || !gw_out) return;
    if (gw_u->tail != gw_u->head) gpu_idle_steals++;
    gw_take();
}
volatile uint32_t gpu_idle_clk;

void gpu_wait_vblank(void)
{
    extern uint32_t hw_frames(void);
    extern uint32_t hw_sysclk(void);
    uint32_t f = hw_frames(), t0 = hw_sysclk();
    while (hw_frames() == f) {
        gpu_idle();
        swiIntrWait(0, IRQ_VBLANK | IRQ_IPC_SYNC);
    }
    gpu_idle_clk += hw_sysclk() - t0;
}
static void gw_ipc_irq(void) { }

void gpu_ot_note(uint32_t top, uint32_t n)
{
    top &= 0x1FFFFC;
    for (int k = 0; k < 8; k++) if (gw_u->ot_top[k] == top) { gw_u->ot_cnt[k] = n; return; }
    uint32_t k = gw_u->ot_k++ & 7;
    gw_u->ot_cnt[k] = 0; gw_u->ot_top[k] = top; gw_u->ot_cnt[k] = n;
}
static void gw_post(uint32_t madr)
{
    if (!gw_out) {
        if (gxq_hdr) { *gxq_hdr = gxq_h; gxq_hdr = NULL; }
        gxq_slot = 4;
        if (gxq_p + 20000 >= gxq_end) gxq_kick(-1);
        while ((uintptr_t)gxq_p & 31) *gxq_p++ = 0;
        gw_u->q = gxq_p; gw_u->q_end = gxq_end;
        gw_out = 1;
    }
    while (gw_u->head - gw_u->tail >= GW_JOBS) gw_poll_gap();
    gw_u->madr[gw_u->head % GW_JOBS] = madr;
    gw_u->post_vc[gw_u->head % GW_JOBS] = REG_VCOUNT;
    DC_FlushAll();
    gw_u->head = gw_u->head + 1;
    IPC_SendSync(1);
    gw_jobs++;
}
static void gw_init(void)
{
    gw_u = (GwShared *)memUncached(&gw_sh);
    gw_uoff = (intptr_t)gw_u - (intptr_t)&gw_sh;
    GwState *s = &gw_sh.st;
    s->area_x1 = 319; s->area_y1 = 239; s->trans_id = 1; s->depth_z = GW_OTZ ? GW_Z_TOP : 4000; s->z_floor = -27000;
    s->cur_poly_fmt = 0xFFFFFFFF; s->tex_on = 1;
    gw_sh.ram = rr_ram;
    gw_sh.set_gen = 1;
    DC_FlushAll();
    irqSet(IRQ_IPC_SYNC, gw_ipc_irq);
    REG_IPC_SYNC = IPC_SYNC_IRQ_ENABLE;
    irqEnable(IRQ_IPC_SYNC);
#ifdef GXQ_DMA
    irqSet(IRQ_DMA1, gch_irq);
    irqEnable(IRQ_DMA1);
#endif
    fifoSendValue32(FIFO_USER_01, (uint32_t)&gw_sh);
}
static int gw_arm7(void)
{
    if (!gw_arm7_ok && fifoCheckValue32(FIFO_USER_01)) gw_arm7_ok = fifoGetValue32(FIFO_USER_01) == 0x7A7A;
    return gw_arm7_ok;
}

GPU_HOT void gpu_gp0(uint32_t v)
{
    if (img_i < img_n) {
        for (int k = 0; k < 2 && img_i < img_n; k++, img_i++) {
            vram_put(img_x + img_i % img_w, img_y + img_i / img_w, (uint16_t)v);
            v >>= 16;
        }
        return;
    }
    gw_take();
    int r = gw_gp0(v);
    if (r == 0xA0) {
        const uint32_t *pk = gw_sh.st.pk;
        img_x = pk[1] & 0x3FF; img_y = (pk[1] >> 16) & 0x1FF;
        img_w = pk[2] & 0x3FF; img_h = (pk[2] >> 16) & 0x1FF;
        if (!img_w) img_w = 1024;
        if (!img_h) img_h = 512;
        img_i = 0; img_n = img_w * img_h;
#ifdef VLOG
        { extern volatile uint32_t vlog[]; uint32_t i = vlog[2]++ & 63; vlog[4 + i * 4] = gpu_frames | 2u << 28; vlog[5 + i * 4] = pk[1]; vlog[6 + i * 4] = pk[2]; vlog[7 + i * 4] = 0; }
#endif
        tex_invalidate_rect(img_x, img_y, img_w, img_h);
        pal_invalidate_rows(img_y, img_h);
        gpu_uploads++;
    }
    else if (r == 0xC0) {
        const uint32_t *pk = gw_sh.st.pk;
        rd_x = pk[1] & 0x3FF; rd_y = (pk[1] >> 16) & 0x1FF;
        rd_w = pk[2] & 0x3FF; rd_h = (pk[2] >> 16) & 0x1FF;
        if (!rd_w) rd_w = 1024;
        if (!rd_h) rd_h = 512;
        rd_i = 0; rd_n = rd_w * rd_h;
    }
    if (gw_sh.st.tok_n) gw_resolve();
}
uint32_t gpu_read(void)
{
    if (rd_i >= rd_n) return 0;
    uint32_t v = 0;
    for (int k = 0; k < 2 && rd_i < rd_n; k++, rd_i++)
        v |= (uint32_t)vram_get(rd_x + rd_i % rd_w, rd_y + rd_i / rd_w) << (16 * k);
    return v;
}

static uint32_t gp1_mode, disp_start;
static int field;
uint32_t gpu_stat(void)
{
    field ^= 1;
    return 0x1C000000 | 0x00002000 | (gw_e1 & 0x7FF) | ((gp1_mode & 0x3F) << 17) | ((gp1_mode & 0x40) << 10) | ((uint32_t)field << 31);
}

void gpu_gp1(uint32_t v)
{
    extern volatile uint32_t gpu_gp1_count;
    gpu_gp1_count++;
    switch (v >> 24) {
    case 0x00: gw_take(); gw_sh.st.pk_n = 0; img_n = img_i = 0; gw_sh.st.line_mode = 0; break;
    case 0x01: gw_take(); gw_sh.st.pk_n = 0; img_n = img_i = 0; gw_sh.st.line_mode = 0; break;
    case 0x05: if ((v & 0x7FFFF) != disp_start || gw_out || gw_sh.st.prims_frame) { disp_start = v & 0x7FFFF; frame_end(); } break;
    case 0x08: {
        static const int widths[4] = { 256, 320, 512, 640 };
        gp1_mode = v & 0xFF;
        int w = (v & 0x40) ? 368 : widths[v & 3], h = (v & 0x04) ? 480 : 240;
        if (w != disp_w || h != disp_h) { gw_take(); disp_w = w; disp_h = h; set_projection(); printf("gpu: display %dx%d\n", w, h); }
        break;
    }
    }
}

volatile uint32_t gpu_dma_count, gpu_gp1_count;
static void gpu_dma_(uint32_t madr, uint32_t bcr, uint32_t chcr);
RR_PIN void gpu_dma(uint32_t madr, uint32_t bcr, uint32_t chcr)
{
    PROF_BEGIN();
    extern uint32_t hw_sysclk(void);
    uint32_t t0 = hw_sysclk();
    gpu_dma_(madr, bcr, chcr);
    gpu_walk_t += hw_sysclk() - t0;
    PROF_END(0);
}
GPU_HOT static void gpu_dma_(uint32_t madr, uint32_t bcr, uint32_t chcr)
{
    gpu_dma_count++;
    int sync = (chcr >> 9) & 3, to_gpu = chcr & 1;
#if T5_DIRECT
    if (sync == 2) dq_drawotag(madr);
#endif
#ifdef OT_LOG
    if (sync == 2) { extern uint32_t ot_draw[8], ot_draw_n, ot_seq[8], ot_seq_n;
      int k; for (k = 0; k < (int)ot_draw_n; k++) if (ot_draw[k] == (madr & 0x1FFFFC)) break;
      if (k == (int)ot_draw_n && ot_draw_n < 8) ot_draw[ot_draw_n++] = madr & 0x1FFFFC;
      if (ot_seq_n < 8) ot_seq[ot_seq_n++] = (uint32_t)k; }
#endif
    madr &= 0x1FFFFC;
    if (sync == 2) {
        if (gw_async && gw_arm7()) { gw_post(madr); return; }
        gw_take();
        gw_walk(rr_ram, madr);
        if (gw_sh.st.tok_n) gw_resolve();
        return;
    }
    gw_take();
    uint32_t words = sync == 1 ? (bcr & 0xFFFF) * (bcr >> 16) : (bcr & 0xFFFF);
    if (!words) words = 0x10000;
    for (uint32_t i = 0; i < words; i++, madr = (madr + 4) & 0x1FFFFC) {
        if (to_gpu) gpu_gp0(*(uint32_t *)(rr_ram + madr));
        else *(uint32_t *)(rr_ram + madr) = gpu_read();
    }
}

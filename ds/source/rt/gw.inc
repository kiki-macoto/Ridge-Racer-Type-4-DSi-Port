#ifndef GW_TYPES
#define GW_TYPES
#define GW_TOK_MAX 2048
#define GW_PRIM_MAX 4096
#define GW_JOBS 8
enum { TK_TEX = 1, TK_UNTEX, TK_FILL, TK_COPY };

typedef struct { uint32_t *pos; uint32_t kind, a, b, c, d; } GwTok;

typedef struct {
    int area_x0, area_y0, area_x1, area_y1, off_x, off_y;
    uint32_t texpage_e1, texwin;
    int depth_z, trans_id;
    uint32_t cur_poly_fmt, setup_key, setup_wkey, tex_on, add_k;
    uint32_t pk[16];
    int pk_n, pk_need, line_mode, skip;
    uint32_t prims, prims_frame, vtx_frame;
    uint32_t ot_walks, ot_nodes, gp0_words, unsupported, q_over, bad_nodes;
    uint32_t tok_n, prim_n, touch_n;
    uint32_t frame_no;
    uint32_t last_param, last_valid;
    int fb_w, fb_h;
    int base_x, base_y;
    uint32_t vp_a, vp_b;
    uint16_t pband[32];
    int subarea;
    int req_hi;
    uint32_t big_n, big_w0, big_tp;
    uint32_t ot_lo, ot_n;
    int ot_zbase, z_floor;
    uint32_t z_over;
    int ot_seen;
    int hud_pref, hud_on, hud_seen;
    uint32_t spr_pages;
    uint32_t hud_n;

    uint32_t scr_col, scr_base, scr_ref; int scr_kind;
} GwState;

#define GW_HUD_MAX 160
static const int16_t gw_hud_reg[4][7] = {
    {  10,  12,  70,  52,     6,   6, 4 },
    { 228,  12, 318,  80,   162,   4, 2 },
    {   6, 172,  62, 228,    24, 100, 3 },
    { 234, 154, 315, 232,   131,  74, 3 },
};

#ifndef GW_OTZ
#define GW_OTZ 1
#endif
#define GW_OTZ_K 16
#define GW_Z_TOP 27000
#define GW_Z_OT1 26000
#define GW_Z() gw_z()

#ifndef GW_W
#define GW_W 0
#endif
#define GW_D(z) (GW_W ? 4096 + (((z) + 27000) >> 1) : (z))
static inline uint32_t GW_WS(uint32_t v, int d)
{
    if (!GW_W) return v;
    int x = ((int32_t)(int16_t)v * d) >> 12, y = ((int32_t)(int16_t)(v >> 16) * d) >> 12;
    return ((uint32_t)(y & 0xFFFF) << 16) | (x & 0xFFFF);
}
#ifdef EVLOG
#define GW_EV_BIG(x0, y0, x1, y1, w0, tp, rawtex) do { if ((x1) - (x0) >= 288 && (y1) - (y0) >= 216) gw_ev_big((w0), (tp), (rawtex)); } while (0)
#else
#define GW_EV_BIG(x0, y0, x1, y1, w0, tp, rawtex) ((void)0)
#endif

#define GW_SET_N 1024
#define GW_TOUCH_MAX 1024
typedef struct { uint32_t key, wkey, gen, param, off, frame; } GwSetup;
static inline uint32_t gw_set_hash(uint32_t key, uint32_t wkey) { return (key ^ (key >> 9) ^ wkey ^ (wkey >> 11)) & (GW_SET_N - 1); }
typedef struct {
    volatile uint32_t head, tail;
    volatile uint32_t madr[GW_JOBS];
    uint32_t *volatile q, *volatile q_end;
    uint8_t *ram;
    volatile uint32_t busy_t, lat_t, busy_max;
    volatile uint32_t post_vc[GW_JOBS];
    volatile uint32_t prof7[4];
    volatile uint32_t stop, resume;
    volatile uint32_t stop_job, steals;
    volatile uint32_t ot_top[8], ot_cnt[8], ot_k;
    volatile uint16_t pband[32];
    volatile uint32_t ot_first;
    volatile int32_t ot_zb[8];

    GwState st __attribute__((aligned(32)));
    volatile uint32_t tok_pub;
    uint32_t pad1[7];
    uint32_t scratch[64];
    volatile uint32_t set_gen;
    uint32_t pad2[7];
    GwSetup set[GW_SET_N] __attribute__((aligned(32)));
    uint16_t touch[GW_TOUCH_MAX] __attribute__((aligned(32)));
    GwTok tok[GW_TOK_MAX] __attribute__((aligned(32)));
    uint32_t *prim_z[GW_PRIM_MAX] __attribute__((aligned(32)));
    uint8_t prim_nv[GW_PRIM_MAX] __attribute__((aligned(32)));

    uint32_t hud[GW_HUD_MAX * 8] __attribute__((aligned(32)));
} GwShared;
#define GW_POLY_CULL_NONE (3u << 6)
#define GW_POLY_ALPHA(n) ((uint32_t)(n) << 16)
#define GW_POLY_ID(n) ((uint32_t)(n) << 24)
#define GW_PF_OPAQUE (GW_POLY_CULL_NONE | GW_POLY_ALPHA(31) | GW_POLY_ID(0))
#define GW_TRI 0
#define GW_QUAD 1
typedef struct { uint32_t w0, w1, area, idx, x0, y0, x1, y1; } GwBig;
extern GwBig gw_big[8];
#endif

#ifdef GW_IMPL
#define S (*GW_S)
#ifndef GW_STOP
#define GW_STOP() 0
#endif
#ifndef GW_HDR
#define GW_HDR(ram, a) (*(const uint32_t *)((ram) + (a)))
#endif
#ifndef GW_FN_COLD
#define GW_FN_COLD GW_FN
#endif
#ifndef GW_PB
#define GW_PB(k) ((void)0)
#define GW_PE(k) ((void)0)
#endif

static inline uint32_t gw_col(uint32_t c, int textured)
{
    int r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF;
    if (textured) { r >>= 2; g >>= 2; b >>= 2; if (r > 31) r = 31; if (g > 31) g = 31; if (b > 31) b = 31; }
    else { r >>= 3; g >>= 3; b >>= 3; }
    return r | g << 5 | b << 10;
}
static inline int gw_bright(uint32_t c)
{
    int r = c & 0xFF, g = (c >> 8) & 0xFF, b = (c >> 16) & 0xFF, m = r > g ? r : g;
    return m > b ? m : b;
}

static uint32_t gw_rcp[256], gw_rcpa[17];
static void gw_tables(void)
{
    if (gw_rcp[1]) return;
    for (uint32_t m = 1; m < 256; m++) gw_rcp[m] = (255u << 12) / m;
    gw_rcp[0] = 255u << 12;
    for (uint32_t a = 1; a <= 16; a++) gw_rcpa[a] = 245760u / a;
    gw_rcpa[0] = 245760u;
}
static uint32_t gw_col_add(uint32_t c)
{
    uint32_t k = S.add_k;
    uint32_t r = (c & 0xFF) * k >> 12, g = (c >> 8 & 0xFF) * k >> 12, b = (c >> 16 & 0xFF) * k >> 12;
    r = r > 255 ? 255 : r;
    g = g > 255 ? 255 : g;
    b = b > 255 ? 255 : b;
    return r >> 3 | (g >> 3) << 5 | (b >> 3) << 10;
}
static inline uint32_t gw_scr(uint32_t xy)
{
    int x = ((int32_t)(xy << 21) >> 21) + S.off_x - S.base_x;
    int y = ((int32_t)(xy << 5) >> 21) + S.off_y - S.base_y;
    return ((uint32_t)(y & 0xFFFF) << 16) | (x & 0xFFFF);
}

GW_FN_COLD static void gw_area_emit(void)
{
    int W = S.fb_w > 0 ? S.fb_w : 320, H = S.fb_h > 0 ? S.fb_h : 240;
#ifdef GW_AREALOG
    { extern uint32_t gw_rgn_buf[], gw_rgn_n;
      if (gw_rgn_n < 128) { uint32_t *r = &gw_rgn_buf[gw_rgn_n++ * 4];
          r[0] = 0xAA000000u | (S.prims_frame & 0xFFFFFF); r[1] = (uint32_t)(S.off_x & 0xFFFF) | (uint32_t)S.off_y << 16;
          r[2] = (uint32_t)S.area_x0 | (uint32_t)S.area_y0 << 16; r[3] = (uint32_t)S.area_x1 | (uint32_t)S.area_y1 << 16; } }
#endif
    S.vp_a =(uint32_t)S.area_x0 | (uint32_t)S.area_y0 << 16;
    S.vp_b = (uint32_t)S.area_x1 | (uint32_t)S.area_y1 << 16;
    S.base_x = S.area_x0 - S.area_x0 % W; S.base_y = S.area_y0 - S.area_y0 % H;
    int sx0 = S.area_x0 - S.base_x, sy0 = S.area_y0 - S.base_y, sx1 = S.area_x1 - S.base_x + 1, sy1 = S.area_y1 - S.base_y + 1;
    if (sx1 > W) sx1 = W;
    if (sy1 > H) sy1 = H;
    S.subarea = sx0 > 0 || sy0 > 0 || sx1 < W || sy1 < H;
    int dx0 = sx0 * 256 / W, dx1 = (sx1 * 256 + W - 1) / W - 1, dy0 = sy0 * 192 / H, dy1 = (sy1 * 192 + H - 1) / H - 1;
    if (dx1 < dx0) dx1 = dx0;
    if (dy1 < dy0) dy1 = dy0;
    if (dx1 > 255) dx1 = 255;
    if (dy1 > 191) dy1 = 191;
    int nx = dx1 + 1 - dx0, ny = dy1 + 1 - dy0;
    uint32_t *q = gw_qopen(21);
    q[0] = 0x10 | 0x16 << 8 | 0x10 << 16 | 0x60u << 24;
    q[1] = 0;
    for (int i = 0; i < 16; i++) q[2 + i] = 0;
    q[2 + 0] = (uint32_t)(int32_t)(((int64_t)2 << 24) * 256 / ((int64_t)nx * W));
    q[2 + 5] = (uint32_t)(-(int32_t)(((int64_t)2 << 24) * 192 / ((int64_t)ny * H)));
    q[2 + 10] = GW_OTZ ? 600 : 4096;
    q[2 + 12] = (uint32_t)(-4096 - 2 * 4096 * dx0 / nx);
    q[2 + 13] = (uint32_t)(4096 + 2 * 4096 * dy0 / ny);
    q[2 + 15] = 4096;
    if (GW_W) {
        q[2 + 8] = q[2 + 12]; q[2 + 9] = q[2 + 13]; q[2 + 12] = q[2 + 13] = 0;
        q[2 + 10] = 0; q[2 + 11] = 4096; q[2 + 15] = 0;
    }
    q[18] = 2;
    q[19] = (uint32_t)dx0 | (uint32_t)(191 - dy1) << 8 | (uint32_t)dx1 << 16 | (uint32_t)(191 - dy0) << 24;
    gw_qclose(q + 20);
}
static inline __attribute__((always_inline)) void gw_area_chk(void)
{
    if (__builtin_expect(((uint32_t)S.area_x0 | (uint32_t)S.area_y0 << 16) != S.vp_a ||
                         ((uint32_t)S.area_x1 | (uint32_t)S.area_y1 << 16) != S.vp_b, 0)) gw_area_emit();
}
#ifndef GW_PRIM_PUT
#define GW_PRIM_PUT(n, z, v) (GW_G->prim_z[n] = (z), GW_G->prim_nv[n] = (v))
#endif

#define GW_SCR_YEL 0x00BEFFu
#ifndef BOT_COL
#define BOT_COL 1
#endif
GW_FN_COLD static uint32_t gw_blend(uint32_t b, uint32_t f, int abr)
{
    uint32_t o = 0;
    for (int k = 0; k < 24; k += 8) {
        int bb = (int)((b >> k) & 255), ff = (int)((f >> k) & 255);
        int v = abr == 0 ? (bb + ff) >> 1 : abr == 1 ? bb + ff : abr == 2 ? bb - ff : bb + (ff >> 2);
        o |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << k;
    }
    return o;
}
GW_FN_COLD __attribute__((noinline)) static void gw_scr_note(int w, int h, uint32_t c, int abr, int textured)
{
    if (!BOT_COL) return;
    int fw = S.fb_w > 0 ? S.fb_w : 320, fh = S.fb_h > 0 ? S.fb_h : 240;
    if (w < 0) w = -w;
    if (h < 0) h = -h;
    if (w < fw * 7 / 8 || h < fh * 7 / 8 || S.subarea) return;
    if (abr < 0) { S.scr_base = S.scr_col = textured ? GW_SCR_YEL : (c & 0xFFFFFF); S.scr_kind = textured ? 2 : 1; return; }
    if (textured) return;
    S.scr_col = gw_blend(S.scr_col, c, abr); S.scr_ref = gw_blend(S.scr_ref, c, abr);
}
#ifdef EVLOG
GW_FN_COLD __attribute__((noinline)) static void gw_ev_big(uint32_t w0, uint32_t tp, int rawtex)
{
    if (rawtex || ((w0 & 0xC0) == 0xC0 && (w0 & 0xC000) == 0xC000 && (w0 & 0xC00000) == 0xC00000)) { S.big_n++; S.big_w0 = w0; S.big_tp = tp; }
}
GW_FN_COLD __attribute__((noinline)) static void gw_ev_poly(uint32_t w0, const uint32_t *xy, int nv, uint32_t tp, int rawtex)
{
    int ox = S.off_x - S.base_x, oy = S.off_y - S.base_y, bx0 = 9999, by0 = 9999, bx1 = -9999, by1 = -9999;
    for (int k = 0; k < nv; k++) {
        int x = ((int32_t)(xy[k] << 21) >> 21) + ox, y = ((int32_t)(xy[k] << 5) >> 21) + oy;
        bx0 = x < bx0 ? x : bx0; bx1 = x > bx1 ? x : bx1; by0 = y < by0 ? y : by0; by1 = y > by1 ? y : by1;
    }
    GW_EV_BIG(bx0, by0, bx1, by1, w0, tp, rawtex);
}
#endif
#ifdef GW_BIG
#if defined(GW_RGN) && !defined(GW_SIG)
uint32_t gw_rgn_buf[512], gw_rgn_n;
#endif
GwBig gw_big[8];
#ifndef GW_BIG_X
#define GW_BIG_X 160
#define GW_BIG_Y 200
#endif
static void gw_big_note(uint32_t w0, uint32_t w1, const int *xs, const int *ys, int n, uint32_t idx)
{
    int x0 = xs[0], x1 = xs[0], y0 = ys[0], y1 = ys[0];
    for (int i = 1; i < n; i++) { x0 = xs[i] < x0 ? xs[i] : x0; x1 = xs[i] > x1 ? xs[i] : x1; y0 = ys[i] < y0 ? ys[i] : y0; y1 = ys[i] > y1 ? ys[i] : y1; }
    uint32_t a = (uint32_t)(x1 - x0) * (uint32_t)(y1 - y0);
#ifdef GW_RGN
    {
      if (x1 >= GW_RGN_X0 && x0 <= GW_RGN_X1 && y1 >= GW_RGN_Y0 && y0 <= GW_RGN_Y1 && a < GW_RGN_A && gw_rgn_n < 128) {
          uint32_t *r = &gw_rgn_buf[gw_rgn_n++ * 4];
          r[0] = w0; r[1] = w1; r[2] = (uint32_t)(x0 & 0xFFFF) | (uint32_t)y0 << 16; r[3] = (uint32_t)(x1 & 0xFFFF) | (uint32_t)y1 << 16; } }
#endif
    if (x0 <= GW_BIG_X && GW_BIG_X <= x1 && y0 <= GW_BIG_Y && GW_BIG_Y <= y1) {
        for (int j = 4; j < 7; j++) gw_big[j] = gw_big[j + 1];
        gw_big[7] = (GwBig){ w0, w1, (uint32_t)S.area_x0 | (uint32_t)S.area_y0 << 16, (uint32_t)S.area_x1 | (uint32_t)S.area_y1 << 16,
                             (uint32_t)S.off_x, (uint32_t)S.off_y, idx, 0 };
    }
    int k = 4;
    while (k > 0 && gw_big[k - 1].area < a) k--;
    if (k == 4) return;
    for (int j = 3; j > k; j--) gw_big[j] = gw_big[j - 1];
    gw_big[k] = (GwBig){ w0, w1, a, idx, (uint32_t)x0, (uint32_t)y0, (uint32_t)x1, (uint32_t)y1 };
}
__attribute__((noinline)) static void gw_big_poly(uint32_t w0, const uint32_t *xy, const uint32_t *uv, int nv, int ox, int oy, uint32_t tpage, int mode)
{
    int bx[4], by[4];
    for (int k = 0; k < nv; k++) { bx[k] = ((int32_t)(xy[k] << 21) >> 21) + ox; by[k] = ((int32_t)(xy[k] << 5) >> 21) + oy; }
    gw_big_note(w0, uv ? (uv[1] >> 16) | (uint32_t)mode << 24 : (uint32_t)mode << 24, bx, by, nv, S.prims_frame);
}
#endif
__attribute__((noinline)) static int gw_z(void) { return S.depth_z > S.z_floor ? S.depth_z-- : (S.z_over++, S.depth_z); }
static inline void gw_prim(uint32_t *zp, int nv, int line)
{
    uint32_t n = S.prim_n;
    if (zp && n < GW_PRIM_MAX) { GW_PRIM_PUT(n, GW_FINAL(zp), (uint8_t)(nv | (line ? 0x80 : 0))); S.prim_n = n + 1; }
}

typedef struct { uint32_t *q, *h, hd; int s; } GwB;
static inline __attribute__((always_inline)) void gwb_open(GwB *b, int n) { b->q = gw_qopen(n); b->h = 0; b->hd = 0; b->s = 4; }
static inline __attribute__((always_inline)) void gwb1(GwB *b, uint32_t id, uint32_t p)
{
    if (b->s == 4) { if (b->h) *b->h = b->hd; b->h = b->q++; b->hd = 0; b->s = 0; }
    b->hd |= id << (8 * b->s++);
    *b->q++ = p;
}
static inline __attribute__((always_inline)) void gwb2(GwB *b, uint32_t id, uint32_t p0, uint32_t p1) { gwb1(b, id, p0); *b->q++ = p1; }
static inline __attribute__((always_inline)) void gwb_close(GwB *b) { if (b->h) *b->h = b->hd; gw_qclose(b->q); }

static void gw_tok(uint32_t kind, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t n = S.tok_n;
    uint32_t *p = gw_qopen(4);
    p[0] = p[1] = p[2] = p[3] = 0;
    if (n >= GW_TOK_MAX) { S.q_over++; return; }
    gw_qclose(p + 4);
    GwTok *t = &GW_G->tok[n];
    t->pos = GW_FINAL(p); t->kind = kind; t->a = a; t->b = b; t->c = c; t->d = d;
    S.tok_n = n + 1;
    GW_TOK_PUB(n + 1);
}

static uint32_t gw_win_key(uint32_t texwin, const uint32_t *uv, int nv)
{
    uint32_t key = 0x80000000u;
    for (int ax = 0; ax < 2; ax++) {
        uint32_t m = ((texwin >> (5 * ax)) & 0x1F) << 3, off = ((texwin >> (10 + 5 * ax)) & 0x1F) << 3;
        uint32_t base = 0, lw = 5;
        if (m) {
            uint32_t low = m & -m;
            if ((m + low) & m) return 0;
            uint32_t above = 0xFF & ~(m | (low - 1));
            uint32_t c0 = (uv[0] >> (8 * ax)) & 0xFF;
            for (int i = 1; i < nv; i++) if ((((uv[i] >> (8 * ax)) & 0xFF) ^ c0) & above) return 0;
            base = (c0 & above) | (off & m);
            lw = (uint32_t)__builtin_ctz(low) - 3;
        }
        key |= base << (8 * ax) | lw << (16 + 3 * ax);
    }
    return key;
}

static uint32_t gw_add_vkey(const uint32_t *uv, int nv)
{
    uint32_t lo = 255, hi = 0;
    for (int i = 0; i < nv; i++) {
        uint32_t v = (uv[i] >> 8) & 0xFF;
        lo = v < lo ? v : lo; hi = v > hi ? v : hi;
    }
    if (hi > lo) hi--;
    uint32_t l = 0;
    while (l < 5 && (lo >> (3 + l)) != (hi >> (3 + l))) l++;
    return 0x40000000u | (lo & ~((8u << l) - 1)) | l << 8;
}

GW_FN_COLD static uint32_t gw_band(uint32_t key, uint32_t lo, uint32_t hi)
{
    uint32_t tp = (key & 31), ep = (S.frame_no >> 6) & 63, e = GW_PBAND[tp];
    if ((e >> 10) == ep) {
        uint32_t a = e & 0xFF, h = 32u << ((e >> 8) & 3);
        if (a <= lo && hi < a + h) return 0x20000000u | (e & 0x3FF);
        lo = a < lo ? a : lo; hi = a + h - 1 > hi ? a + h - 1 : hi;
    }
    uint32_t a = lo, h = 32, l = 0;
    while (h < hi - lo + 1) { h <<= 1; l++; }
    if (a + h > 256) a = 256 - h;
    GW_PBAND[tp] = (uint16_t)(a | l << 8 | ep << 10);
    return 0x20000000u | a | l << 8;
}

static uint16_t gw_tstamp[GW_SET_N];
static int gw_set_emit(uint32_t key, uint32_t wkey, int depth, uint32_t pf)
{
    uint32_t i = gw_set_hash(key, wkey);
    const GwSetup *e = &GW_G->set[i];
    if (e->key != key || e->wkey != wkey || e->gen != GW_G->set_gen) return 0;
    uint32_t param = e->param;
    if (pf) {
        uint32_t m = (pf >> 16) & 31;
        if (((param >> 26) & 7) != 1 && m > 16) pf = (pf & ~(31u << 16)) | 16u << 16;
    }
    uint32_t *q = gw_qopen(4), hd = 0;
    int n = 0;
    if (pf) { hd |= 0x29u << (8 * n); q[1 + n++] = pf; }
    if (depth < 2) { hd |= 0x2Bu << (8 * n); q[1 + n++] = e->off >> 4; }
    hd |= 0x2Au << (8 * n); q[1 + n++] = param;
    q[0] = hd;
    gw_qclose(q + 1 + n);
    S.last_param = param; S.last_valid = !pf;
    uint16_t st = (uint16_t)(S.frame_no + 1);
    if (gw_tstamp[i] != st && S.touch_n < GW_TOUCH_MAX) { gw_tstamp[i] = st; GW_G->touch[S.touch_n++] = (uint16_t)i; }
    return 1;
}

__attribute__((noinline)) static uint32_t gw_fade_alpha(uint32_t *id, uint32_t tpage)
{
    *id = (uint32_t)S.trans_id; S.trans_id = S.trans_id % 62 + 1;
    return ((tpage >> 12) & 15) * 2 + 1;
}
static int gw_setup(int semi, int textured, uint32_t tpage, uint32_t clut, uint32_t c0, int rawtex, uint32_t wkey)
{
    uint32_t tp = textured ? tpage : S.texpage_e1;
    int mode = semi ? (int)((tp >> 5) & 3) : -1;
    uint32_t alpha = 31, id = 0, add = 0;
    if (mode >= 0) {
        if (mode == 2) {
            int bright = rawtex ? 0x80 : gw_bright(c0);
            int a = textured ? bright >> 2 : bright >> 3;
            alpha = a < 1 ? 1 : a > 31 ? 31 : (uint32_t)a;
        }
        else if (mode == 1 && !textured) {
            int m = gw_bright(c0), a = m >> 3;
            alpha = a < 1 ? 1 : a > 30 ? 30 : (uint32_t)a;
            S.add_k = gw_rcp[m];
            mode = 4;
        }
        else if (mode == 1 && (wkey & 0xC0000000u) == 0x40000000u) {

            int m = rawtex ? 0x80 : gw_bright(c0);
            alpha = m >= 0x80 ? 31 : m >> 2 < 1 ? 1 : (uint32_t)(m >> 2);
            S.add_k = m >= 0x80 ? 2u << 12 : gw_rcp[m];
            if (!rawtex) mode = 4;
            add = 0x100 | (uint32_t)(m > 255 ? 255 : m);
        }
        else if (mode == 1) {
            int m = rawtex ? 0x80 : gw_bright(c0), a = m >> 2;
            alpha = a < 1 ? 1 : a > 16 ? 16 : (uint32_t)a;
            S.add_k = gw_rcpa[alpha];
            if (!rawtex) mode = 4;
            if (wkey & 0x40000000u) wkey = 0;
        }
        else alpha = mode == 3 ? 8 : 16;
        id = (uint32_t)S.trans_id; S.trans_id = S.trans_id % 62 + 1;
    }
    else if (tpage & 0xF000) alpha = gw_fade_alpha(&id, tpage);
    uint32_t pf = GW_POLY_CULL_NONE | GW_POLY_ALPHA(alpha) | GW_POLY_ID(id);
    if (add) {
        int depth = (tpage >> 7) & 3;
        uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);
        S.cur_poly_fmt = 0xFFFFFFFF;
        if (!gw_set_emit(key, wkey, depth, pf))
            gw_tok(TK_TEX | add << 8, tpage, clut, wkey, pf);
        S.tex_on = 1;
        S.setup_key = 0; S.last_valid = 0;
        return mode;
    }
    if (pf != S.cur_poly_fmt) {
        uint32_t *q = gw_qopen(2);
        q[0] = 0x29; q[1] = pf;
        gw_qclose(q + 2);
        S.cur_poly_fmt = pf;
    }
    if (!textured) {
        if (S.tex_on) {
            uint32_t *q = gw_qopen(2);
            q[0] = 0x2A; q[1] = 0;
            gw_qclose(q + 2);
            S.tex_on = 0;
        }
        return mode;
    }
    int depth = (tpage >> 7) & 3;
    uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);
    if (key == S.setup_key && wkey == S.setup_wkey) {
        if (S.tex_on) return mode;
        if (S.last_valid) {
            uint32_t *q = gw_qopen(2);
            q[0] = 0x2A; q[1] = S.last_param;
            gw_qclose(q + 2);
            S.tex_on = 1;
            return mode;
        }
    }
    if (!gw_set_emit(key, wkey, depth, 0)) {
        gw_tok(TK_TEX | (S.subarea ? 0x1000000u : 0) | (S.req_hi ? 0x2000000u : 0), tpage, clut, wkey, 0); S.last_valid = 0; }
    S.tex_on = 1;
    S.setup_key = key; S.setup_wkey = wkey;
    return mode;
}
static inline __attribute__((always_inline)) int gw_setup_q(int semi, int textured, uint32_t tpage, uint32_t clut, uint32_t c0, int rawtex, uint32_t wkey)
{
    if (!semi && S.cur_poly_fmt == GW_PF_OPAQUE && !(tpage & 0xF000)) {
        if (!textured) { if (!S.tex_on) return -1; }
        else {
            int depth = (tpage >> 7) & 3;
            uint32_t key = 0x80000000u | (tpage & 0x1FF) | (depth < 2 ? (clut & 0x7FFF) << 9 : 0);
            if (S.tex_on && key == S.setup_key && wkey == S.setup_wkey) return -1;
        }
    }
    return gw_setup(semi, textured, tpage, clut, c0, rawtex, wkey);
}

__attribute__((noinline)) GW_FN_COLD static int gw_tri_big(const uint32_t *xy, int a, int b, int e)
{
    int xa = (int32_t)(xy[a] << 21) >> 21, xb = (int32_t)(xy[b] << 21) >> 21, xe = (int32_t)(xy[e] << 21) >> 21;
    int ya = (int32_t)(xy[a] << 5) >> 21, yb = (int32_t)(xy[b] << 5) >> 21, ye = (int32_t)(xy[e] << 5) >> 21;
    int x0 = xa < xb ? xa : xb, x1 = xa < xb ? xb : xa, y0 = ya < yb ? ya : yb, y1 = ya < yb ? yb : ya;
    x0 = xe < x0 ? xe : x0; x1 = xe > x1 ? xe : x1; y0 = ye < y0 ? ye : y0; y1 = ye > y1 ? ye : y1;
    return x1 - x0 >= 1024 || y1 - y0 >= 512;
}
static void gw_polygon(const uint32_t *w, uint32_t cmd);

GW_FN_COLD static void gw_quad_half(uint32_t cmd, const uint32_t *xy, const uint32_t *uv, const uint32_t *c, int i0, int gouraud, int textured)
{
    uint32_t t[10], tc = cmd & ~0x08u, clut = textured ? uv[0] >> 16 : 0, tpage = textured ? uv[1] >> 16 : 0;
    int n = 0;
    for (int j = 0; j < 3; j++) {
        int i = i0 + j;
        if (j == 0) t[n++] = (gouraud ? c[i] : c[0]) | tc << 24;
        else if (gouraud) t[n++] = c[i];
        t[n++] = xy[i];
        if (textured) t[n++] = (uv[i] & 0xFFFF) | (j == 0 ? clut << 16 : j == 1 ? tpage << 16 : 0);
    }
    gw_polygon(t, tc);
}

#ifdef HUD_LOG
volatile uint32_t hud_log[4 + 1024 * 4] = { 0x4C445548u, 0x3130474Fu };
GW_FN_COLD __attribute__((noinline)) static void hud_note(uint32_t cmd, int x0, int y0, int x1, int y1, uint32_t tp, uint32_t clut)
{
    uint32_t i = hud_log[2]++ & 1023; volatile uint32_t *e = &hud_log[4 + i * 4];
    e[0] = cmd | (uint32_t)S.subarea << 8 | (S.prims_frame & 0xFFFF) << 16;
    e[1] = (uint32_t)(x0 & 0xFFFF) | (uint32_t)y0 << 16; e[2] = (uint32_t)(x1 & 0xFFFF) | (uint32_t)y1 << 16; e[3] = tp | clut << 16;
}
#endif
#ifndef GW_UNC
#define GW_UNC(p) (p)
#endif
GW_FN_COLD static int gw_hud_box(int x0, int y0, int x1, int y1)
{
    for (int k = 0; k < 4; k++) {
        const int16_t *g = gw_hud_reg[k];
        if (x0 >= g[0] && y0 >= g[1] && x1 <= g[2] && y1 <= g[3]) return k;
    }
    return -1;
}

GW_FN_COLD __attribute__((noinline)) static int gw_hud_rect(int x, int y, int w, int h, uint32_t uv, uint32_t c, uint32_t cmd)
{
    if (S.subarea) return 0;
    if (w == 76 && h == 60 && x >= 230 && x <= 242 && y >= 150 && y <= 162) S.hud_seen = 1;
    if (!S.hud_on || S.hud_n >= GW_HUD_MAX) return 0;
    int k = gw_hud_box(x, y, x + w, y + h);
    if (k < 0) return 0;
    volatile uint32_t *r = GW_UNC(&GW_G->hud[S.hud_n++ * 8]);
    r[0] = 1 | (uint32_t)k << 4 | (cmd & 7) << 8 | (S.texpage_e1 & 0x1FF) << 16;
    r[1] = (uint32_t)(x & 0xFFFF) | (uint32_t)y << 16; r[2] = (uint32_t)w | (uint32_t)h << 16; r[3] = uv; r[4] = c;
    r[5] = r[6] = r[7] = 0;
    return 1;
}
GW_FN_COLD __attribute__((noinline)) static int gw_hud_poly(const uint32_t *xy, int nv, uint32_t c, int ox, int oy)
{
    if (S.subarea || S.hud_n >= GW_HUD_MAX) return 0;
    int x0 = 9999, y0 = 9999, x1 = -9999, y1 = -9999, vx[4], vy[4];
    for (int i = 0; i < nv; i++) {
        vx[i] = ((int32_t)(xy[i] << 21) >> 21) + ox; vy[i] = ((int32_t)(xy[i] << 5) >> 21) + oy;
        x0 = vx[i] < x0 ? vx[i] : x0; y0 = vy[i] < y0 ? vy[i] : y0; x1 = vx[i] > x1 ? vx[i] : x1; y1 = vy[i] > y1 ? vy[i] : y1;
    }
    int k = gw_hud_box(x0, y0, x1, y1);
    if (k < 0) return 0;
    volatile uint32_t *r = GW_UNC(&GW_G->hud[S.hud_n++ * 8]);
    r[0] = 2 | (uint32_t)k << 4 | (uint32_t)nv << 8;
    for (int i = 0; i < 4; i++) r[1 + i] = i < nv ? (uint32_t)(vx[i] & 0xFFFF) | (uint32_t)vy[i] << 16 : 0;
    r[5] = c; r[6] = r[7] = 0;
    return 1;
}
#ifdef GW_SIG
uint32_t gw_rgn_buf[512], gw_rgn_n;
#endif

static inline __attribute__((always_inline)) void gw_poly_t(const uint32_t *w, uint32_t cmd, const int quad, const int gouraud, const int textured)
{
    const int semi = cmd & 0x02, raw = cmd & 0x01, nv = quad ? 4 : 3;
    uint32_t xy[4], uv[4], c[4];
    const uint32_t *p = w;
    c[0] = p[0] & 0xFFFFFF;
    p++;
    for (int i = 0; i < nv; i++) {
        if (i) c[i] = gouraud ? (*p++ & 0xFFFFFF) : c[0];
        xy[i] = *p++;
        if (textured) uv[i] = *p++;
    }
    uint32_t clut = textured ? uv[0] >> 16 : 0, tpage = textured ? uv[1] >> 16 : 0;
    if (textured) S.texpage_e1 = (S.texpage_e1 & ~0x1FFu) | (tpage & 0x1FF);
    uint32_t far_ = 0;
    for (int i = 0; i < nv; i++)
        far_ |= ((uint32_t)(((int32_t)(xy[i] << 21) >> 21) + 512) >= 1024u) | ((uint32_t)(((int32_t)(xy[i] << 5) >> 21) + 256) >= 512u);
    if (__builtin_expect(far_, 0)) {
        int b0 = gw_tri_big(xy, 0, 1, 2);
        if (!quad) { if (b0) return; }
        else {
            int b1 = gw_tri_big(xy, 1, 2, 3);
            if (b0 | b1) {
                if (!b0) gw_quad_half(cmd, xy, uv, c, 0, gouraud, textured);
                else if (!b1) gw_quad_half(cmd, xy, uv, c, 1, gouraud, textured);
                return;
            }
        }
    }
    uint32_t wkey = 0;
    if (textured && (S.texwin & 0x3FF)) wkey = gw_win_key(S.texwin, uv, nv);
    else if (textured && semi && (tpage & 0x1E0) == 0x20) wkey = gw_add_vkey(uv, nv);
    else if (textured && (tpage & 0x180) == 0) {
        uint32_t lo = 255, hi = 0;
        for (int i = 0; i < nv; i++) { uint32_t v = (uv[i] >> 8) & 0xFF; lo = v < lo ? v : lo; hi = v > hi ? v : hi; }
        wkey = gw_band(0x80000000u | (tpage & 0x1FF) | (clut & 0x7FFF) << 9, lo, hi);
    }
#ifdef GW_SIG
    if (textured && (tpage & 0x1F) == GW_SIG) { extern uint32_t gw_rgn_buf[], gw_rgn_n;
        if (gw_rgn_n < 128) { uint32_t *r = &gw_rgn_buf[gw_rgn_n++ * 4]; r[0] = uv[0]; r[1] = uv[1]; r[2] = xy[0]; r[3] = cmd | (uint32_t)nv << 8 | uv[2] << 16; } }
#endif
    gw_area_chk();
    if (!textured && __builtin_expect(S.hud_on, 0) && gw_hud_poly(xy, nv, c[0], S.off_x - S.base_x, S.off_y - S.base_y)) return;
    int mode = gw_setup_q(semi, textured, tpage, clut, c[0], textured && raw, wkey);
    int z = GW_Z();
    int percol = gouraud && mode != 2 && !(textured && raw);
    int ox = S.off_x - S.base_x, oy = S.off_y - S.base_y;
#ifdef HUD_LOG
    { int bx0 = 9999, by0 = 9999, bx1 = -9999, by1 = -9999;
      for (int i = 0; i < nv; i++) { int x = ((int32_t)(xy[i] << 21) >> 21) + ox, y = ((int32_t)(xy[i] << 5) >> 21) + oy;
          bx0 = x < bx0 ? x : bx0; by0 = y < by0 ? y : by0; bx1 = x > bx1 ? x : bx1; by1 = y > by1 ? y : by1; }
      hud_note(cmd, bx0, by0, bx1, by1, textured ? tpage : S.texpage_e1, clut); }
#endif
    uint32_t *q = gw_qopen(4 + 4 * 5), *zp = 0;
    if (!percol) { *q++ = 0x40 | 0x20 << 8; *q++ = quad ? GW_QUAD : GW_TRI;
                   *q++ = mode == 2 ? 0 : (textured && raw) ? 0x7FFF : mode == 4 ? gw_col_add(c[0]) : gw_col(c[0], textured); }
    else { *q++ = 0x40; *q++ = quad ? GW_QUAD : GW_TRI; }
    for (int k = 0; k < nv; k++) {
        int i = quad ? (k == 2 ? 3 : k == 3 ? 2 : k) : k;
        uint32_t *h = q++, hd = 0;
        int s = 0;
        if (percol) { hd |= 0x20u << s; s += 8; *q++ = mode == 4 ? gw_col_add(c[i]) : gw_col(c[i], textured); }
        if (textured) { hd |= 0x22u << s; s += 8; *q++ = ((uv[i] >> 8 & 0xFF) << 4 << 16) | ((uv[i] & 0xFF) << 4); }
        int x = ((int32_t)(xy[i] << 21) >> 21) + ox;
        int y = ((int32_t)(xy[i] << 5) >> 21) + oy;
        uint32_t v = GW_WS(((uint32_t)(y & 0xFFFF) << 16) | (x & 0xFFFF), GW_D(z));
        if (k == 0) { hd |= 0x23u << s; *q++ = v; zp = q; *q++ = (uint32_t)(GW_D(z) & 0xFFFF); }
        else { hd |= 0x25u << s; *q++ = v; }
        *h = hd;
    }
    gw_qclose(q);
    if (quad) {
        int dx = ((int32_t)(xy[3] << 21) >> 21) - ((int32_t)(xy[0] << 21) >> 21), dy = ((int32_t)(xy[3] << 5) >> 21) - ((int32_t)(xy[0] << 5) >> 21);
        if (__builtin_expect((uint32_t)(dx + 199) >= 399u && (uint32_t)(dy + 179) >= 359u, 0))
            gw_scr_note(dx, dy, c[0], semi ? (int)((S.texpage_e1 >> 5) & 3) : -1, textured);
    }
#ifdef GW_BIG
    gw_big_poly(w[0], xy, textured ? uv : 0, nv, ox, oy, tpage, mode);
#endif
#ifdef EVLOG
    gw_ev_poly(w[0], xy, nv, tpage | (uint32_t)(mode & 0xFF) << 16 | (uint32_t)(textured != 0) << 24 | (uint32_t)(raw != 0) << 25, textured && raw);
#endif
    gw_prim(zp, nv, 0); S.prims++; S.prims_frame++; S.vtx_frame += nv;
}
GW_FN static void gw_poly_gt4(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 1, 1, 1); }
GW_FN static void gw_poly_ft4(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 1, 0, 1); }
GW_FN static void gw_poly_g4(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 1, 1, 0); }
GW_FN static void gw_poly_g3(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 0, 1, 0); }
GW_FN_COLD static void gw_poly_gt3(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 0, 1, 1); }
GW_FN_COLD static void gw_poly_ft3(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 0, 0, 1); }
GW_FN_COLD static void gw_poly_f4(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 1, 0, 0); }
GW_FN_COLD static void gw_poly_f3(const uint32_t *w, uint32_t cmd) { gw_poly_t(w, cmd, 0, 0, 0); }
GW_FN static void gw_polygon(const uint32_t *w, uint32_t cmd)
{
    switch (cmd & 0x1C) {
    case 0x1C: gw_poly_gt4(w, cmd); return;
    case 0x0C: gw_poly_ft4(w, cmd); return;
    case 0x18: gw_poly_g4(w, cmd); return;
    case 0x10: gw_poly_g3(w, cmd); return;
    case 0x14: gw_poly_gt3(w, cmd); return;
    case 0x04: gw_poly_ft3(w, cmd); return;
    case 0x08: gw_poly_f4(w, cmd); return;
    default: gw_poly_f3(w, cmd); return;
    }
}

GW_FN static void gw_rect(const uint32_t *w, uint32_t cmd)
{
    int textured = cmd & 0x04, semi = cmd & 0x02, raw = cmd & 0x01, size = (cmd >> 3) & 3;
    uint32_t c = w[0] & 0xFFFFFF, xy = w[1], uv = textured ? w[2] : 0;
    int wdt, hgt;
    if (size == 0) { uint32_t wh = w[textured ? 3 : 2]; wdt = wh & 0x3FF; hgt = (wh >> 16) & 0x1FF; }
    else wdt = hgt = size == 1 ? 1 : size == 2 ? 8 : 16;
    if (!wdt || !hgt) return;
    uint32_t akey = 0;
    if (textured && semi && (S.texpage_e1 & 0x1E0) == 0x20) {
        uint32_t v0 = (uv >> 8) & 0xFF, v1 = v0 + (uint32_t)hgt, b[2] = { v0 << 8, (v1 > 255 ? 255 : v1) << 8 };
        akey = gw_add_vkey(b, 2);
    }
    else if (textured && (S.texwin & 0x3FF) == 0 && (S.texpage_e1 & 0x180) == 0) {
        uint32_t v0 = (uv >> 8) & 0xFF, v1 = v0 + (uint32_t)hgt - 1;
        akey = gw_band(0x80000000u | (S.texpage_e1 & 0x1FF) | ((uv >> 16) & 0x7FFF) << 9, v1 > 255 ? 0 : v0, v1 > 255 ? 255 : v1);
    }
    gw_area_chk();
    if (__builtin_expect(S.hud_pref, 0) && gw_hud_rect(((int32_t)(xy << 21) >> 21) + S.off_x - S.base_x, ((int32_t)(xy << 5) >> 21) + S.off_y - S.base_y,
                                                       wdt, hgt, uv, c, cmd)) return;
    S.req_hi = !S.subarea;
    if (textured && !S.subarea) S.spr_pages |= 1u << (S.texpage_e1 & 31);
    int mode = gw_setup(semi, textured, S.texpage_e1, uv >> 16, c, textured && raw, akey);
    S.req_hi = 0;
    int z = GW_Z();
    int x0 = (int32_t)(xy << 21) >> 21, y0 = (int32_t)(xy << 5) >> 21;
    int u0 = uv & 0xFF, v0 = (uv >> 8) & 0xFF;
#ifdef HUD_LOG
    hud_note(cmd, x0 + S.off_x - S.base_x, y0 + S.off_y - S.base_y, x0 + wdt + S.off_x - S.base_x, y0 + hgt + S.off_y - S.base_y, S.texpage_e1, uv >> 16);
#endif
    uint32_t color = mode == 2 ? 0 : (textured && raw) ? 0x7FFF : mode == 4 ? gw_col_add(c) : gw_col(c, textured);
    int xs[4] = { x0, x0 + wdt, x0 + wdt, x0 }, ys[4] = { y0, y0, y0 + hgt, y0 + hgt };
    int us[4] = { u0, u0 + wdt, u0 + wdt, u0 }, vs[4] = { v0, v0, v0 + hgt, v0 + hgt };
    GwB b;
    uint32_t *zp = 0;
    gwb_open(&b, 24);
    gwb1(&b, 0x40, GW_QUAD);
    gwb1(&b, 0x20, color);
    for (int i = 0; i < 4; i++) {
        if (textured) gwb1(&b, 0x22, ((uint32_t)(vs[i] << 4) << 16) | ((us[i] << 4) & 0xFFFF));
        uint32_t p = GW_WS(gw_scr((uint32_t)(xs[i] & 0x7FF) | (uint32_t)(ys[i] & 0x7FF) << 16), GW_D(z));
        if (i == 0) { gwb2(&b, 0x23, p, (uint32_t)(GW_D(z) & 0xFFFF)); zp = b.q - 1; } else gwb1(&b, 0x25, p);
    }
    gwb_close(&b);
    if (__builtin_expect(wdt >= 200 && hgt >= 180, 0)) gw_scr_note(wdt, hgt, c, semi ? (int)((S.texpage_e1 >> 5) & 3) : -1, textured);
    GW_EV_BIG(x0, y0, x0 + wdt, y0 + hgt, w[0] | 0x80000000u, S.texpage_e1 | (uint32_t)(mode & 0xFF) << 16 | (uint32_t)(textured != 0) << 24 | (uint32_t)(raw != 0) << 25, textured && raw);
#ifdef GW_BIG
    { int bx[4], by[4]; for (int k = 0; k < 4; k++) { bx[k] = xs[k] + S.off_x - S.base_x; by[k] = ys[k] + S.off_y - S.base_y; }
      gw_big_note(w[0] | 0x80000000u, S.texpage_e1 | (uint32_t)mode << 24, bx, by, 4, S.prims_frame); }
#endif
    gw_prim(zp, 4, 0); S.prims++; S.prims_frame++; S.vtx_frame += 4;
}

GW_FN static void gw_line(uint32_t c0, uint32_t c1, uint32_t a, uint32_t b, int semi)
{
    {
        int dx = ((int32_t)(a << 21) >> 21) - ((int32_t)(b << 21) >> 21), dy = ((int32_t)(a << 5) >> 21) - ((int32_t)(b << 5) >> 21);
        if (dx >= 1024 || dx <= -1024 || dy >= 512 || dy <= -512) return;
    }
    gw_area_chk();
    uint32_t pa = gw_scr(a), pb = gw_scr(b);
    {
        int xa = (int16_t)pa, ya = (int16_t)(pa >> 16), xb = (int16_t)pb, yb = (int16_t)(pb >> 16);
        int l = S.area_x0 - S.base_x, t = S.area_y0 - S.base_y, r = S.area_x1 - S.base_x, bt = S.area_y1 - S.base_y;
        if ((xa < l && xb < l) || (xa > r && xb > r) || (ya < t && yb < t) || (ya > bt && yb > bt)) return;
    }
    int mode;
    if (semi && ((S.texpage_e1 >> 5) & 3) == 1) {

        int m = gw_bright(c0), al = m >> 3;
        uint32_t pf = GW_POLY_CULL_NONE | GW_POLY_ALPHA(al < 1 ? 1 : al > 30 ? 30 : al) | GW_POLY_ID(62);
        S.add_k = gw_rcp[m];
        if (pf != S.cur_poly_fmt || S.tex_on) {
            uint32_t *q = gw_qopen(4), *q0 = q;
            if (pf != S.cur_poly_fmt) { *q++ = 0x29; *q++ = pf; S.cur_poly_fmt = pf; }
            if (S.tex_on) { *q++ = 0x2A; *q++ = 0; S.tex_on = 0; }
            gw_qclose(q);
            (void)q0;
        }
        mode = 4;
    }
    else mode = gw_setup_q(semi, 0, 0, 0, c0, 0, 0);
    int z = GW_Z();

    uint32_t *q = gw_qopen(10);
    q[0] = 0x40 | 0x20 << 8 | 0x23 << 16 | 0x20u << 24;
    q[1] = GW_TRI; q[2] = mode == 2 ? 0 : mode == 4 ? gw_col_add(c0) : gw_col(c0, 0); q[3] = GW_WS(pa, GW_D(z)); q[4] = (uint32_t)(GW_D(z) & 0xFFFF);
    q[5] = mode == 2 ? 0 : mode == 4 ? gw_col_add(c1) : gw_col(c1, 0);
    q[6] = 0x25 | 0x25 << 8; q[7] = GW_WS(pb, GW_D(z)); q[8] = q[7];
    gw_qclose(q + 9);
    gw_prim(&q[4], 3, 1);
    S.prims++; S.prims_frame++; S.vtx_frame += 3;
}

static void gw_fill(const uint32_t *w)
{
    uint32_t c = w[0] & 0xFFFFFF;
    int x = w[1] & 0x3F0, y = (w[1] >> 16) & 0x1FF, wd = ((w[2] & 0x3FF) + 15) & ~15, ht = (w[2] >> 16) & 0x1FF;
    gw_area_chk();
    int fw = S.fb_w > 0 ? S.fb_w : 320, fh = S.fb_h > 0 ? S.fb_h : 240;
    if (x + wd > S.base_x && x < S.base_x + fw && y + ht > S.base_y && y < S.base_y + fh) {
        {
            int a0 = S.area_x0, a1 = S.area_y0, a2 = S.area_x1, a3 = S.area_y1;
            S.area_x0 = S.base_x; S.area_y0 = S.base_y; S.area_x1 = S.base_x + fw - 1; S.area_y1 = S.base_y + fh - 1;
            gw_area_chk();
            S.area_x0 = a0; S.area_y0 = a1; S.area_x1 = a2; S.area_y1 = a3;
        }
        gw_setup(0, 0, 0, 0, 0, 0, 0);
        int z = GW_Z();
        int sx = S.off_x, sy = S.off_y;
        S.off_x = 0; S.off_y = 0;
        GwB b;
        gwb_open(&b, 16);
        gwb1(&b, 0x40, GW_QUAD);
        gwb1(&b, 0x20, gw_col(c, 0));
        int dd = GW_D(z);
        uint32_t zz = (uint32_t)(dd & 0xFFFF);
        gwb2(&b, 0x23, GW_WS(gw_scr((uint32_t)(x & 0x7FF) | (uint32_t)(y & 0x7FF) << 16), dd), zz);
        gwb2(&b, 0x23, GW_WS(gw_scr((uint32_t)((x + wd) & 0x7FF) | (uint32_t)(y & 0x7FF) << 16), dd), zz);
        gwb2(&b, 0x23, GW_WS(gw_scr((uint32_t)((x + wd) & 0x7FF) | (uint32_t)((y + ht) & 0x7FF) << 16), dd), zz);
        gwb2(&b, 0x23, GW_WS(gw_scr((uint32_t)(x & 0x7FF) | (uint32_t)((y + ht) & 0x7FF) << 16), dd), zz);
        gwb_close(&b);
        GW_EV_BIG(x, y, x + wd, y + ht, c | 0x02000000u, 0x0F000000u, 0);
        gw_scr_note(wd, ht, c, -1, 0);
#ifdef GW_BIG
        { int bx[4] = { x - S.base_x, x + wd - S.base_x, x + wd - S.base_x, x - S.base_x }, by[4] = { y - S.base_y, y - S.base_y, y + ht - S.base_y, y + ht - S.base_y };
          gw_big_note(w[1], w[2], bx, by, 4, (uint32_t)S.area_x0 | (uint32_t)S.area_y0 << 10 | (uint32_t)S.area_x1 << 20 | 0x80000000u); }
#endif
        S.off_x = sx; S.off_y = sy;
        S.prims++; S.prims_frame++; S.vtx_frame += 4;
    }
    gw_tok(TK_FILL, (uint32_t)x | (uint32_t)y << 16, (uint32_t)wd | (uint32_t)ht << 16, c, 0);
    S.setup_key = 0;
}

#define GW_NV(c) ((c) & 8 ? 4 : 3)
#define GW_PLEN(c) ((c) >= 0x20 && (c) < 0x40 ? 1 + GW_NV(c) * (1 + ((c) & 4 ? 1 : 0)) + ((c) & 0x10 ? GW_NV(c) - 1 : 0) \
    : (c) >= 0x40 && (c) < 0x60 ? ((c) & 8 ? -1 : (c) & 0x10 ? 4 : 3) \
    : (c) >= 0x60 && (c) < 0x80 ? 2 + ((c) & 4 ? 1 : 0) + ((((c) >> 3) & 3) == 0 ? 1 : 0) \
    : (c) == 0x02 ? 3 : (c) == 0x80 ? 4 : (c) == 0xA0 || (c) == 0xC0 ? 3 : 1)
#define GW_PL4(c) GW_PLEN(c), GW_PLEN((c) + 1), GW_PLEN((c) + 2), GW_PLEN((c) + 3)
#define GW_PL16(c) GW_PL4(c), GW_PL4((c) + 4), GW_PL4((c) + 8), GW_PL4((c) + 12)
#define GW_PL64(c) GW_PL16(c), GW_PL16((c) + 16), GW_PL16((c) + 32), GW_PL16((c) + 48)
static const int8_t gw_plen[256] = { GW_PL64(0), GW_PL64(64), GW_PL64(128), GW_PL64(192) };
static inline int gw_packet_len(uint32_t cmd) { return gw_plen[cmd & 255]; }

static int gw_run_packet(void)
{
    const uint32_t *pk = S.pk;
    uint32_t cmd = pk[0] >> 24;
    if (cmd >= 0x20 && cmd < 0x40) { gw_polygon(pk, cmd); return 0; }
    if (cmd >= 0x40 && cmd < 0x60) {
        if (cmd & 0x10) gw_line(pk[0], pk[2], pk[1], pk[3], cmd & 2);
        else gw_line(pk[0], pk[0], pk[1], pk[2], cmd & 2);
        return 0;
    }
    if (cmd >= 0x60 && cmd < 0x80) { gw_rect(pk, cmd); return 0; }
    switch (cmd) {
    case 0x02: gw_fill(pk); return 0;
    case 0x80: gw_tok(TK_COPY, pk[1], pk[2], pk[3], 0); S.setup_key = 0; return 0;
    case 0xA0: case 0xC0: return (int)cmd;
    case 0xE1: S.texpage_e1 = pk[0] & 0x3FFF; return 0;
    case 0xE2: S.texwin = pk[0] & 0xFFFFF; return 0;
    case 0xE3: S.area_x0 = pk[0] & 0x3FF; S.area_y0 = (pk[0] >> 10) & 0x1FF; return 0;
    case 0xE4: S.area_x1 = pk[0] & 0x3FF; S.area_y1 = (pk[0] >> 10) & 0x1FF; return 0;
    case 0xE5: S.off_x = (int32_t)(pk[0] << 21) >> 21; S.off_y = (int32_t)(pk[0] << 10) >> 21; return 0;
    }
    return 0;
}

GW_FN static int gw_gp0(uint32_t v)
{
    gw_tables();
    S.gp0_words++;
    if (S.line_mode) {
        if ((v & 0xF000F000) == 0x50005000) { S.line_mode = 0; S.pk_n = 0; return 0; }
        int shaded = S.line_mode == 2;
        S.pk[S.pk_n++] = v;
        int need = shaded ? 4 : 3;
        if (S.pk_n == need) {
            uint32_t *pk = S.pk;
            if (shaded) { gw_line(pk[0], pk[2], pk[1], pk[3], pk[15] & 2); pk[0] = pk[2]; pk[1] = pk[3]; S.pk_n = 2; }
            else { gw_line(pk[0], pk[0], pk[1], pk[2], pk[15] & 2); pk[1] = pk[2]; S.pk_n = 2; }
        }
        return 0;
    }
    if (S.pk_n == 0) {
        uint32_t cmd = v >> 24;
        int len = gw_packet_len(cmd);
        if (len < 0) { S.pk[15] = cmd; S.pk_need = cmd & 0x10 ? 4 : 3; S.line_mode = 0; }
        else S.pk_need = len;
    }
    S.pk[S.pk_n++] = v;
    if (S.pk_n >= S.pk_need) {
        uint32_t cmd = S.pk[0] >> 24;
        uint32_t *pk = S.pk;
        if (cmd >= 0x48 && cmd < 0x60 && (cmd & 8)) {
            if (cmd & 0x10) { gw_line(pk[0], pk[2], pk[1], pk[3], cmd & 2); pk[0] = pk[2]; pk[1] = pk[3]; S.line_mode = 2; }
            else { gw_line(pk[0], pk[0], pk[1], pk[2], cmd & 2); pk[1] = pk[2]; S.line_mode = 1; }
            S.pk_n = 2;
            return 0;
        }
        int r = gw_run_packet();
        S.pk_n = 0;
        return r;
    }
    return 0;
}

#if GW_OTZ

__attribute__((noinline)) static void gw_ot_begin(uint32_t a)
{
    S.ot_n = 0;
    for (int k = 0; k < 8; k++)
        if (GW_G->ot_cnt[k] && GW_G->ot_top[k] == a) {
            uint32_t n = GW_G->ot_cnt[k];
            S.ot_n = n; S.ot_lo = a - 4 * (n - 1);
            if (!S.ot_seen) { S.ot_seen = 1; if (S.depth_z > GW_Z_OT1) S.depth_z = GW_Z_OT1; GW_G->ot_first = a; }
            S.ot_zbase = S.depth_z - (int)(n * GW_OTZ_K);
            GW_G->ot_zb[k] = S.ot_zbase;
            break;
        }
    S.z_floor = S.ot_n ? S.ot_zbase : -27000;
}

#endif
GW_FN static uint32_t gw_walk(const uint8_t *ram, uint32_t madr)
{
    uint32_t a = madr & 0x1FFFFC;
    gw_tables();
    S.ot_walks++;
#if GW_OTZ
    if (!(madr & 0x80000000u)) gw_ot_begin(a);
#endif
    for (int guard = 0; guard < 0x40000; guard++) {
        if (GW_STOP() && !S.pk_n && !S.line_mode && !S.skip) return a | 0x80000000u;
        uint32_t h = GW_HDR(ram, a);
#if GW_OTZ
        if (S.ot_n && a - S.ot_lo < 4 * S.ot_n) {
            int slot = (int)((a - S.ot_lo) >> 2);
            S.z_floor = S.ot_zbase + slot * GW_OTZ_K;
            S.depth_z = S.z_floor + GW_OTZ_K - 1;
        }
#endif
        uint32_t n = h >> 24;
        S.ot_nodes++;
        if (n && (S.pk_n || S.line_mode)) { S.bad_nodes++; S.pk_n = 0; S.line_mode = 0; }
        uint32_t i = 0;
        if (n && a + 4 + 4 * n <= 0x200000) {

            GW_PB(2);
            const uint32_t *w = GW_FETCH((const uint32_t *)(ram + a + 4), n);
            GW_PE(2);
            while (i < n && !S.pk_n && !S.line_mode && !S.skip) {
                uint32_t v = w[i], cmd = v >> 24;
                if (cmd >= 0x20 && cmd < 0x80) {
                    int len = gw_packet_len(cmd);
                    if (len < 0 || i + (uint32_t)len > n) break;
                    if (cmd < 0x40) { GW_PB(0); gw_polygon(w + i, cmd); GW_PE(0); }
                    else if (cmd < 0x60) {
                        GW_PB(1);
                        if (cmd & 0x10) gw_line(w[i], w[i + 2], w[i + 1], w[i + 3], cmd & 2);
                        else gw_line(w[i], w[i], w[i + 1], w[i + 2], cmd & 2);
                        GW_PE(1);
                    }
                    else gw_rect(w + i, cmd);
                    S.gp0_words += (uint32_t)len;
                    i += (uint32_t)len;
                }
                else if (cmd >= 0xE1 && cmd <= 0xE6) {
                    if (cmd == 0xE1) S.texpage_e1 = v & 0x3FFF;
                    else if (cmd == 0xE2) S.texwin = v & 0xFFFFF;
                    else if (cmd == 0xE3) { S.area_x0 = v & 0x3FF; S.area_y0 = (v >> 10) & 0x1FF; }
                    else if (cmd == 0xE4) { S.area_x1 = v & 0x3FF; S.area_y1 = (v >> 10) & 0x1FF; }
                    else if (cmd == 0xE5) { S.off_x = (int32_t)(v << 21) >> 21; S.off_y = (int32_t)(v << 10) >> 21; }
                    S.gp0_words++; i++;
                }
                else if (cmd <= 0x01) { S.gp0_words++; i++; }
                else break;
            }
        }
        for (; i < n; i++) {
            uint32_t v = *(const uint32_t *)(ram + ((a + 4 + 4 * i) & 0x1FFFFC));
            if (S.skip) { S.skip--; continue; }
            int r = gw_gp0(v);
            if (r == 0xA0) {
                uint32_t wh = S.pk[2], iw = wh & 0x3FF, ih = (wh >> 16) & 0x1FF;
                S.unsupported++;
                S.skip = (int)(((iw ? iw : 1024) * (ih ? ih : 512) + 1) / 2);
            }
            else if (r == 0xC0) S.unsupported++;
        }
        if ((h & 0x800000) || (h & 0xFFFFFF) == 0xFFFFFF) break;
        a = h & 0x1FFFFC;
    }
#if GW_OTZ
    if (S.ot_n) { S.depth_z = S.ot_zbase - 1; S.ot_n = 0; }
    S.z_floor = -27000;
#endif
    return 0;
}
#undef S
#endif

#include <stdint.h>
#include <string.h>

#define DTCM_ZI __attribute__((section(".sbss")))
#if defined(RR_NWRAM) && defined(MDEC_IN_NWRAM)
#define MDEC_NW __attribute__((section(".nwram.text"), noinline))
#else
#define MDEC_NW __attribute__((noinline))
#endif

#define E_EOB 0xFFFFu
#define E_ESC 0xFFFEu
static uint16_t ac_tab[12][32] DTCM_ZI;

static const uint8_t b14[][4] = {
    {2,0x3,0,1},{3,0x3,1,1},{4,0x4,0,2},{4,0x5,2,1},{5,0x5,0,3},{5,0x7,3,1},{5,0x6,4,1},
    {6,0x6,1,2},{6,0x7,5,1},{6,0x5,6,1},{6,0x4,7,1},
    {7,0x6,0,4},{7,0x4,2,2},{7,0x7,8,1},{7,0x5,9,1},
    {8,0x26,0,5},{8,0x21,0,6},{8,0x25,1,3},{8,0x24,3,2},{8,0x27,10,1},{8,0x23,11,1},{8,0x22,12,1},{8,0x20,13,1},
    {10,0xA,0,7},{10,0xC,1,4},{10,0xB,2,3},{10,0xF,4,2},{10,0x9,5,2},{10,0xE,14,1},{10,0xD,15,1},{10,0x8,16,1},
    {12,0x1D,0,8},{12,0x18,0,9},{12,0x13,0,10},{12,0x10,0,11},{12,0x1B,1,5},{12,0x14,2,4},{12,0x1C,3,3},
    {12,0x12,4,3},{12,0x1E,6,2},{12,0x15,7,2},{12,0x11,8,2},{12,0x1F,17,1},{12,0x1A,18,1},{12,0x19,19,1},
    {12,0x17,20,1},{12,0x16,21,1},
    {13,0x1A,0,12},{13,0x19,0,13},{13,0x18,0,14},{13,0x17,0,15},{13,0x16,1,6},{13,0x15,1,7},{13,0x14,2,5},
    {13,0x13,3,4},{13,0x12,5,3},{13,0x11,9,2},{13,0x10,10,2},{13,0x1F,22,1},{13,0x1E,23,1},{13,0x1D,24,1},
    {13,0x1C,25,1},{13,0x1B,26,1},
    {14,0x1F,0,16},{14,0x1E,0,17},{14,0x1D,0,18},{14,0x1C,0,19},{14,0x1B,0,20},{14,0x1A,0,21},{14,0x19,0,22},
    {14,0x18,0,23},{14,0x17,0,24},{14,0x16,0,25},{14,0x15,0,26},{14,0x14,0,27},{14,0x13,0,28},{14,0x12,0,29},
    {14,0x11,0,30},{14,0x10,0,31},
    {15,0x18,0,32},{15,0x17,0,33},{15,0x16,0,34},{15,0x15,0,35},{15,0x14,0,36},{15,0x13,0,37},{15,0x12,0,38},
    {15,0x11,0,39},{15,0x10,0,40},{15,0x1F,1,8},{15,0x1E,1,9},{15,0x1D,1,10},{15,0x1C,1,11},{15,0x1B,1,12},
    {15,0x1A,1,13},{15,0x19,1,14},
    {16,0x13,1,15},{16,0x12,1,16},{16,0x11,1,17},{16,0x10,1,18},{16,0x14,6,3},{16,0x1A,11,2},{16,0x19,12,2},
    {16,0x18,13,2},{16,0x17,14,2},{16,0x16,15,2},{16,0x15,16,2},{16,0x1F,27,1},{16,0x1E,28,1},{16,0x1D,29,1},
    {16,0x1C,30,1},{16,0x1B,31,1},
};

static void put_code(int len, uint32_t code, uint16_t e)
{
    int lz = 0;
    while (lz < len && !((code >> (len - 1 - lz)) & 1)) lz++;
    int rl = len - lz - 1;
    uint32_t rest = code & ((1u << rl) - 1);
    for (uint32_t i = 0; i < (1u << (5 - rl)); i++) ac_tab[lz][rest << (5 - rl) | i] = e;
}

static const uint8_t zz_init[64] = {
     0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static const uint8_t qt_nat[64] = {
     2,16,19,22,26,27,29,34, 16,16,22,24,27,29,34,37, 19,22,26,27,29,34,34,38, 22,22,26,27,29,34,37,40,
    22,26,27,29,32,35,40,48, 26,27,29,32,35,40,48,58, 26,27,29,34,38,46,56,69, 27,29,35,38,46,56,69,83 };
static uint8_t zz[64] DTCM_ZI;
static uint8_t qz[64] DTCM_ZI;
#define C5_OFS 320
static uint8_t c5[1024] DTCM_ZI;

void mdec_init(void)
{
    static int done;
    if (done) return;
    done = 1;
    memset(ac_tab, 0, sizeof ac_tab);
    put_code(2, 0x2, E_EOB);
    put_code(6, 0x1, E_ESC);
    for (unsigned i = 0; i < sizeof b14 / sizeof b14[0]; i++)
        put_code(b14[i][0], b14[i][1], (uint16_t)(b14[i][0] | b14[i][2] << 5 | b14[i][3] << 10));
    for (int k = 0; k < 64; k++) { zz[k] = zz_init[k]; qz[k] = qt_nat[zz_init[k]]; }
    for (int i = 0; i < 1024; i++) { int v = i - C5_OFS; c5[i] = (uint8_t)((v < 0 ? 0 : v > 255 ? 255 : v) >> 3); }
}

typedef struct { const uint16_t *bp, *be; uint32_t bits; int nb; } BR;
static inline void refill_(BR *br)
{
    while (br->nb <= 16) { uint32_t w = br->bp < br->be ? *br->bp++ : 0; br->bits |= w << (16 - br->nb); br->nb += 16; }
}
static inline uint32_t take_(BR *br, int n) { uint32_t v = br->bits >> (32 - n); br->bits <<= n; br->nb -= n; return v; }
#define refill() refill_(br)
#define take(n) take_(br, n)

static inline int dc_size(BR *br, int chroma)
{
    refill();
    if (!chroma) {
        uint32_t t = br->bits >> 29;
        if (t < 2) { take(2); return 1; }
        if (t < 4) { take(2); return 2; }
        if (t == 4) { take(3); return 0; }
        if (t == 5) { take(3); return 3; }
        if (t == 6) { take(3); return 4; }
        int n = 3; while (n < 8 && (br->bits >> (31 - n) & 1)) n++;
        take(n + 1); return n + 2;
    } else {
        uint32_t t = br->bits >> 30;
        if (t < 3) { take(2); return (int)t; }
        int n = 2; while (n < 8 && (br->bits >> (31 - n) & 1)) n++;
        take(n + 1); return n + 1;
    }
}

static inline int read_block(BR *br, int16_t *blk, int ver, int q, int chroma, int *pred)
{
    int dc;
    if (ver == 3) {
        int s = dc_size(br, chroma);
        int d = 0;
        if (s) { refill(); d = (int)take(s); if (!(d >> (s - 1))) d -= (1 << s) - 1; }
        dc = *pred + d * 4;
        *pred = dc;
    } else {
        refill(); dc = (int)take(10); if (dc & 0x200) dc -= 0x400;
    }
    if (dc < -512) dc = -512; else if (dc > 511) dc = 511;
    blk[0] = (int16_t)(dc * 2);
    int rows = 1, k = 0;
    for (;;) {
        refill();
        if (!br->bits) return -1;
        int lz = __builtin_clz(br->bits);
        if (lz > 11) return -1;
        uint32_t e = ac_tab[lz][(br->bits << (lz + 1)) >> 27];
        int run, lev;
        if (e >= E_ESC) {
            if (e == E_EOB) { take(2); return rows; }
            take(6); refill();
            uint32_t v = take(16);
            run = (int)(v >> 10); lev = (int)(v & 0x3FF); if (lev & 0x200) lev -= 0x400;
        } else {
            if (!e) return -1;
            take((int)(e & 31));
            run = (int)(e >> 5 & 31); lev = (int)(e >> 10);
            if (take(1)) lev = -lev;
        }
        k += run + 1;
        if (k > 63) return -1;
        int v = lev * qz[k] * q;
        v = v < 0 ? -((-v) >> 3) : v >> 3;
        if (v < -2048) v = -2048; else if (v > 2047) v = 2047;
        int n = zz[k];
        blk[n] = (int16_t)v;
        rows |= 1 << (n >> 3);
    }
}

#define W1 2841
#define W2 2676
#define W3 2408
#define W5 1609
#define W6 1108
#define W7 565

static inline void idct_row(int16_t *b)
{
    int x0, x1, x2, x3, x4, x5, x6, x7, x8;
    if (!((x1 = b[4] << 11) | (x2 = b[6]) | (x3 = b[2]) | (x4 = b[1]) | (x5 = b[7]) | (x6 = b[5]) | (x7 = b[3]))) {
        int16_t v = (int16_t)(b[0] << 3);
        b[0] = b[1] = b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = v;
        return;
    }
    x0 = (b[0] << 11) + 128;
    x8 = W7 * (x4 + x5); x4 = x8 + (W1 - W7) * x4; x5 = x8 - (W1 + W7) * x5;
    x8 = W3 * (x6 + x7); x6 = x8 - (W3 - W5) * x6; x7 = x8 - (W3 + W5) * x7;
    x8 = x0 + x1; x0 -= x1;
    x1 = W6 * (x3 + x2); x2 = x1 - (W2 + W6) * x2; x3 = x1 + (W2 - W6) * x3;
    x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
    x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2;
    x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
    b[0] = (int16_t)((x7 + x1) >> 8); b[1] = (int16_t)((x3 + x2) >> 8);
    b[2] = (int16_t)((x0 + x4) >> 8); b[3] = (int16_t)((x8 + x6) >> 8);
    b[4] = (int16_t)((x8 - x6) >> 8); b[5] = (int16_t)((x0 - x4) >> 8);
    b[6] = (int16_t)((x3 - x2) >> 8); b[7] = (int16_t)((x7 - x1) >> 8);
}

static inline int clamp_u8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static inline void idct_col(const int16_t *b, uint8_t *o, int stride)
{
    int x0, x1, x2, x3, x4, x5, x6, x7, x8;
    if (!((x1 = b[8 * 4] << 8) | (x2 = b[8 * 6]) | (x3 = b[8 * 2]) | (x4 = b[8 * 1]) | (x5 = b[8 * 7]) | (x6 = b[8 * 5]) | (x7 = b[8 * 3]))) {
        uint8_t v = (uint8_t)clamp_u8(((b[0] + 32) >> 6) + 128);
        for (int y = 0; y < 8; y++) o[y * stride] = v;
        return;
    }
    x0 = (b[0] << 8) + 8192;
    x8 = W7 * (x4 + x5) + 4; x4 = (x8 + (W1 - W7) * x4) >> 3; x5 = (x8 - (W1 + W7) * x5) >> 3;
    x8 = W3 * (x6 + x7) + 4; x6 = (x8 - (W3 - W5) * x6) >> 3; x7 = (x8 - (W3 + W5) * x7) >> 3;
    x8 = x0 + x1; x0 -= x1;
    x1 = W6 * (x3 + x2) + 4; x2 = (x1 - (W2 + W6) * x2) >> 3; x3 = (x1 + (W2 - W6) * x3) >> 3;
    x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
    x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2;
    x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
    o[0 * stride] = (uint8_t)clamp_u8(((x7 + x1) >> 14) + 128);
    o[1 * stride] = (uint8_t)clamp_u8(((x3 + x2) >> 14) + 128);
    o[2 * stride] = (uint8_t)clamp_u8(((x0 + x4) >> 14) + 128);
    o[3 * stride] = (uint8_t)clamp_u8(((x8 + x6) >> 14) + 128);
    o[4 * stride] = (uint8_t)clamp_u8(((x8 - x6) >> 14) + 128);
    o[5 * stride] = (uint8_t)clamp_u8(((x0 - x4) >> 14) + 128);
    o[6 * stride] = (uint8_t)clamp_u8(((x3 - x2) >> 14) + 128);
    o[7 * stride] = (uint8_t)clamp_u8(((x7 - x1) >> 14) + 128);
}

static inline void idct_col4(const int16_t *b, uint8_t *o, int stride)
{
    int x0, x1, x2, x3, x4, x5, x6, x7, x8;
    x3 = b[8 * 2]; x4 = b[8 * 1]; x7 = b[8 * 3];
    if (!(x3 | x4 | x7)) {
        uint8_t v = (uint8_t)clamp_u8(((b[0] + 32) >> 6) + 128);
        for (int y = 0; y < 8; y++) o[y * stride] = v;
        return;
    }
    x0 = (b[0] << 8) + 8192;
    x5 = (W7 * x4 + 4) >> 3; x4 = (W1 * x4 + 4) >> 3;
    x6 = (W3 * x7 + 4) >> 3; x7 = (4 - W5 * x7) >> 3;
    x8 = x0;
    x2 = (W6 * x3 + 4) >> 3; x3 = (W2 * x3 + 4) >> 3;
    x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
    x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2;
    x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
    o[0 * stride] = (uint8_t)clamp_u8(((x7 + x1) >> 14) + 128);
    o[1 * stride] = (uint8_t)clamp_u8(((x3 + x2) >> 14) + 128);
    o[2 * stride] = (uint8_t)clamp_u8(((x0 + x4) >> 14) + 128);
    o[3 * stride] = (uint8_t)clamp_u8(((x8 + x6) >> 14) + 128);
    o[4 * stride] = (uint8_t)clamp_u8(((x8 - x6) >> 14) + 128);
    o[5 * stride] = (uint8_t)clamp_u8(((x0 - x4) >> 14) + 128);
    o[6 * stride] = (uint8_t)clamp_u8(((x3 - x2) >> 14) + 128);
    o[7 * stride] = (uint8_t)clamp_u8(((x7 - x1) >> 14) + 128);
}

MDEC_NW static int block(BR *br, uint8_t *out, int stride, int ver, int q, int chroma, int *pred, unsigned cols)
{
    int16_t b[64] __attribute__((aligned(4)));
    for (int i = 0; i < 32; i++) ((volatile uint32_t *)b)[i] = 0;
    int rows = read_block(br, b, ver, q, chroma, pred);
    if (rows < 0) return -1;
    if (rows == 1 && !(b[1] | b[2] | b[3] | b[4] | b[5] | b[6] | b[7])) {
        uint8_t v = (uint8_t)clamp_u8(((b[0] + 4) >> 3) + 128);
        uint32_t w = v * 0x01010101u;
        for (int y = 0; y < 8; y++) { uint32_t *o = (uint32_t *)(out + y * stride); o[0] = w; o[1] = w; }
        return 0;
    }
    for (int r = 0; r < 8; r++) if (rows >> r & 1) idct_row(b + r * 8);
    if (!(rows & 0xF0)) { for (int x = 0; x < 8; x++) if (cols >> x & 1) idct_col4(b + x, out + x, stride); }
    else for (int x = 0; x < 8; x++) if (cols >> x & 1) idct_col(b + x, out + x, stride);
    return 0;
}

#define SH 160
uint32_t hw_sysclk(void);
volatile uint32_t mdec_t[2];
MDEC_NW int mdec_frame(const void *data, uint32_t len, int w, int h, uint16_t *dst, int stride)
{
    const uint16_t *hd = data;
    if (len < 8 || hd[1] != 0x3800) return -1;
    if (h > SH || w > 320) return -3;
    int q = hd[2] & 63, ver = hd[3];
    if (ver != 2 && ver != 3) return -2;
    BR st = { hd + 4, hd + len / 2, 0, 0 }, *br = &st;
    int py = 0, pcb = 0, pcr = 0, mbs = 0, oh = h * 4 / 5;
    uint8_t Y[SH * 16] __attribute__((aligned(4))), Cb[SH / 2 * 8] __attribute__((aligned(4))), Cr[SH / 2 * 8] __attribute__((aligned(4)));
    for (int mx = 0; mx < w / 16; mx++) {
        int ox0 = (mx * 64 + 4) / 5, ox1 = ((mx + 1) * 64 + 4) / 5, n = ox1 - ox0;
        uint8_t sx[16];
        unsigned ycols = 0, ccols = 0;
        for (int i = 0; i < n; i++) {
            int s = (ox0 + i) * 5 / 4 - mx * 16;
            sx[i] = (uint8_t)s; ycols |= 1u << s; ccols |= 1u << (s >> 1);
        }
        uint32_t ta = hw_sysclk();
        for (int my = 0; my < h / 16; my++) {
            uint8_t *yb = Y + my * 256, *cbb = Cb + my * 64, *crb = Cr + my * 64;
            if (block(br, crb, 8, ver, q, 1, &pcr, ccols) || block(br, cbb, 8, ver, q, 1, &pcb, ccols)
                || block(br, yb, 16, ver, q, 0, &py, ycols & 255) || block(br, yb + 8, 16, ver, q, 0, &py, ycols >> 8)
                || block(br, yb + 128, 16, ver, q, 0, &py, ycols & 255) || block(br, yb + 136, 16, ver, q, 0, &py, ycols >> 8)) return mbs;
            mbs++;
        }
        uint32_t tb = hw_sysclk(); mdec_t[0] += tb - ta;
        for (int oy = 0; oy < oh; oy += 2) {
            int sy0 = oy * 5 / 4, sy1 = (oy + 1) * 5 / 4;
            const uint8_t *y0 = Y + sy0 * 16, *y1 = Y + sy1 * 16, *cbr = Cb + (sy0 >> 1) * 8, *crr = Cr + (sy0 >> 1) * 8;
            uint16_t *o0 = dst + oy * stride + ox0, *o1 = o0 + (oy + 1 < oh ? stride : 0);
            int i = 0;
            while (i < n) {
                int s = sx[i], c = s >> 1, cb = cbr[c] - 128, cr = crr[c] - 128;
                const uint8_t *pr = c5 + C5_OFS + ((cr * 359) >> 8), *pg = c5 + C5_OFS - ((cb * 88 + cr * 183) >> 8), *pb = c5 + C5_OFS + ((cb * 454) >> 8);
#define PX(yv) (uint32_t)(pr[yv] | pg[yv] << 5 | pb[yv] << 10 | 0x8000)
                if (((ox0 + i) & 1) || i + 1 == n) {
                    o0[i] = (uint16_t)PX(y0[s]); o1[i] = (uint16_t)PX(y1[s]);
                    i++;
                } else {
                    int s2 = sx[i + 1];
                    *(uint32_t *)(o0 + i) = PX(y0[s]) | PX(y0[s2]) << 16;
                    *(uint32_t *)(o1 + i) = PX(y1[s]) | PX(y1[s2]) << 16;
                    i += 2;
                }
#undef PX
            }
        }
        mdec_t[1] += hw_sysclk() - tb;
    }
    return mbs;
}

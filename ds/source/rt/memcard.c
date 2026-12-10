#include <nds.h>
#include <fat.h>
#include <stdio.h>
#include <string.h>
#include "rr.h"

#define MC_SIZE (128 * 1024)
static uint8_t mc[MC_SIZE];
static int mc_ready;
static uint8_t mc_new = 1;
static uint32_t mc_dirty_lo = MC_SIZE, mc_dirty_hi;
static uint32_t mc_dirty_at;
static char mc_path[256];
static int mc_has_file;
volatile uint32_t mc_stat[8] = { 0x4C43434Du, 0x31474F4Cu };
extern uint32_t hw_frames(void);

static void frame_sum(uint8_t *f)
{
    uint8_t x = 0;
    for (int i = 0; i < 127; i++) x ^= f[i];
    f[127] = x;
}
static void mc_format(void)
{
    memset(mc, 0, MC_SIZE);
    mc[0] = 'M'; mc[1] = 'C'; frame_sum(mc);
    for (int i = 1; i < 16; i++) {
        uint8_t *f = mc + i * 128;
        f[0] = 0xA0; f[8] = 0xFF; f[9] = 0xFF; frame_sum(f);
    }
    for (int i = 16; i < 36; i++) {
        uint8_t *f = mc + i * 128;
        memset(f, 0, 128); f[0] = f[1] = f[2] = f[3] = 0xFF; f[8] = f[9] = 0xFF; frame_sum(f);
    }
    memcpy(mc + 63 * 128, mc, 128);
}

static uint8_t bounce[512] __attribute__((aligned(32)));
static int put_range(FILE *f, uint32_t lo, uint32_t hi)
{
    if (fseek(f, (long)lo, SEEK_SET) != 0) return 0;
    for (uint32_t o = lo; o < hi; o += 512) {
        memcpy(bounce, mc + o, 512);
        if (fwrite(bounce, 1, 512, f) != 512) return 0;
    }
    return 1;
}

#ifndef MC_FILE
#define MC_FILE 1
#endif
void mc_init(void)
{
    mc_format();
    mc_ready = 1;
    char own[256];
    const char *a = NULL;
    if (MC_FILE && __system_argv && __system_argv->argvMagic == ARGV_MAGIC && __system_argv->argc > 0)
        a = __system_argv->argv[0];
    size_t n = a ? strlen(a) : 0;
    if (n < 5 || n > sizeof own - 5 || strncmp(a, "nitro:", 6) == 0 || !strchr(a, ':')) {
        printf("card: in RAM only (no ROM path)\n");
        return;
    }
    memcpy(own, a, n + 1);
    char *dot = strrchr(own, '.'), *sl = strrchr(own, '/');
    if (dot && (!sl || dot > sl)) strcpy(dot, ".mcd"); else strcat(own, ".mcd");
    if (!fatInitDefault()) { printf("card: no SD (RAM only)\n"); return; }
    FILE *f = fopen(own, "rb");
    if (f) {
        size_t got = fread(mc, 1, MC_SIZE, f);
        fclose(f);
        if (got != MC_SIZE || mc[0] != 'M' || mc[1] != 'C') { mc_format(); printf("card: %s unusable: new card (file kept)\n", own); return; }
        strcpy(mc_path, own); mc_has_file = 1;
        printf("card: %s\n", own);
        return;
    }
    f = fopen(own, "wb");
    int put = 0;
    if (f) { setvbuf(f, NULL, _IONBF, 0); put = put_range(f, 0, MC_SIZE); if (fclose(f) != 0) put = 0; }
    if (put) { strcpy(mc_path, own); mc_has_file = 1; printf("card: new %s\n", own); }
    else printf("card: cannot write %s (RAM only)\n", own);
}

int mc_present(int port) { return port == 0 && mc_ready; }
int mc_is_new(void) { return mc_new; }
const uint8_t *mc_frame(uint32_t n) { return mc + (n & 0x3FF) * 128; }
void mc_read_frame(uint32_t n, uint8_t *dst) { memcpy(dst, mc_frame(n), 128); mc_stat[2]++; }
void mc_write_frame(uint32_t n, const uint8_t *src)
{
    uint32_t o = (n & 0x3FF) * 128;
    if (memcmp(mc + o, src, 128)) {
        memcpy(mc + o, src, 128);
        if (o < mc_dirty_lo) mc_dirty_lo = o;
        if (o + 128 > mc_dirty_hi) mc_dirty_hi = o + 128;
    }
    mc_new = 0;
    mc_dirty_at = hw_frames();
    mc_stat[3]++;
}

void mc_poll(void)
{
    if (mc_dirty_hi <= mc_dirty_lo || hw_frames() - mc_dirty_at < 30) return;
    uint32_t lo = mc_dirty_lo & ~511u, hi = (mc_dirty_hi + 511) & ~511u;
    mc_dirty_lo = MC_SIZE; mc_dirty_hi = 0;
    if (!mc_has_file) return;
    FILE *f = fopen(mc_path, "r+b");
    if (f) setvbuf(f, NULL, _IONBF, 0);
    int ok = f && put_range(f, lo, hi);
    if (f && fclose(f) != 0) ok = 0;
    mc_stat[5]++;
    if (!ok) { mc_stat[6]++; printf("card: save to SD failed\n"); }
}

static int s_step, s_cmd;
static uint8_t s_msb, s_lsb, s_sum, s_buf[128], s_prev, s_bad;

void mc_sio_begin(void) { s_step = 0; s_cmd = 0; }

int mc_sio_byte(uint8_t in, uint8_t *out)
{
    int k = s_step++;
    if (k == 0) {
        s_cmd = in; mc_stat[4]++; mc_stat[7] = in;
        *out = (uint8_t)(mc_new ? 0x08 : 0x00);
        return in == 'R' || in == 'W' || in == 'S';
    }
    if (s_cmd == 'S') {
        static const uint8_t id[8] = { 0x5A, 0x5D, 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80 };
        *out = id[(k - 1) & 7];
        return k < 8;
    }
    if (k == 1) { *out = 0x5A; return 1; }
    if (k == 2) { *out = 0x5D; return 1; }
    if (k == 3) { s_msb = in; *out = 0x00; return 1; }
    if (k == 4) { s_lsb = in; *out = s_msb; s_sum = s_msb ^ s_lsb; s_prev = in; s_bad = ((s_msb << 8 | s_lsb) > 0x3FF); return 1; }
    uint32_t sec = (uint32_t)(s_msb << 8 | s_lsb) & 0x3FF;
    if (s_cmd == 'R') {
        if (k == 5) { *out = 0x5C; return 1; }
        if (k == 6) { *out = 0x5D; return 1; }
        if (s_bad) { *out = 0xFF; return 0; }
        if (k == 7) { *out = s_msb; mc_read_frame(sec, s_buf); return 1; }
        if (k == 8) { *out = s_lsb; return 1; }
        if (k < 9 + 128) { *out = s_buf[k - 9]; s_sum ^= s_buf[k - 9]; return 1; }
        if (k == 9 + 128) { *out = s_sum; return 1; }
        *out = 0x47; return 0;
    }

    if (k < 5 + 128) { s_buf[k - 5] = in; s_sum ^= in; *out = s_prev; s_prev = in; return 1; }
    if (k == 5 + 128) { *out = s_prev; s_bad |= (in != s_sum) << 1; return 1; }
    if (k == 6 + 128) { *out = 0x5C; return 1; }
    if (k == 7 + 128) { *out = 0x5D; return 1; }
    if (k == 8 + 128) {
        if (s_bad & 1) { *out = 0xFF; return 0; }
        if (s_bad & 2) { *out = 0x4E; return 0; }
        mc_write_frame(sec, s_buf);
        *out = 0x47; return 0;
    }
    *out = 0xFF; return 0;
}

#define NFD 4
static struct { int used, block, pos, size, mode; } fds[NFD];

static uint8_t *dir(int b) { return mc + b * 128; }
static uint32_t dir_size(int b) { const uint8_t *f = dir(b); return f[4] | f[5] << 8 | f[6] << 16 | (uint32_t)f[7] << 24; }
static int dir_next(int b) { const uint8_t *f = dir(b); int n = f[8] | f[9] << 8; return n == 0xFFFF ? -1 : n + 1; }
static void dir_write(int b) { uint8_t t[128]; memcpy(t, dir(b), 128); frame_sum(t); mc_write_frame((uint32_t)b, t); }

static int parse(uint32_t a, char *name)
{
    char s[64]; int n = 0;
    for (; n < 63; n++) { s[n] = (char)MR8(a + n); if (!s[n]) break; }
    s[n] = 0;
    if (strncmp(s, "bu", 2) != 0 || !s[2] || !s[3] || s[4] != ':') return -1;
    int port = s[2] - '0';
    strncpy(name, s + 5, 20); name[20] = 0;
    return port;
}
static int name_match(const char *pat, const uint8_t *nm)
{
    for (int i = 0; i < 20; i++) {
        char p = pat[i], c = (char)nm[i];
        if (p == '*') return 1;
        if (!p) return !c;
        if (p != '?' && p != c) return 0;
    }
    return 1;
}
static int find(const char *name)
{
    for (int b = 1; b < 16; b++)
        if (dir(b)[0] == 0x51 && strncmp((const char *)dir(b) + 10, name, 20) == 0) return b;
    return -1;
}

static uint32_t data_addr(int b, int pos) { return (uint32_t)b * 8192 + (uint32_t)pos; }

int mc_open(uint32_t name_a, uint32_t mode)
{
    char name[21];
    if (parse(name_a, name) != 0 || !mc_ready || !name[0]) return -1;
    int b = find(name);
    if (mode & 0x200) {
        if (b >= 0) return -1;
        int nb = (int)(mode >> 16); if (nb < 1) nb = 1;
        int fr[15], k = 0;
        for (int i = 1; i < 16 && k < nb; i++) { uint8_t s = dir(i)[0]; if (s == 0xA0 || s == 0xA1 || s == 0xA2 || s == 0xA3) fr[k++] = i; }
        if (k < nb) return -1;
        for (int i = 0; i < nb; i++) {
            uint8_t *f = dir(fr[i]);
            memset(f, 0, 128);
            f[0] = (uint8_t)(i == 0 ? 0x51 : i == nb - 1 ? 0x53 : 0x52);
            if (nb == 1) f[0] = 0x51;
            if (i == 0) { uint32_t sz = (uint32_t)nb * 8192; f[4] = (uint8_t)sz; f[5] = (uint8_t)(sz >> 8); f[6] = (uint8_t)(sz >> 16); }
            int nx = i + 1 < nb ? fr[i + 1] - 1 : 0xFFFF;
            f[8] = (uint8_t)nx; f[9] = (uint8_t)(nx >> 8);
            strncpy((char *)f + 10, name, 20);
            dir_write(fr[i]);
        }
        b = fr[0];
    }
    if (b < 0) return -1;
    for (int i = 0; i < NFD; i++)
        if (!fds[i].used) {
            fds[i].used = 1; fds[i].block = b; fds[i].pos = 0; fds[i].size = (int)dir_size(b); fds[i].mode = (int)mode;
            return 2 + i;
        }
    return -1;
}
static int fd_ok(uint32_t fd) { return fd >= 2 && fd < 2 + NFD && fds[fd - 2].used; }
int mc_close(uint32_t fd) { if (!fd_ok(fd)) return -1; fds[fd - 2].used = 0; return (int)fd; }
int mc_lseek(uint32_t fd, int32_t off, uint32_t how)
{
    if (!fd_ok(fd)) return -1;
    int p = how == 1 ? fds[fd - 2].pos + off : off;
    if (p < 0 || p > fds[fd - 2].size) return -1;
    return fds[fd - 2].pos = p;
}

int mc_rw(uint32_t fd, uint32_t addr, int32_t len, int wr)
{
    if (!fd_ok(fd) || len < 0) return -1;
    int i = (int)fd - 2;
    if (fds[i].pos + len > fds[i].size) len = fds[i].size - fds[i].pos;
    int done = 0;
    while (done < len) {
        int pos = fds[i].pos, b = fds[i].block;
        for (int k = pos / 8192; k > 0 && b > 0; k--) b = dir_next(b);
        if (b <= 0) break;
        uint32_t frame = data_addr(b, pos & 8191) / 128, off = (uint32_t)pos & 127;
        int n = 128 - (int)off; if (n > len - done) n = len - done;
        uint8_t t[128];
        memcpy(t, mc_frame(frame), 128);
        if (wr) { for (int j = 0; j < n; j++) t[off + j] = MR8(addr + done + j); mc_write_frame(frame, t); }
        else { for (int j = 0; j < n; j++) MW8(addr + done + j, t[off + j]); mc_stat[2]++; }
        done += n; fds[i].pos += n;
    }
    return done;
}

static char ff_pat[21];
static int ff_next = 16, ff_port = -1;
static uint32_t ff_out(uint32_t de)
{
    for (; ff_next < 16; ff_next++) {
        const uint8_t *f = dir(ff_next);
        if (f[0] != 0x51 || !name_match(ff_pat, f + 10)) continue;
        for (int j = 0; j < 20; j++) MW8(de + j, j < 20 ? f[10 + j] : 0);
        MW32(de + 0x14, 0x50);
        MW32(de + 0x18, dir_size(ff_next));
        MW32(de + 0x1C, 0);
        MW32(de + 0x20, (uint32_t)ff_next);
        MW32(de + 0x24, 0);
        ff_next++;
        return de;
    }
    return 0;
}
uint32_t mc_firstfile(uint32_t pat_a, uint32_t de)
{
    ff_port = parse(pat_a, ff_pat);
    ff_next = 1;
    if (ff_port != 0 || !mc_ready) { ff_next = 16; return 0; }
    if (!ff_pat[0]) strcpy(ff_pat, "*");
    return ff_out(de);
}
uint32_t mc_nextfile(uint32_t de) { return ff_port == 0 ? ff_out(de) : 0; }

void hle_firstfile(R3K *c) { c->r[2] = mc_firstfile(c->r[4], c->r[5]); }

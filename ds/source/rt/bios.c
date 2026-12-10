#include <stdio.h>
#include <string.h>
#include "rr.h"

static uint32_t rand_state = 0x24040001;

#define MAX_EVENTS 32
static struct { uint32_t cls, spec, mode, func; int open, fired; } events[MAX_EVENTS];
static void event_fire(uint32_t cls, uint32_t spec)
{
    for (int i = 0; i < MAX_EVENTS; i++)
        if (events[i].open && events[i].cls == cls && (events[i].spec & spec)) events[i].fired = 1;
}
static void card_event(uint32_t spec)
{
    event_fire(0xF4000001, spec);
    event_fire(0xF0000011, spec);
}
#define CARD_DONE 0x0004
#define CARD_TIMEOUT 0x0100
#define CARD_NEW 0x2000
int mc_present(int port), mc_is_new(void);
void mc_read_frame(uint32_t n, uint8_t *dst), mc_write_frame(uint32_t n, const uint8_t *src);
int mc_open(uint32_t name, uint32_t mode), mc_close(uint32_t fd), mc_lseek(uint32_t fd, int32_t off, uint32_t how);
int mc_rw(uint32_t fd, uint32_t addr, int32_t len, int wr);
uint32_t mc_firstfile(uint32_t pat, uint32_t de), mc_nextfile(uint32_t de);
volatile uint32_t bios_card_log[34] = { 0x44524143u, 0x31474F4Cu };
static void card_log(uint32_t key, uint32_t a0)
{
    if (key == 0xA0AB) return;
    uint32_t n = bios_card_log[2]++ % 15;
    bios_card_log[3 + 2 * n] = key; bios_card_log[4 + 2 * n] = a0;
}

static int card_slot(uint32_t port) { return mc_present((int)((port >> 4) & 3)) ? 1 : 0; }
volatile uint32_t dbg_last_bios, dbg_bios_ra;
void pad_init(uint32_t buf1, uint32_t buf2), pad_start(void), pad_stop(void);
void irq_enq(uint32_t prio, uint32_t s), irq_deq(uint32_t prio, uint32_t s);

static void str_out(uint32_t a)
{
    for (uint32_t ch; (ch = MR8(a)) != 0; a++) putchar((int)ch);
}

void rr_bios(R3K *c, uint32_t table)
{
    extern void irq_poll(void), irq_set_exit(uint32_t), irq_return(R3K *);
    irq_poll();
    uint32_t n = c->r[9], a0 = c->r[4], a1 = c->r[5], a2 = c->r[6];
    uint32_t *v0 = &c->r[2];
    uint32_t key = (table << 8) | n;
    dbg_last_bios = key | (c->r[31] & 0xFFFF0000u ? 0 : 0) ;
    dbg_bios_ra = c->r[31];
    switch (key) {

    case 0xA013: {
        static const int regs[12] = { 31, 29, 30, 16, 17, 18, 19, 20, 21, 22, 23, 28 };
        for (int i = 0; i < 12; i++) MW32(a0 + 4 * i, c->r[regs[i]]);
        *v0 = 0;
        return;
    }
    case 0xA014: rr_fatal("longjmp (not supported yet)\nra=%08lX", c->r[31]);
    case 0xA018: { uint32_t x = 0, y = 0; while (a2--) { x = MR8(a0++); y = MR8(a1++); if (!x || x != y) break; } *v0 = x - y; return; }
    case 0xA02C: if (a0 < a1) for (uint32_t i = 0; i < a2; i++) MW8(a0 + i, MR8(a1 + i));
                 else for (uint32_t i = a2; i-- > 0;) MW8(a0 + i, MR8(a1 + i));
                 *v0 = a0; return;
    case 0xA02D: { int32_t d = 0; for (uint32_t i = 0; i < a2 && !d; i++) d = (int32_t)MR8(a0 + i) - (int32_t)MR8(a1 + i); *v0 = (uint32_t)d; return; }
    case 0xA02E: { *v0 = 0; for (uint32_t i = 0; i < a2; i++) if (MR8(a0 + i) == (a1 & 0xFF)) { *v0 = a0 + i; break; } return; }
    case 0xA09F: return;
    case 0xA070: case 0xA071: case 0xA072: return;
    case 0xA0AB: case 0xA0AC:
        card_log(key, a0);

        card_event(!card_slot(a0) ? CARD_TIMEOUT : key == 0xA0AB && mc_is_new() ? CARD_NEW : CARD_DONE); *v0 = 1; return;

    case 0xB04A: case 0xB04B: case 0xB04C: *v0 = 1; return;
    case 0xB04E: case 0xB04F: {
        card_log(key, a0 | a1 << 8);
        if (!card_slot(a0) || a1 > 0x3FF) { card_event(CARD_TIMEOUT); *v0 = card_slot(a0) ? 0 : 1; return; }
        uint8_t t[128];
        if (key == 0xB04E) { for (int i = 0; i < 128; i++) t[i] = MR8(a2 + i); mc_write_frame(a1, t); }
        else { mc_read_frame(a1, t); for (int i = 0; i < 128; i++) MW8(a2 + i, t[i]); }
        card_event(CARD_DONE); *v0 = 1; return;
    }
    case 0xB050: case 0xB05C: *v0 = 0; return;
    case 0xB032: {
        int fd = mc_open(a0, a1); card_log(key, (uint32_t)fd);
        *v0 = (uint32_t)fd; return;
    }
    case 0xB033: *v0 = (uint32_t)mc_lseek(a0, (int32_t)a1, a2); return;
    case 0xB034: case 0xB035: {
        int n = mc_rw(a0, a1, (int32_t)a2, key == 0xB035); card_log(key, (uint32_t)n);
        if (n >= 0) card_event(CARD_DONE);
        *v0 = (uint32_t)n; return;
    }
    case 0xB036: *v0 = (uint32_t)mc_close(a0); return;
    case 0xB042: card_log(key, 0); *v0 = mc_firstfile(a0, a1); return;
    case 0xB043: *v0 = mc_nextfile(a0); return;
    case 0xB007: event_fire(a0, a1); return;
    case 0xB020: {
        for (int i = 0; i < MAX_EVENTS; i++)
            if (events[i].open && events[i].cls == a0 && (events[i].spec & a1)) events[i].fired = 0;
        return;
    }
    case 0xB00A: {
        uint32_t i = a0 & 0xFFFF;
        if (i < MAX_EVENTS && events[i].fired) events[i].fired = 0;
        *v0 = 1;
        return;
    }
    case 0xB015: pad_init(a1, a2); *v0 = 1; return;
    case 0xB047: case 0xB048: return;

    case 0xB056: *v0 = 0x00000674; return;
    case 0xB057: *v0 = 0x00000874; return;
    case 0xA017: { uint32_t x, y; do { x = MR8(a0++); y = MR8(a1++); } while (x && x == y); *v0 = x - y; return; }
    case 0xA019: { uint32_t d = a0, ch; do { ch = MR8(a1++); MW8(a0++, ch); } while (ch); *v0 = d; return; }
    case 0xA01B: { uint32_t l = 0; while (MR8(a0 + l)) l++; *v0 = l; return; }
    case 0xA028: for (uint32_t i = 0; i < a1; i++) MW8(a0 + i, 0); *v0 = a0; return;
    case 0xA02A: for (uint32_t i = 0; i < a2; i++) MW8(a0 + i, MR8(a1 + i)); *v0 = a0; return;
    case 0xA02B: for (uint32_t i = 0; i < a2; i++) MW8(a0 + i, a1); *v0 = a0; return;
    case 0xA02F: rand_state = rand_state * 0x41C64E6D + 12345; *v0 = (rand_state >> 16) & 0x7FFF; return;
    case 0xA030: rand_state = a0; return;
    case 0xA039: return;
    case 0xA044: return;
    case 0xA049: rr_io_write(0x1F801810, a0, 4); return;

    case 0xB008: {
        for (int i = 0; i < MAX_EVENTS; i++)
            if (!events[i].open) {
                events[i].open = 1; events[i].fired = 0;
                events[i].cls = a0; events[i].spec = a1; events[i].mode = a2; events[i].func = c->r[7];
                *v0 = 0xF1000000 | i;
                return;
            }
        *v0 = 0xFFFFFFFF;
        return;
    }
    case 0xB009: if ((a0 & 0xFFFF) < MAX_EVENTS) events[a0 & 0xFFFF].open = 0; *v0 = 1; return;
    case 0xB00C: case 0xB00D: *v0 = 1; return;
    case 0xB00B: {
        uint32_t i = a0 & 0xFFFF;
        *v0 = 0;
        if (i < MAX_EVENTS && events[i].fired) { events[i].fired = 0; *v0 = 1; }
        return;
    }
    case 0xB017: irq_return(c); return;
    case 0xB018: irq_set_exit(0); return;
    case 0xB019: irq_set_exit(a0); return;
    case 0xB03F: str_out(a0); putchar('\n'); return;
    case 0xB012: pad_init(a0, a2); *v0 = 1; return;
    case 0xB013: pad_start(); *v0 = 1; return;
    case 0xB014: pad_stop(); *v0 = 1; return;
    case 0xB05B: return;

    case 0xC002: irq_enq(a0, a1); *v0 = 1; return;
    case 0xC003: irq_deq(a0, a1); *v0 = 1; return;
    case 0xC00A: *v0 = 1; return;
    }
    rr_fatal("BIOS %02lX:%02lX not done\nra=%08lX", table, n, c->r[31]);
}

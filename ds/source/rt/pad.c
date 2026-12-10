#include <nds.h>
#include "rr.h"

static uint32_t buf[2];
static int started;

enum { P_SELECT = 0x0001, P_START = 0x0008, P_UP = 0x0010, P_RIGHT = 0x0020, P_DOWN = 0x0040,
       P_LEFT = 0x0080, P_L2 = 0x0100, P_R2 = 0x0200, P_L1 = 0x0400, P_R1 = 0x0800,
       P_TRIANGLE = 0x1000, P_CIRCLE = 0x2000, P_CROSS = 0x4000, P_SQUARE = 0x8000 };

#include <stdio.h>
void pad_init(uint32_t buf1, uint32_t buf2)
{
    buf[0] = buf1; buf[1] = buf2; started = 1;
    printf("pad: buffers %08lX %08lX\n", buf1, buf2);
}
void pad_start(void) { started = 1; }
void pad_stop(void) { started = 0; }

#ifdef PAD_SCRIPT

volatile uint32_t pad_script_presses;
static uint32_t scripted(void)
{
    extern uint32_t hw_frames(void);
    uint32_t f = hw_frames();
    if (f < 1500 || (f - 1500) % 60 >= 8) return 0;
    if ((f - 1500) % 60 == 0) pad_script_presses++;
    return ((f - 1500) / 60) % 5 == 0 ? KEY_START : KEY_B;
}
#endif

static uint16_t ps1_buttons(void)
{
    scanKeys();
    uint32_t k = keysHeld(), b = 0;
#ifdef PAD_SCRIPT
    k |= scripted();
#endif
    if (k & KEY_A) b |= P_CIRCLE;
    if (k & KEY_B) b |= P_CROSS;
    if (k & KEY_X) b |= P_TRIANGLE;
    if (k & KEY_Y) b |= P_SQUARE;
    if (k & KEY_L) b |= P_L1;
    if (k & KEY_R) b |= P_R1;
    if (k & KEY_START) b |= P_START;
    if (k & KEY_SELECT) b |= P_SELECT;
    if (k & KEY_UP) b |= P_UP;
    if (k & KEY_DOWN) b |= P_DOWN;
    if (k & KEY_LEFT) b |= P_LEFT;
    if (k & KEY_RIGHT) b |= P_RIGHT;
    return (uint16_t)~b;
}

volatile uint32_t pad_last;
uint32_t pad_buttons_now(void) { return ps1_buttons(); }

void hw_raise(uint32_t bits);
void mc_sio_begin(void);
int mc_sio_byte(uint8_t in, uint8_t *out);
static int sio_seq = -1, sio_rx_full, sio_irq, sio_ack;
static int sio_noack;
static uint8_t sio_rx = 0xFF;
static uint16_t sio_ctrl, sio_mode, sio_baud, sio_buttons;
volatile uint32_t sio_count;

volatile uint32_t sio_access;

void sio_ack_due(void)
{
    if (!sio_ack) return;
    sio_ack = 0; sio_irq = 1;
    hw_raise(0x80);
}
uint32_t sio_read(uint32_t off, int size)
{
    (void)size;
    sio_access++;
    switch (off) {
    case 0x0: sio_rx_full = 0; return sio_rx;
    case 0x4: return 0x5 | (sio_rx_full << 1) | (sio_irq << 9);
    case 0x8: return sio_mode;
    case 0xA: return sio_ctrl;
    case 0xE: return sio_baud;
    }
    return 0;
}

void sio_write(uint32_t off, uint32_t v, int size)
{
    (void)size;
    sio_access += 0x10000;
    if (off == 0xA) { static int n; if (n++ < 3) printf("sio ctrl %04lX\n", v); }
    if (off == 0x0) { static int n; if (n++ < 3) printf("sio tx %02lX ctrl %04X\n", v, sio_ctrl); }
    switch (off) {
    case 0x0: {
        uint8_t in = (uint8_t)v, out = 0xFF;
        int ack = 0, port2 = (sio_ctrl >> 13) & 1;
        if (!(sio_ctrl & 2)) break;
        switch (sio_seq) {
        case 0:
            if (in == 0x01 && !port2) { ack = 1; sio_seq = 1; sio_buttons = ps1_buttons(); pad_last = sio_buttons; sio_count++; }
            else if (in == 0x81 && !port2) { ack = 1; sio_seq = 10; mc_sio_begin(); }
            else sio_seq = -1;
            break;
        case 10: ack = mc_sio_byte(in, &out); if (!ack) sio_seq = -1; break;

        case 1: out = 0x41; if (in == 0x42) { ack = 1; sio_seq = 2; } else sio_seq = -1; break;
        case 2: out = 0x5A; ack = 1; sio_seq = 3; break;
        case 3: out = sio_buttons & 0xFF; ack = 1; sio_seq = 4; break;
        case 4: out = sio_buttons >> 8; sio_seq = -1; break;
        default: break;
        }

        sio_rx = out; sio_rx_full = 1; sio_ack = ack && (sio_ctrl & 0x1000);
        sio_noack = !ack;
        break;
    }
    case 0x8: sio_mode = (uint16_t)v; break;
    case 0xA:
        if (((v ^ sio_ctrl) & 0x2002u) || (v & 0x40)) sio_noack = 0;
        if (v & 0x40) { sio_seq = -1; sio_irq = 0; sio_rx_full = 0; }
        if (v & 0x10) sio_irq = 0;
        if ((v & 2) && !(sio_ctrl & 2)) sio_seq = 0;
        if (!(v & 2)) sio_seq = -1;
        if (((v >> 13) & 1) != ((sio_ctrl >> 13) & 1) && (v & 2)) sio_seq = 0;
        sio_ctrl = (uint16_t)(v & ~0x50u);
        break;
    case 0xE: sio_baud = (uint16_t)v; break;
    }
}

void pad_vblank(void)
{
    extern void mc_poll(void);
    mc_poll();
    if (!started) return;
    uint16_t b = ps1_buttons();
    pad_last = b;
    if (buf[0]) { MW8(buf[0], 0x00); MW8(buf[0] + 1, 0x41); MW8(buf[0] + 2, b & 0xFF); MW8(buf[0] + 3, b >> 8); }
    if (buf[1]) { MW8(buf[1], 0xFF); MW8(buf[1] + 1, 0x00); }
}

#ifndef PADT_AB
#define PADT_AB 1
#endif
volatile int pad_fast = PADT_AB;
void F_8009A5B0_orig(R3K *c);
void hle_PadTimeout(R3K *c)
{
    if (!pad_fast) { F_8009A5B0_orig(c); return; }
    c->r[2] = 1;
}

#ifndef PADW_AB
#define PADW_AB 1
#endif
volatile int pad_wfast = PADW_AB;
void F_8009A590_orig(R3K *c);
uint32_t sio_wskips;
void hle_PadSetTimeout(R3K *c)
{
    F_8009A590_orig(c);
    if (pad_wfast && sio_noack && !sio_ack && !sio_irq) {
        uint32_t s = MR32(0x80114530u), to = c->r[4];
        MW32(0x80114530u, (s - (to << 3) - 1) & 0xFFFFu);
        sio_wskips++;
    }
}

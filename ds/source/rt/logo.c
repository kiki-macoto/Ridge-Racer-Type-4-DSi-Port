#include <nds.h>
#include <stdlib.h>
#include <string.h>

#if __has_include("logo_bin.h")
#include "logo_bin.h"
#define HAVE_LOGO 1
#else
#define HAVE_LOGO 0
#endif
#ifndef LOGO_HOLD
#define LOGO_HOLD 60
#endif

static int logo_on;
static uint8_t a_cr;
static uint32_t dispcnt;
static uint16_t *a_save;

#ifndef LOGO_FADE
#define LOGO_FADE 3
#endif
static void fade(int from, int to)
{
    for (int l = from; l != to; l += to > from ? 1 : -1) { REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = l ? (1u << 14 | (uint32_t)l) : 0; for (int v = 0; v < LOGO_FADE; v++) swiWaitForVBlank(); }
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = to ? (1u << 14 | (uint32_t)to) : 0;
}
static uint16_t sub_back;

void logo_show(void)
{
    REG_DISPCNT_SUB &= ~(DISPLAY_BG0_ACTIVE | DISPLAY_BG1_ACTIVE | DISPLAY_BG2_ACTIVE | DISPLAY_BG3_ACTIVE);
    if (!HAVE_LOGO) return;
#if HAVE_LOGO
    a_save = malloc(0x20000);
    if (!a_save) return;
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 1u << 14 | 16;
    sub_back = BG_PALETTE_SUB[0]; BG_PALETTE_SUB[0] = 0x7FFF;
    a_cr = VRAM_A_CR; dispcnt = REG_DISPCNT;
    VRAM_A_CR = VRAM_ENABLE | 0;
    uint16_t *a = (uint16_t *)0x06800000;
    memcpy(a_save, a, 0x20000);
    memcpy(a, logo_bin, logo_bin_size < 256 * 192 * 2 ? logo_bin_size : 256 * 192 * 2);
    REG_DISPCNT = 0x00020000;
    logo_on = 1;
    fade(16, 0);
#endif
}

void logo_end(void)
{
    if (!logo_on) return;
    for (int i = 0; i < LOGO_HOLD; i++) swiWaitForVBlank();
    fade(0, 16);
    REG_DISPCNT = dispcnt;
    memcpy((void *)0x06800000, a_save, 0x20000);
    VRAM_A_CR = a_cr;
    free(a_save); a_save = NULL;
    BG_PALETTE_SUB[0] = sub_back;
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 0;
    logo_on = 0;
}

void logo_fatal(void)
{
    REG_MASTER_BRIGHT = REG_MASTER_BRIGHT_SUB = 0;
    if (logo_on) { REG_DISPCNT = dispcnt; VRAM_A_CR = a_cr; BG_PALETTE_SUB[0] = sub_back; logo_on = 0; }
    if ((REG_DISPCNT_SUB & 7) == 0) REG_DISPCNT_SUB |= DISPLAY_BG0_ACTIVE;
}

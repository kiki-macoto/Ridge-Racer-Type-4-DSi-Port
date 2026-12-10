#include <nds.h>
#include <stdio.h>
#include "rr.h"

volatile int panel_trees = 1;
extern volatile int subcut_k;
#ifdef FARCAP
extern volatile int32_t far_fix, far_cap;
#endif
#ifdef LITE
extern volatile int32_t m3_far;
#endif

static uint16_t *map;
static int e_A;
static PrintConsole *pcon;

void panel_init(PrintConsole *con)
{
    pcon = con;

    consoleSetCursor(con, 0, 23);
    consolePrintString("A");
    map = con->fontBgMap;
    e_A = map[23 * 32];
    consoleSetCursor(con, 0, 23);
    consolePrintString(" ");
    consoleSetWindow(con, 0, 0, 32, 18);
    consoleSetCursor(con, 0, 0);
}

static void put(int x, int y, const char *s)
{
    if (!map) return;
    for (; *s && x < 32; s++, x++) map[y * 32 + x] = (uint16_t)(e_A + (*s - 'A'));
}

void panel_line(int y, const char *t) { put(0, y, t); }
#if defined(MODEL_CHECK) || defined(ROT_CHECK) || defined(TRK_CHECK) || defined(NCHECK)
static int panel_keep18 = 1;
#else
static int panel_keep18 = 0;
#endif

static int32_t rd(volatile int32_t *p) { return *(volatile int32_t *)memUncached((void *)p); }
static void wr(volatile int32_t *p, int32_t v) { *(volatile int32_t *)memUncached((void *)p) = v; }

void panel_draw(void)
{
    char b[40];
    if (!panel_keep18) put(0, 18, "=== SETTINGS (tap) =============");
    snprintf(b, sizeof b, "[-]SUBCUT %d [+]", (int)rd((volatile int32_t *)&subcut_k)); put(0, 19, b);
    put(0, 20, "[-] 0..3   [+] ");
#ifdef FARCAP
    snprintf(b, sizeof b, "[-]FAR %3ld [+]", (long)rd(&far_fix)); put(16, 19, b);
    put(16, 20, "[-] track  [+] ");
#else
    put(16, 19, "                ");
#endif
#ifdef LITE
    snprintf(b, sizeof b, "[-]CAR %3ld [+]", (long)rd(&m3_far)); put(0, 21, b);
    put(0, 22, "[-] models [+] ");
#endif
    put(16, 21, panel_trees ? "[  TREES  ON  ]" : "[  TREES  OFF ]");
    put(16, 22, "[ tap: on/off ]");
    {   extern volatile uint32_t dbg_fps10;
#ifndef NO_PAD_SHOW

        extern volatile uint32_t pad_last;
        int st = (int)*(int16_t *)rr_ptr(0x800ABE58u);
        snprintf(b, sizeof b, "fps %2lu %04lX%5d", (unsigned long)(dbg_fps10 / 10), (unsigned long)(pad_last & 0xFFFF), st);
#else
        snprintf(b, sizeof b, "fps %2lu          ", (unsigned long)(dbg_fps10 / 10));
#endif
        put(0, 23, b); }
    {   extern volatile int32_t fade_on;
        put(16, 23, rd(&fade_on) ? "[  FADE  ON   ]" : "[  FADE  OFF  ]"); }
}

void panel_hud(int on, uint16_t *dummy)
{
    if (on) { if (pcon) pcon->fontBgMap = dummy; map = dummy; return; }
    videoSetModeSub(MODE_0_2D);
    PrintConsole *con = consoleInit(NULL, 0, BgType_Text4bpp, BgSize_T_256x256, 15, 0, false, true);
    panel_init(con);
    panel_draw();
}

#ifndef PANEL_ON
#define PANEL_ON 0
#endif
void panel_touch(void)
{
    if (!PANEL_ON) return;
    static int was, tick;
    extern volatile int hud_pref;
    int down = (keysCurrent() & KEY_TOUCH) != 0;
    int changed = 0;
    if (down && !was && hud_pref) { hud_pref = 0; was = 1; return; }
    if (down && !was) {
        touchPosition tp;
        touchRead(&tp);
        int row = tp.py / 8, half = tp.px >= 128, x = tp.px & 127;
        int dir = x < 48 ? -1 : x >= 80 ? 1 : 0;
        if (row < 18) { hud_pref = 1; was = 1; return; }
        if (row == 19 || row == 20) {
            if (!half && dir) {
                int v = (int)rd((volatile int32_t *)&subcut_k) + dir;
                wr((volatile int32_t *)&subcut_k, v < 0 ? 0 : v > 3 ? 3 : v); changed = 1;
            }
#ifdef FARCAP
            if (half && dir) {
                int v = (int)rd(&far_fix) + dir * 32;
                wr(&far_fix, v < 64 ? 64 : v > 448 ? 448 : v); changed = 1;
            }
#endif
        }
        else if (row == 21 || row == 22) {
#ifdef LITE
            if (!half && dir) {
                int v = (int)rd(&m3_far) + dir * 32;
                wr(&m3_far, v < 32 ? 32 : v > 448 ? 448 : v); changed = 1;
            }
#endif
            if (half) { panel_trees ^= 1; changed = 1; }
        }
        else if (row == 23 && half) {
            extern volatile int32_t fade_on;
            wr(&fade_on, !rd(&fade_on)); changed = 1;
        }
    }
    was = down;
    if (changed || ++tick >= 15) { tick = 0; panel_draw(); }
}

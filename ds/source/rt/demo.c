#include "rr.h"

#ifndef DEMO_N
#define DEMO_N 1
#endif
#ifndef DEMO_SOLO
#define DEMO_SOLO 0
#endif

void F_8003798C_orig(R3K *c);
void F_80032394(R3K *c);

void hle_RaceSetup(R3K *c)
{
    if (DEMO_SOLO && c->r[4] == 5) {
        rr_mw16(0x800AC384u, DEMO_N);
        for (int i = 0; i < 8; i++) rr_mw32(0x800FFA00u + 4u * (uint32_t)i, 0x80106F78u + 0x320u * (uint32_t)(i < DEMO_N ? i : 0));
        F_80032394(c);
        return;
    }
    F_8003798C_orig(c);
}

#ifndef DEMO_HIDE
#define DEMO_HIDE 1
#endif
#define DEMO_SWITCH 20
void F_8002DEB4_orig(R3K *c);
static int car_cur = -1, car_skip, demo_on, subj = -1, cand = -1, cand_n;
static uint32_t near_tz[8] = { ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u };
int car_near_tz(int32_t tz)
{
    if (car_cur < 0) return 0;
    if (tz > 0 && (uint32_t)tz < near_tz[car_cur]) near_tz[car_cur] = (uint32_t)tz;
    return car_skip;
}
void car_near_frame(void)
{
    if (!demo_on) { subj = -1; cand = -1; return; }
    int best = -1; uint32_t bz = ~0u;
    for (int i = 0; i < 8; i++) if (near_tz[i] < bz) { bz = near_tz[i]; best = i; }
    if (best >= 0) {
        if (subj < 0 || near_tz[subj] == ~0u) { subj = best; cand = -1; }
        else if (best != subj) { if (best == cand) { if (++cand_n >= DEMO_SWITCH) { subj = best; cand = -1; } } else { cand = best; cand_n = 1; } }
        else cand = -1;
    }
    for (int i = 0; i < 8; i++) near_tz[i] = ~0u;
    demo_on = 0;
}
void hle_CarDraw(R3K *c)
{
    if (!DEMO_HIDE || rr_mr16(0x800F4A4Au) != 2) { F_8002DEB4_orig(c); return; }
    uint32_t v = c->r[4] - 0x80106F78u;
    if (v >= 8u * 0x320u) { F_8002DEB4_orig(c); return; }
    demo_on = 1; car_cur = (int)(v / 0x320u); car_skip = car_cur != subj;
    uint32_t a = rr_mr32(0x1F800000u);
    F_8002DEB4_orig(c);
    if (car_skip) {
        uint32_t b = rr_mr32(0x1F800000u);
        for (uint32_t p = a; p < b && b - a < 0x10000u; ) {
            uint32_t h = rr_mr32(p), n = h >> 24;
            if (n > 31) break;
            rr_mw32(p, h & 0xFFFFFFu);
            p += 4 + 4 * n;
        }
    }
    car_cur = -1; car_skip = 0;
}

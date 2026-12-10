#include "rr.h"

void F_80070600_orig(R3K *c);

void hle_Mirror(R3K *c)
{
#ifdef RR_MIRROR
    F_80070600_orig(c);
#else
    if ((int32_t)c->r[4] >= 361) MW32(0x8010E5A8u, 1);
#endif
}

#include <nds.h>

void gw7_set(uint32_t addr);
int gw7_pending(void);
void gw7_run(void);

static volatile bool exit_loop = false;

static void power_button_callback(void)
{
    exit_loop = true;
}

static void vblank_handler(void)
{
    inputGetAndSend();
}

static void ipc_sync_handler(void) { }

static void xa_start_handler(void *addr, void *user)
{
    (void)user;
    volatile uint32_t *c = addr;
    SCHANNEL_CR(0) = 0; SCHANNEL_CR(1) = 0;
    for (int ch = 0; ch < 2; ch++) {
        SCHANNEL_SOURCE(ch) = c[ch];
        SCHANNEL_REPEAT_POINT(ch) = 0;
        SCHANNEL_LENGTH(ch) = c[2];
        SCHANNEL_TIMER(ch) = (uint16_t)c[3];
    }
    uint32_t cr = SCHANNEL_ENABLE | SOUND_REPEAT | SOUND_FORMAT_8BIT | SOUND_VOL(c[4]);
    SCHANNEL_CR(0) = cr | SOUND_PAN(0);
    SCHANNEL_CR(1) = cr | SOUND_PAN(127);
    c[5] = SCHANNEL_CR(0) | 0x7A;
}

static void spu_handler(void *addr, void *user)
{
    (void)user;
    volatile uint32_t *b = addr;
    uint32_t st = b[0], up = b[1];
    for (int ch = 2; ch < 16; ch++) {
        volatile uint32_t *e = b + 2 + ch * 4;
        if (st >> ch & 1) {
            SCHANNEL_CR(ch) = 0;
            SCHANNEL_SOURCE(ch) = e[0];
            SCHANNEL_TIMER(ch) = (uint16_t)e[1];
            SCHANNEL_REPEAT_POINT(ch) = (uint16_t)(e[1] >> 16);
            SCHANNEL_LENGTH(ch) = e[2];
            SCHANNEL_CR(ch) = e[3];
            b[72]++; b[73] = SCHANNEL_CR(ch);
        } else if (up >> ch & 1) {
            if (!e[3]) { SCHANNEL_CR(ch) = 0; continue; }
            SCHANNEL_TIMER(ch) = (uint16_t)e[1];
            if (SCHANNEL_CR(ch) & SCHANNEL_ENABLE) SCHANNEL_CR(ch) = e[3];
        }
    }
}
static void xa_stop_handler(u32 value, void *user)
{
    (void)user;
    if (value & 0x100) {
        for (int ch = 0; ch < 2; ch++)
            if (SCHANNEL_CR(ch) & SCHANNEL_ENABLE) SCHANNEL_CR(ch) = (SCHANNEL_CR(ch) & ~0x7Fu) | (value & 0x7F);
        return;
    }
    SCHANNEL_CR(0) = 0; SCHANNEL_CR(1) = 0;
}

int main(void)
{

    if (isDSiMode()) {
        volatile uint8_t *slot = (volatile uint8_t *)0x04004044;
        for (int i = 0; i < 8; i++) slot[i] = (uint8_t)(0x80 | i << 2 | 0);
        volatile uint8_t *slotc = (volatile uint8_t *)0x0400404C;
        for (int i = 0; i < 8; i++) slotc[i] = (uint8_t)(0x80 | i << 2 | 0);
        *(volatile uint32_t *)0x04004060 &= ~0xFFFF00u;

        *(volatile uint16_t *)0x04004004 |= 0x80;
    }
    readUserSettings();
    ledBlink(LED_ALWAYS_ON);
    touchInit();

    irqInit();
    irqSet(IRQ_VBLANK, vblank_handler);
    fifoInit();
    installSystemFIFO();
    setPowerButtonCB(power_button_callback);
    initClockIRQTimer(3);
    enableSound();
    fifoSetAddressHandler(FIFO_USER_02, xa_start_handler, 0);
    fifoSetValue32Handler(FIFO_USER_02, xa_stop_handler, 0);
    fifoSetAddressHandler(FIFO_USER_03, spu_handler, 0);
    irqSet(IRQ_IPC_SYNC, ipc_sync_handler);
    REG_IPC_SYNC = IPC_SYNC_IRQ_ENABLE;
    irqEnable(IRQ_VBLANK | IRQ_IPC_SYNC);

    while (!exit_loop) {

        if (fifoCheckValue32(FIFO_USER_01)) {
            gw7_set(fifoGetValue32(FIFO_USER_01));
            fifoSendValue32(FIFO_USER_01, 0x7A7A);
        }
        if (gw7_pending()) gw7_run();
        else swiIntrWait(0, IRQ_VBLANK | IRQ_IPC_SYNC);
    }
    return 0;
}

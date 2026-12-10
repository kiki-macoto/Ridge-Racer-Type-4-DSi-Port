#include <stdio.h>
#include <string.h>
#include "rr.h"
#include "cd.h"

enum { CdlNop = 1, CdlSetloc = 2, CdlPlay = 3, CdlReadN = 6, CdlStandby = 7, CdlStop = 8, CdlPause = 9,
       CdlInit = 10, CdlMute = 11, CdlDemute = 12, CdlSetfilter = 13, CdlSetmode = 14, CdlGetparam = 15,
       CdlGetlocL = 16, CdlGetlocP = 17, CdlGetTN = 19, CdlGetTD = 20, CdlSeekL = 21, CdlSeekP = 22,
       CdlReadS = 27 };
enum { CdlComplete = 2, CdlDataReady = 1, CdlNoIntr = 0 };
#define STAT_STANDBY 0x02
#define STAT_READ    0x20

static uint32_t loc;
static uint8_t mode, last_com, status = STAT_STANDBY, debug;
static int reading;
static uint32_t cb_sync, cb_ready, cb_data;
static uint8_t sector[2340];
static uint32_t sector_at;

volatile uint32_t cd_sectors_read;
volatile uint32_t cd_form2_reads;
volatile uint32_t cd_commands;
static FILE *bin_file;
static const cd_file *bin_info;

static uint32_t bcd(uint32_t v) { return ((v / 10) << 4) | (v % 10); }
static uint32_t unbcd(uint32_t v) { return (v >> 4) * 10 + (v & 15); }

static uint32_t loc_to_lba(uint32_t p)
{
    return (unbcd(MR8(p)) * 60 + unbcd(MR8(p + 1))) * 75 + unbcd(MR8(p + 2)) - 150;
}
static void lba_to_loc(uint32_t lba, uint32_t p)
{
    lba += 150;
    MW8(p, bcd(lba / 4500)); MW8(p + 1, bcd(lba / 75 % 60)); MW8(p + 2, bcd(lba % 75)); MW8(p + 3, 0);
}

static const cd_file *file_at(uint32_t lba)
{
    for (int i = 0; i < cd_file_count; i++) {
        const cd_file *f = &cd_files[i];
        if (lba >= f->lba && lba < f->lba + (f->size + 2047) / 2048) return f;
    }
    return 0;
}

uint32_t cd_form2_rel(uint32_t p)
{
    uint32_t lba = loc_to_lba(p);
    const cd_file *f = file_at(lba);
    return f && f->form2 ? lba - f->lba : ~0u;
}

static void read_sector(uint32_t lba, uint8_t *dst)
{
    const cd_file *f = file_at(lba);
    memset(dst, 0, 2048);
    if (!f) return;
    if (f->form2) { static int warned; cd_form2_reads++; if (!warned++) printf("cd: XA/STR read (%s) skipped\n", f->name); return; }
    if (!strcmp(f->name, "R4.BIN")) {
        if (!bin_file) {
            bin_file = fopen("nitro:/R4.BIN", "rb");
            if (!bin_file) rr_fatal("nitro:/R4.BIN missing");
            bin_info = f;
        }
        fseek(bin_file, (long)(lba - f->lba) * 2048, SEEK_SET);
        if (fread(dst, 1, 2048, bin_file) == 2048) cd_sectors_read++;
        return;
    }
    static int warned2; if (!warned2++) printf("cd: read of %s not served\n", f->name);
}

static void result_status(uint32_t res)
{
    if (res) MW8(res, status);
}

static uint32_t last_ra;
#ifdef CD_LOG
volatile uint32_t cd_log[4 + 64 * 4] = { 0x474F4C44u, 0x31415843u };
static void cd_log_add(uint32_t com, uint32_t param)
{
    uint32_t i = cd_log[2]++ & 63, p0 = param ? MR8(param) | MR8(param + 1) << 8 | MR8(param + 2) << 16 | MR8(param + 3) << 24 : 0;
    cd_log[4 + i * 4] = com | (uint32_t)mode << 8 | (uint32_t)reading << 16;
    cd_log[5 + i * 4] = p0; cd_log[6 + i * 4] = last_ra; extern uint32_t hw_frames(void); cd_log[7 + i * 4] = hw_frames();
}
static void cd_log_last(uint32_t v) { cd_log[5 + ((cd_log[2] - 1) & 63) * 4] = v; }
#else
#define cd_log_add(c, p)
#define cd_log_last(v)
#endif

void xa_start(uint32_t rel, int file, int ch), xa_stop(void);
int xa_active(void);
uint64_t xa_elapsed(void);
static uint8_t filt_file, filt_ch;
static uint32_t xa_lba0, xa_dnext;
int xa_data(uint32_t rel, uint8_t *dst);
static uint32_t cur_loc(void)
{
    if (reading != 2 || !xa_active()) return loc;
    return xa_lba0 + (uint32_t)(xa_elapsed() * ((mode & 0x80) ? 150 : 75) / 33513982u);
}

static uint8_t rb[8]; static int rb_n = 1;
static uint32_t control(uint32_t com, uint32_t param, uint32_t res)
{
    cd_log_add(com, param);
    last_com = (uint8_t)com;
    cd_commands++;
    switch (com) {
    case CdlSetloc: if (param) loc = loc_to_lba(param); break;
    case CdlSetmode: if (param) mode = (uint8_t)MR8(param); break;
    case CdlSetfilter: if (param) { filt_file = (uint8_t)MR8(param); filt_ch = (uint8_t)MR8(param + 1); } break;
    case CdlSeekL: case CdlSeekP: case CdlPlay:
        if (param) loc = loc_to_lba(param);
        if (reading == 2) { xa_stop(); reading = 0; status = STAT_STANDBY; }
        break;
    case CdlReadN: case CdlReadS: {
        if (param) loc = loc_to_lba(param);
        const cd_file *f = file_at(loc);
        cd_log_last(cb_ready);
        if (f && f->form2) { extern uint32_t cd_str_rel; cd_str_rel = loc - f->lba; }
        if ((mode & 0x40) && f && f->form2) { xa_lba0 = xa_dnext = loc; reading = 2; xa_start(loc - f->lba, filt_file, filt_ch); }
        else { if (reading == 2) xa_stop(); reading = 1; }
        status = STAT_STANDBY | STAT_READ;
        break;
    }
    case CdlPause: case CdlStop: case CdlStandby: case CdlInit:
        if (reading == 2) { loc = cur_loc(); xa_stop(); }
        reading = 0; status = STAT_STANDBY;
        break;
    case CdlGetlocL: {
        uint32_t a = cur_loc() + 150;
        rb[0] = bcd(a / 4500); rb[1] = bcd(a / 75 % 60); rb[2] = bcd(a % 75); rb[3] = 2; rb[4] = 0; rb_n = 8;
        goto out;
    }
    case CdlGetlocP: {
        uint32_t l = cur_loc(), a = l + 150;
        rb[0] = 1; rb[1] = 1; rb[2] = bcd(l / 4500); rb[3] = bcd(l / 75 % 60); rb[4] = bcd(l % 75);
        rb[5] = bcd(a / 4500); rb[6] = bcd(a / 75 % 60); rb[7] = bcd(a % 75); rb_n = 8;
        goto out;
    }
    case CdlGetTN: rb[0] = status; rb[1] = 1; rb[2] = 1; rb_n = 3; goto out;
    case CdlGetTD: rb[0] = status; rb[1] = 0; rb[2] = 2; rb_n = 3; goto out;
    case CdlNop: case CdlMute: case CdlDemute: case CdlGetparam:
        break;
    default:
        printf("cd: command %lu\n", com);
    }
    rb[0] = status; rb_n = 1;
out:
    if (res) for (int i = 0; i < rb_n; i++) MW8(res + i, rb[i]);
    return 1;
}

#define CD_RESULT 0x8000E000u
volatile uint32_t cd_data_given;
void cd_irq(R3K *c)
{
    if (reading != 2 || !cb_ready || !xa_active()) return;
    const cd_file *f = file_at(xa_lba0);
    if (!f) return;
    uint32_t now = cur_loc();
    for (int budget = 16; xa_dnext < now && budget; budget--) {
        uint32_t l = xa_dnext++;
        if (!xa_data(l - f->lba, sector)) continue;
        memset(sector + 64, 0, sizeof sector - 64);
        sector_at = 0;
        MW8(CD_RESULT, status);
        c->r[4] = CdlDataReady; c->r[5] = CD_RESULT; c->r[29] = 0x8000F000u; c->r[31] = 0;
        cd_data_given++;
#ifdef CD_LOG
        cd_log[3]++;
#endif
        rr_call(c, cb_ready);
        break;
    }
}

void hle_CdInit(R3K *c) { if (reading == 2) xa_stop(); reading = 0; status = STAT_STANDBY; c->r[2] = 1; }
void hle_CdStatus(R3K *c) { c->r[2] = status; }
void hle_CdMode(R3K *c) { c->r[2] = mode; }
void hle_CdLastCom(R3K *c) { c->r[2] = last_com; }
void hle_CdReset(R3K *c) { reading = 0; c->r[2] = 1; }
void hle_CdFlush(R3K *c) { (void)c; }
void hle_CdSetDebug(R3K *c) { uint32_t o = debug; debug = (uint8_t)c->r[4]; c->r[2] = o; }
void hle_CdMix(R3K *c) { c->r[2] = 1; }
void hle_CdSyncCallback(R3K *c) { uint32_t o = cb_sync; cb_sync = c->r[4]; c->r[2] = o; cd_log_add(102, 0); cd_log_last(c->r[4]); }
void hle_CdReadyCallback(R3K *c) { uint32_t o = cb_ready; cb_ready = c->r[4]; c->r[2] = o; cd_log_add(100, 0); cd_log_last(c->r[4]); }
void hle_CdDataCallback(R3K *c) { uint32_t o = cb_data; cb_data = c->r[4]; c->r[2] = o; cd_log_add(101, 0); cd_log_last(c->r[4]); }

void hle_CdControl(R3K *c) { last_ra = c->r[31]; c->r[2] = control(c->r[4], c->r[5], c->r[6]); }
void hle_CdControlB(R3K *c) { last_ra = c->r[31] | 1; c->r[2] = control(c->r[4], c->r[5], c->r[6]); }
void hle_CdControlF(R3K *c) { last_ra = c->r[31] | 2; c->r[2] = control(c->r[4], c->r[5], 0); }

void hle_CdSync(R3K *c) { uint32_t r = c->r[5]; if (r) for (int i = 0; i < rb_n; i++) MW8(r + i, i ? rb[i] : status); c->r[2] = CdlComplete; }

void hle_CdReady(R3K *c)
{
#ifdef CD_LOG
    cd_log[3]++;
#endif
    result_status(c->r[5]);
    if (reading != 1) { c->r[2] = CdlNoIntr; return; }
    read_sector(loc++, sector);
    sector_at = 0;
    c->r[2] = CdlDataReady;
}

void hle_CdGetSector(R3K *c)
{
    uint32_t dst = c->r[4], n = c->r[5] * 4;
    for (uint32_t i = 0; i < n && sector_at < sizeof sector; i++) MW8(dst + i, sector[sector_at++]);
    c->r[2] = 1;
}

void hle_CdSearchFile(R3K *c)
{
    uint32_t fp = c->r[4], np = c->r[5];
    char name[32]; int n = 0;
    for (uint32_t ch; n < 31 && (ch = MR8(np++)) != 0;) {
        if (ch == '\\' || ch == '/') { n = 0; continue; }
        if (ch == ';') break;
        name[n++] = (char)ch;
    }
    name[n] = 0;
    for (int i = 0; i < cd_file_count; i++) {
        if (strcasecmp(cd_files[i].name, name)) continue;
        lba_to_loc(cd_files[i].lba, fp);
        MW32(fp + 4, cd_files[i].size);
        for (int k = 0; k < 16; k++) MW8(fp + 8 + k, k < n ? (uint32_t)name[k] : 0);
        c->r[2] = fp;
        return;
    }
    printf("cd: %s not found\n", name);
    c->r[2] = 0;
}

void hle_CdRead(R3K *c)
{
    uint32_t n = c->r[4], dst = c->r[5];
    mode = (uint8_t)c->r[6];
    if (mode & 0x20) rr_fatal("CdRead with 2340-byte sectors");
    uint8_t *p = rr_ptr(dst);
    if (!p) rr_fatal("CdRead to %08lX", dst);
    for (uint32_t i = 0; i < n; i++) read_sector(loc++, p + i * 2048);
    c->r[2] = 1;
}

void hle_CdReadSync(R3K *c) { result_status(c->r[5]); c->r[2] = 0; }

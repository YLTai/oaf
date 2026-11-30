/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "types.h"
#include "arm11/rts_probe.h"
#include "arm11/drivers/lgy11.h"
#include "arm11/fmt.h"
#include "arm11/console.h"
#include "fs.h"
#include "rts_probe_protocol.h"

#define PROBE_DATA "sdmc:/3ds/open_agb_firm/rts_probe.bin"
#define PROBE_LOG  "sdmc:/3ds/open_agb_firm/rts_probe.log"
static u8 snapshot[RTS_PROBE_SIZE] ALIGN(32);
static char logBuf[384] ALIGN(32);

bool rtsProbeIsRom(const void *rom, u32 size)
{
    const u8 *p = rom;
    return size >= RTS_PROBE_SIG_OFFSET + 16 &&
           !memcmp(p + 0xac, "RTS1", 4) &&
           !memcmp(p + RTS_PROBE_SIG_OFFSET, RTS_PROBE_SIGNATURE, 16);
}

static unsigned readBus(void *p) { return ((Lgy11 *)p)->padcnt; }
static void writeBus(void *p, unsigned value) { ((Lgy11 *)p)->pad_val = (u16)value; }

/* Diagnostic files only. Exact transfer lengths and close/sync status matter. */
static Result writeExact(const char *path, const void *data, u32 len)
{
    FHandle f;
    u32 count = 0;
    Result res = fOpen(&f, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (res != RES_OK) return res;
    res = fWrite(f, data, len, &count);
    if (res == RES_OK && count != len) res = RES_DISK_FULL;
    if (res == RES_OK) res = fSync(f);
    Result closeRes = fClose(f);
    return res == RES_OK ? closeRes : res;
}

static Result readExact(const char *path, void *data, u32 len)
{
    FHandle f;
    u32 count = 0;
    Result res = fOpen(&f, path, FA_OPEN_EXISTING | FA_READ);
    if (res != RES_OK) return res;
    if (fSize(f) != len) res = RES_OUT_OF_RANGE;
    else {
        res = fRead(f, data, len, &count);
        if (res == RES_OK && count != len) res = RES_OUT_OF_RANGE;
    }
    Result closeRes = fClose(f);
    return res == RES_OK ? closeRes : res;
}

static unsigned firstMismatch(void)
{
    unsigned i = 0;
    while (i < RTS_PROBE_SIZE && snapshot[i] == rtsPattern(i)) ++i;
    return i;
}

/* Before legacy mode, replace any stale diagnostic result. */
bool rtsProbeMarkStarted(void)
{
    static const char started[] = "OAF RTS probe v1\nstatus=RUNNING\n";
    return writeExact(PROBE_LOG, started, sizeof started - 1) == RES_OK;
}

/* Called only once, after switching to the dedicated GBA test ROM.
 * Do not call the normal key-remapping routine while this owns PAD_SEL. */
void rtsProbeRun(void)
{
    Lgy11 *regs = getLgy11Regs();
    const u16 oldSel = regs->pad_sel, oldVal = regs->pad_val;
    RtsProbeBus b = {regs, readBus, writeBus, RTS_TOTAL_POLLS, 0, 0, RTS_FAIL};
    const char *stage = "READY";
    const char *status = "FAIL";
    unsigned rx = 0, tx = 0, mismatch = RTS_PROBE_SIZE;
    Result io = RES_OK;

    regs->pad_val = RTS_IDLE;
    regs->pad_sel = RTS_MASK;
    if (!rtsWait(&b, RTS_MASK, RTS_READY, RTS_START_POLLS)) goto finish;
    writeBus(regs, RTS_START);
    stage = "CAPTURE";
    if (!rtsReceive(&b, snapshot, RTS_PROBE_SIZE)) { rx = b.transferred; goto finish; }
    rx = b.transferred;
    stage = "TURN";
    if (!rtsWait(&b, RTS_MASK, RTS_TURN, RTS_WAIT_POLLS)) goto finish;
    stage = "CAPTURE_VERIFY";
    mismatch = firstMismatch();
    if (mismatch != RTS_PROBE_SIZE) goto finish;

    stage = "SD_WRITE";
    io = writeExact(PROBE_DATA, snapshot, sizeof snapshot);
    if (io != RES_OK) goto finish;
    memset(snapshot, 0, sizeof snapshot);
    stage = "SD_READ";
    io = readExact(PROBE_DATA, snapshot, sizeof snapshot);
    if (io != RES_OK) goto finish;
    stage = "SD_VERIFY";
    mismatch = firstMismatch();
    if (mismatch != RTS_PROBE_SIZE) goto finish;

    stage = "RESTORE";
    if (!rtsSend(&b, snapshot, RTS_PROBE_SIZE)) { tx = b.transferred; goto finish; }
    tx = b.transferred;
    writeBus(regs, RTS_COMMIT); /* Release the last ACK before DONE. */
    stage = "ARM7_VERIFY";
    if (!rtsWait(&b, RTS_MASK, RTS_DONE, RTS_WAIT_POLLS)) goto finish;
    stage = "COMPLETE";
    status = "PASS";

finish:
    if (strcmp(status, "PASS") != 0) {
        writeBus(regs, RTS_ABORT);
        /* Brief, bounded opportunity for the peer to see ABORT. Preserve diagnostic state. */
        RtsProbeBus cleanup = b;
        cleanup.remaining = 400000u;
        (void)rtsWait(&cleanup, RTS_MASK, RTS_FAIL, cleanup.remaining);
    }
    /* Always return keypad ownership. No IRQ state is changed here. */
    regs->pad_sel = 0;
    regs->pad_val = oldVal;
    regs->pad_sel = oldSel;
    ee_snprintf(logBuf, sizeof logBuf,
        "OAF RTS probe v1\nstatus=%s\nstage=%s\nrx=%u/%u\ntx=%u/%u\nlast=0x%03x\n"
        "mismatch=%u (4096 means none)\nfs_result=%u\npolls_used=%u\n",
        status, stage, rx, RTS_PROBE_SIZE, tx, RTS_PROBE_SIZE, b.last,
        mismatch, (unsigned)io, RTS_TOTAL_POLLS - b.remaining);
    // Do not rely on the GBA backdrop or the GPU to show the test result.
    consoleClear();
    ee_puts(logBuf);
    const Result logResult = writeExact(PROBE_LOG, logBuf, strlen(logBuf));
    ee_printf("Log write: %s (%u)\n", logResult == RES_OK ? "OK" : "FAIL", (unsigned)logResult);
}

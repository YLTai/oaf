/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rts_probe_protocol.h"
#define REG16(a) (*(volatile unsigned short *)(a))
#define KEYINPUT REG16(0x04000130u)
#define KEYCNT   REG16(0x04000132u)
#define DISPCNT  REG16(0x04000000u)
#define IME      REG16(0x04000208u)
#define COLOR    REG16(0x05000000u)
#define EWRAM    ((volatile unsigned char *)0x02000000u)

static unsigned readBus(void *unused) { (void)unused; return KEYINPUT; }
static void writeBus(void *unused, unsigned value) { (void)unused; KEYCNT = value; }

/* Only this controlled ROM is modified. No BIOS calls or commercial game hooks. */
void gbaProbeMain(void)
{
    RtsProbeBus b = {0, readBus, writeBus, RTS_TOTAL_POLLS, 0, 0, RTS_ABORT};
    IME = 0;
    DISPCNT = 0; /* backdrop only */
    COLOR = 0x7c00; /* blue: waiting */
    for (unsigned i = 0; i < RTS_PROBE_SIZE; ++i) EWRAM[i] = rtsPattern(i);
    KEYCNT = RTS_READY;
    if (!rtsWait(&b, RTS_MASK, RTS_START, RTS_START_POLLS)) goto failed;
    COLOR = 0x03ff; /* yellow: export */
    if (!rtsSend(&b, EWRAM, RTS_PROBE_SIZE)) goto failed;
    for (unsigned i = 0; i < RTS_PROBE_SIZE; ++i) EWRAM[i] = (unsigned char)~rtsPattern(i);
    KEYCNT = RTS_TURN;
    COLOR = 0x7fe0; /* cyan: wait for restore */
    if (!rtsReceive(&b, EWRAM, RTS_PROBE_SIZE)) goto failed;
    if (!rtsWait(&b, RTS_MASK, RTS_COMMIT, RTS_WAIT_POLLS)) goto failed;
    for (unsigned i = 0; i < RTS_PROBE_SIZE; ++i)
        if (EWRAM[i] != rtsPattern(i)) goto failed;
    COLOR = 0x03e0; /* green: restored bytes match */
    KEYCNT = RTS_DONE;
    /* Hold result for ARM11 until power-off. */
    for (;;) __asm__ volatile ("nop");
failed:
    COLOR = 0x001f; /* red: timeout or corrupt data */
    KEYCNT = RTS_FAIL;
    for (;;) __asm__ volatile ("nop");
}

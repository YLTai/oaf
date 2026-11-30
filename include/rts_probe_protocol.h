/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OAF_RTS_PROBE_PROTOCOL_H
#define OAF_RTS_PROBE_PROTOCOL_H

/* Experimental ten-bit stop-and-wait transport. Both buses carry raw values:
 * GBA KEYCNT -> LGY_PAD_CNT; LGY_HIDEMU_PAD -> GBA KEYINPUT (active low).
 * Bit 9 distinguishes data from control; bit 8 alternates on every byte.
 * No keypad interrupt-enable bits are ever sent. */
#define RTS_PROBE_SIZE 4096u
#define RTS_PROBE_SIGNATURE "OAFRTS-PROBE-V1!"
#define RTS_PROBE_SIG_OFFSET 0xc0u
#define RTS_MASK 0x3ffu
#define RTS_IDLE 0x3ffu
#define RTS_READY 0x2aau
#define RTS_START 0x355u
#define RTS_TURN 0x2ccu
#define RTS_DONE 0x2eeu
#define RTS_FAIL 0x2f0u
#define RTS_COMMIT 0x2ddu
#define RTS_ABORT 0x2f1u
#define RTS_ACK(phase) (0x2a5u | (phase))
#define RTS_PHASE(i) (((i) & 1u) ? 0u : 0x100u)
/* Poll budgets are intentionally not described as elapsed seconds. */
#define RTS_WAIT_POLLS 4000000u
#define RTS_START_POLLS 20000000u
#define RTS_TOTAL_POLLS 60000000u

typedef struct {
    void *context;
    unsigned (*read)(void *);
    void (*write)(void *, unsigned);
    unsigned remaining;
    unsigned last;
    unsigned transferred;
    unsigned peer_fail; /* peer's terminal error token */
} RtsProbeBus;

static inline unsigned rtsPattern(unsigned i)
{
    unsigned x = i * 0x9e3779b1u + 0xa5c39e17u;
    x ^= x >> 16;
    return (x ^ (x >> 8)) & 255u;
}

static inline int rtsWait(RtsProbeBus *b, unsigned mask, unsigned wanted, unsigned limit)
{
    while (limit && b->remaining) {
        --limit;
        --b->remaining;
        b->last = b->read(b->context) & RTS_MASK;
        if ((b->last & mask) == wanted) return 1;
        if (b->last == b->peer_fail) return 0;
    }
    return 0;
}

static inline int rtsSend(RtsProbeBus *b, const volatile unsigned char *src, unsigned len)
{
    b->transferred = 0;
    for (unsigned i = 0; i < len; ++i) {
        const unsigned phase = RTS_PHASE(i);
        b->write(b->context, phase | src[i]);
        if (!rtsWait(b, RTS_MASK, RTS_ACK(phase), RTS_WAIT_POLLS)) return 0;
        ++b->transferred;
    }
    return 1;
}

static inline int rtsReceive(RtsProbeBus *b, volatile unsigned char *dst, unsigned len)
{
    b->transferred = 0;
    for (unsigned i = 0; i < len; ++i) {
        const unsigned phase = RTS_PHASE(i);
        if (!rtsWait(b, 0x300u, phase, i ? RTS_WAIT_POLLS : RTS_START_POLLS)) return 0;
        dst[i] = (unsigned char)b->last;
        b->write(b->context, RTS_ACK(phase));
        ++b->transferred;
    }
    return 1;
}
#endif

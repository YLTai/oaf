/* SPDX-License-Identifier: GPL-3.0-or-later */
/* PC-only protocol test: models the two 10-bit registers, not 3DS hardware. */
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sched.h>
#include "rts_probe_protocol.h"

typedef struct {
    atomic_uint host, gba;
    int corrupt;
    unsigned dataWrites;
    int gbaPassed;
} Pair;
static unsigned hostRead(void *p) {
    sched_yield(); return atomic_load(&((Pair *)p)->gba);
}
static unsigned gbaRead(void *p) {
    sched_yield(); return atomic_load(&((Pair *)p)->host);
}
static void hostWrite(void *p, unsigned v) {
    atomic_store(&((Pair *)p)->host, v);
}
static void gbaWrite(void *p, unsigned v) {
    Pair *pair = p;
    if (!(v & 0x200u) && pair->corrupt && pair->dataWrites++ == 123u) v ^= 1;
    atomic_store(&pair->gba, v);
}
static void *gbaThread(void *p) {
    Pair *pair = p;
    unsigned char data[RTS_PROBE_SIZE];
    RtsProbeBus b = {p, gbaRead, gbaWrite, RTS_TOTAL_POLLS, 0, 0, RTS_ABORT};
    for (unsigned i = 0; i < sizeof data; ++i) data[i] = rtsPattern(i);
    gbaWrite(p, RTS_READY);
    if (!rtsWait(&b, RTS_MASK, RTS_START, RTS_START_POLLS)) goto fail;
    if (!rtsSend(&b, data, sizeof data)) goto fail;
    for (unsigned i = 0; i < sizeof data; ++i) data[i] = (unsigned char)~rtsPattern(i);
    gbaWrite(p, RTS_TURN);
    if (!rtsReceive(&b, data, sizeof data)) goto fail;
    if (!rtsWait(&b, RTS_MASK, RTS_COMMIT, RTS_WAIT_POLLS)) goto fail;
    for (unsigned i = 0; i < sizeof data; ++i) if (data[i] != rtsPattern(i)) goto fail;
    pair->gbaPassed = 1;
    gbaWrite(p, RTS_DONE);
    return NULL;
fail:
    gbaWrite(p, RTS_FAIL);
    return NULL;
}
static void roundtrip(int corrupt) {
    Pair pair = {.host = ATOMIC_VAR_INIT(RTS_IDLE), .gba = ATOMIC_VAR_INIT(0), .corrupt = corrupt};
    pthread_t thread;
    RtsProbeBus b = {&pair, hostRead, hostWrite, RTS_TOTAL_POLLS, 0, 0, RTS_FAIL};
    unsigned char data[RTS_PROBE_SIZE];
    assert(pthread_create(&thread, NULL, gbaThread, &pair) == 0);
    assert(rtsWait(&b, RTS_MASK, RTS_READY, RTS_START_POLLS));
    hostWrite(&pair, RTS_START);
    assert(rtsReceive(&b, data, sizeof data));
    assert(rtsWait(&b, RTS_MASK, RTS_TURN, RTS_WAIT_POLLS));
    unsigned i = 0;
    while (i < sizeof data && data[i] == rtsPattern(i)) ++i;
    if (corrupt) {
        assert(i == 123);
        hostWrite(&pair, RTS_ABORT);
        assert(rtsWait(&b, RTS_MASK, RTS_FAIL, RTS_WAIT_POLLS));
    } else {
        assert(i == sizeof data);
        FILE *file = tmpfile(); assert(file);
        assert(fwrite(data, 1, sizeof data, file) == sizeof data);
        assert(fflush(file) == 0);
        memset(data, 0, sizeof data);
        rewind(file);
        assert(fread(data, 1, sizeof data, file) == sizeof data);
        assert(fclose(file) == 0);
        for (i = 0; i < sizeof data; ++i) assert(data[i] == rtsPattern(i));
        assert(rtsSend(&b, data, sizeof data));
        hostWrite(&pair, RTS_COMMIT);
        assert(rtsWait(&b, RTS_MASK, RTS_DONE, RTS_WAIT_POLLS));
    }
    assert(pthread_join(thread, NULL) == 0);
    assert(pair.gbaPassed == !corrupt);
}
static unsigned constantRead(void *p) { return *(unsigned *)p; }
static void noWrite(void *p, unsigned v) { (void)p; (void)v; }
int main(void) {
    unsigned raw = RTS_IDLE;
    RtsProbeBus b = {&raw, constantRead, noWrite, 7, 0, 0, RTS_FAIL};
    assert(!rtsWait(&b, RTS_MASK, RTS_READY, 100));
    assert(b.remaining == 0 && b.last == RTS_IDLE);
    b.remaining = 7; raw = RTS_FAIL;
    assert(!rtsWait(&b, RTS_MASK, RTS_READY, 100) && b.remaining == 6);
    b.remaining = 7; raw = 0x1a9;
    assert(rtsWait(&b, 0x300, 0x100, 100) && b.last == 0x1a9);
    puts("PASS: total timeout, peer failure, phase mask");
    for (int i = 0; i < 10; ++i) roundtrip(0);
    puts("PASS: 10 x 4096-byte capture/disk/readback/restore simulation");
    roundtrip(1);
    puts("PASS: single-byte corruption detected at offset 123; abort propagated");
    return 0;
}

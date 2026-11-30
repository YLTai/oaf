/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "rts_demo_protocol.h"

#define BLOCKS DEMO_BLOCKS
typedef struct {
    atomic_uint host, peer;
    unsigned char mem[DEMO_SIZE];
    int corrupt;
    unsigned writes;
} Pair;
static unsigned hread(void *p) { sched_yield(); return atomic_load(&((Pair *)p)->peer); }
static unsigned preadBus(void *p) { sched_yield(); return atomic_load(&((Pair *)p)->host); }
static void hwrite(void *p,unsigned v) { atomic_store(&((Pair *)p)->host,v); }
static void pwriteBus(void *p,unsigned v) {
    Pair *q=p;
    if(q->corrupt && !(v&0x200u) && q->writes++==123u) v^=1u;
    atomic_store(&q->peer,v);
}
static void *peer(void *p) {
    Pair *q=p;
    RtsProbeBus b={p,preadBus,pwriteBus,RTS_TOTAL_POLLS,0,0,RTS_ABORT};
    pwriteBus(p,RTS_READY);
    for(unsigned round=0;round<3;++round) {
        unsigned cmd;
        do { cmd=preadBus(p); } while(cmd!=DEMO_SAVE && cmd!=DEMO_LOAD && cmd!=DEMO_STEP);
        if(cmd==DEMO_SAVE) {
            for(unsigned i=0;i<BLOCKS;++i) {
                demoBudget(&b);
                if(!demoSendBlock(&b,q->mem+i*DEMO_BLOCK)) goto fail;
                pwriteBus(p,RTS_TURN);
                if(!rtsWait(&b,RTS_MASK,RTS_COMMIT,RTS_START_POLLS)) goto fail;
            }
        } else if(cmd==DEMO_LOAD) {
            for(unsigned i=0;i<BLOCKS;++i) {
                demoBudget(&b);
                if(!demoReceiveBlock(&b,q->mem+i*DEMO_BLOCK)) goto fail;
                if(i+1u<BLOCKS) pwriteBus(p,RTS_TURN);
            }
        } else {
            unsigned char packet[8]; unsigned n=demoGet32(q->mem)+1u;
            demoPut32(q->mem,n); demoPut32(packet,n); demoPut32(packet+4,demoCrc(packet,4));
            demoBudget(&b);
            if(!rtsSend(&b,packet,8)) goto fail;
        }
        pwriteBus(p,RTS_DONE); demoBudget(&b);
        if(!rtsWait(&b,RTS_MASK,RTS_IDLE,RTS_START_POLLS)) goto fail;
        pwriteBus(p,RTS_READY);
    }
    return NULL;
fail:
    pwriteBus(p,RTS_FAIL); return NULL;
}
static void begin(RtsProbeBus *b,unsigned cmd) {
    demoBudget(b); assert(rtsWait(b,RTS_MASK,RTS_READY,RTS_START_POLLS)); hwrite(b->context,cmd);
}
static void finish(RtsProbeBus *b) {
    demoBudget(b); assert(rtsWait(b,RTS_MASK,RTS_DONE,RTS_START_POLLS));
    hwrite(b->context,RTS_IDLE); assert(rtsWait(b,RTS_MASK,RTS_READY,RTS_START_POLLS));
}
static void exercise(int corrupt) {
    static Pair q;
    memset(q.mem,0,sizeof q.mem); q.corrupt=corrupt; q.writes=0;
    atomic_init(&q.host,RTS_IDLE); atomic_init(&q.peer,0);
    for(unsigned i=0;i<DEMO_SIZE;++i) q.mem[i]=(unsigned char)rtsPattern(i);
    demoPut32(q.mem,42);
    RtsProbeBus b={&q,hread,hwrite,RTS_TOTAL_POLLS,0,0,RTS_FAIL};
    pthread_t th; assert(!pthread_create(&th,NULL,peer,&q));
    FILE *f=tmpfile(); assert(f);
    unsigned char header[DEMO_HEADER], block[DEMO_RECORD]={0};
    demoMakeHeader(header,1); assert(fwrite(header,1,sizeof header,f)==sizeof header);
    begin(&b,DEMO_SAVE);
    for(unsigned i=0;i<BLOCKS;++i) {
        demoBudget(&b); assert(rtsReceive(&b,block,DEMO_WIRE));
        assert(rtsWait(&b,RTS_MASK,RTS_TURN,RTS_WAIT_POLLS));
        if(corrupt) {
            assert(i==0 && !demoValidBlock(block)); hwrite(&q,RTS_ABORT);
            assert(rtsWait(&b,RTS_MASK,RTS_FAIL,RTS_WAIT_POLLS));
            assert(!pthread_join(th,NULL)); fclose(f); return;
        }
        assert(demoValidBlock(block)); assert(fwrite(block,1,sizeof block,f)==sizeof block);
        hwrite(&q,RTS_COMMIT);
    }
    finish(&b);
    begin(&b,DEMO_STEP); assert(rtsReceive(&b,block,8));
    assert(demoGet32(block)==43 && demoGet32(block+4)==demoCrc(block,4)); finish(&b);
    assert(fflush(f)==0); rewind(f);
    assert(fread(header,1,sizeof header,f)==sizeof header && demoHeaderGeneration(header)==1);
    begin(&b,DEMO_LOAD);
    for(unsigned i=0;i<BLOCKS;++i) {
        assert(fread(block,1,sizeof block,f)==sizeof block && demoValidBlock(block));
        demoBudget(&b); assert(rtsSend(&b,block,DEMO_WIRE)); hwrite(&q,RTS_COMMIT);
        if(i+1u<BLOCKS) assert(rtsWait(&b,RTS_MASK,RTS_TURN,RTS_START_POLLS));
    }
    finish(&b); assert(!pthread_join(th,NULL)); assert(!fclose(f));
    assert(demoGet32(q.mem)==42);
    for(unsigned i=4;i<DEMO_SIZE;++i) assert(q.mem[i]==rtsPattern(i));
}
int main(void) {
    unsigned char h[DEMO_HEADER];
    assert(demoCrc((const unsigned char *)"123456789",9)==0xcbf43926u);
    demoMakeHeader(h,123); assert(demoHeaderGeneration(h)==123);
    h[12]^=1; assert(!demoHeaderGeneration(h));
    exercise(0); puts("PASS: full 256 KiB save, state mutation, load and byte verification");
    exercise(1); puts("PASS: damaged packet detected and transfer aborted");
    return 0;
}

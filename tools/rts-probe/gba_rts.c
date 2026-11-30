/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rts_demo_protocol.h"
#define REG16(a) (*(volatile unsigned short *)(a))
#define KEYINPUT REG16(0x04000130u)
#define KEYCNT REG16(0x04000132u)
#define DISPCNT REG16(0x04000000u)
#define IME REG16(0x04000208u)
#define COLOR REG16(0x05000000u)
#define EWRAM ((volatile unsigned char *)0x02000000u)
static unsigned readBus(void *p) { (void)p; return KEYINPUT; }
static void writeBus(void *p,unsigned v) { (void)p; KEYCNT=v; }

void gbaDemoMain(void)
{
    RtsProbeBus b={0,readBus,writeBus,RTS_TOTAL_POLLS,0,0,RTS_ABORT};
    IME=0; DISPCNT=0; COLOR=0x7c00;
    for(unsigned i=0;i<DEMO_SIZE;++i) EWRAM[i]=rtsPattern(i);
    demoPut32(EWRAM,0);
    KEYCNT=0;
    if(!rtsWait(&b,RTS_MASK,RTS_IDLE,RTS_START_POLLS)) goto failed;
    KEYCNT=RTS_READY;
    for(;;) {
        unsigned cmd=KEYINPUT&RTS_MASK;
        if(cmd==DEMO_STEP) {
            unsigned value=demoGet32(EWRAM)+1u;
            demoPut32(EWRAM,value);
            EWRAM[4u+(value&0x1ffffu)]^=(unsigned char)value;
            unsigned char packet[8];
            demoPut32(packet,value); demoPut32(packet+4,demoCrc(packet,4));
            demoBudget(&b);
            if(!rtsSend(&b,packet,8)) goto failed;
        } else if(cmd==DEMO_SAVE) {
            COLOR=0x03ff;
            for(unsigned i=0;i<DEMO_BLOCKS;++i) {
                demoBudget(&b);
                if(!demoSendBlock(&b,EWRAM+i*DEMO_BLOCK)) goto failed;
                KEYCNT=RTS_TURN;
                if(!rtsWait(&b,RTS_MASK,RTS_COMMIT,RTS_START_POLLS)) goto failed;
            }
        } else if(cmd==DEMO_LOAD) {
            COLOR=0x7fe0;
            for(unsigned i=0;i<DEMO_BLOCKS;++i) {
                demoBudget(&b);
                if(!demoReceiveBlock(&b,EWRAM+i*DEMO_BLOCK)) goto failed;
                if(i+1u<DEMO_BLOCKS) KEYCNT=RTS_TURN;
            }
        } else if(cmd==RTS_ABORT) goto failed;
        else continue;
        COLOR=0x03e0; KEYCNT=RTS_DONE;
        demoBudget(&b);
        if(!rtsWait(&b,RTS_MASK,RTS_IDLE,RTS_START_POLLS)) goto failed;
        KEYCNT=RTS_READY;
    }
failed:
    COLOR=0x001f; KEYCNT=RTS_FAIL;
    for(;;) __asm__ volatile("nop");
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "rts_probe_protocol.h"

#define DEMO_SIGNATURE "OAFRTS-DEMO-V2!!"
#define DEMO_BLOCK 4096u
#define DEMO_BLOCKS 64u
#define DEMO_SIZE (DEMO_BLOCK * DEMO_BLOCKS)
#define DEMO_WIRE (DEMO_BLOCK + 4u)
#define DEMO_RECORD (DEMO_BLOCK + 32u)
#define DEMO_HEADER 32u
#define DEMO_FILE_SIZE (DEMO_HEADER + DEMO_BLOCKS * DEMO_RECORD)
#define DEMO_SAVE 0x356u
#define DEMO_LOAD 0x357u
#define DEMO_STEP 0x358u
#define DEMO_MAGIC 0x32535452u
#define DEMO_VERSION 2u

static inline unsigned demoGet32(const volatile unsigned char *p)
{
    return (unsigned)p[0] | (unsigned)p[1]<<8 | (unsigned)p[2]<<16 | (unsigned)p[3]<<24;
}
static inline void demoPut32(volatile unsigned char *p, unsigned v)
{
    for(unsigned i=0;i<4;++i) { p[i]=(unsigned char)v; v>>=8; }
}
static inline unsigned demoCrc(const volatile unsigned char *p, unsigned n)
{
    static const unsigned table[16] = {
        0x00000000u,0x1db71064u,0x3b6e20c8u,0x26d930acu,
        0x76dc4190u,0x6b6b51f4u,0x4db26158u,0x5005713cu,
        0xedb88320u,0xf00f9344u,0xd6d6a3e8u,0xcb61b38cu,
        0x9b64c2b0u,0x86d3d2d4u,0xa00ae278u,0xbdbdf21cu
    };
    unsigned c=~0u;
    while(n--) { c^=*p++; c=(c>>4)^table[c&15u]; c=(c>>4)^table[c&15u]; }
    return ~c;
}
static inline void demoMakeHeader(unsigned char *p, unsigned generation)
{
    for(unsigned i=0;i<DEMO_HEADER;++i) p[i]=0;
    demoPut32(p,DEMO_MAGIC); demoPut32(p+4,DEMO_VERSION);
    demoPut32(p+8,DEMO_SIZE); demoPut32(p+12,generation);
    demoPut32(p+16,demoCrc(p,16));
}
static inline unsigned demoHeaderGeneration(const unsigned char *p)
{
    if(demoGet32(p)!=DEMO_MAGIC || demoGet32(p+4)!=DEMO_VERSION ||
       demoGet32(p+8)!=DEMO_SIZE || demoGet32(p+16)!=demoCrc(p,16)) return 0;
    return demoGet32(p+12);
}
static inline int demoValidBlock(const unsigned char *p)
{
    return demoGet32(p+DEMO_BLOCK)==demoCrc(p,DEMO_BLOCK);
}
static inline void demoBudget(RtsProbeBus *b) { b->remaining=RTS_TOTAL_POLLS; }
/* Peer sends payload followed by CRC as two even-length streams. */
static inline int demoSendBlock(RtsProbeBus *b,const volatile unsigned char *p)
{
    unsigned char crc[4];
    demoPut32(crc,demoCrc(p,DEMO_BLOCK));
    return rtsSend(b,p,DEMO_BLOCK) && rtsSend(b,crc,4);
}
static inline int demoReceiveBlock(RtsProbeBus *b,volatile unsigned char *p)
{
    unsigned char crc[4];
    if(!rtsReceive(b,p,DEMO_BLOCK) || !rtsReceive(b,crc,4)) return 0;
    /* Let the sender observe the final byte ACK before changing the bus. */
    if(!rtsWait(b,RTS_MASK,RTS_COMMIT,RTS_START_POLLS)) return 0;
    return demoGet32(crc)==demoCrc(p,DEMO_BLOCK);
}

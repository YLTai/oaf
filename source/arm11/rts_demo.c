/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "types.h"
#include "arm11/rts_demo.h"
#include "arm11/drivers/lgy11.h"
#include "arm11/drivers/hid.h"
#include "arm11/console.h"
#include "arm11/fmt.h"
#include "fs.h"
#include "rts_demo_protocol.h"

static const char *const banks[2]={
    "sdmc:/3ds/open_agb_firm/rts_demo_a.bin",
    "sdmc:/3ds/open_agb_firm/rts_demo_b.bin"
};
static u8 block[DEMO_RECORD] ALIGN(32);
static u8 header[DEMO_HEADER] ALIGN(32);
static char demoLog[256] ALIGN(32);
static u16 oldSel,oldVal;
static bool ownsPad,ready;
static unsigned counter;
static unsigned readBus(void *p) { return ((Lgy11 *)p)->padcnt; }
static void writeBus(void *p,unsigned v) { ((Lgy11 *)p)->pad_val=(u16)v; }
static RtsProbeBus makeBus(void) {
    return (RtsProbeBus){getLgy11Regs(),readBus,writeBus,RTS_TOTAL_POLLS,0,0,RTS_FAIL};
}
bool rtsDemoIsRom(const void *rom,u32 size) {
    const u8 *p=rom;
    return size>=RTS_PROBE_SIG_OFFSET+16 && !memcmp(p+0xac,"RTS2",4) &&
        !memcmp(p+RTS_PROBE_SIG_OFFSET,DEMO_SIGNATURE,16);
}
static Result readBytes(FHandle f,void *p,u32 n) {
    u32 got=0; Result r=fRead(f,p,n,&got);
    return r==RES_OK && got!=n ? RES_OUT_OF_RANGE:r;
}
static Result writeBytes(FHandle f,const void *p,u32 n) {
    u32 got=0; Result r=fWrite(f,p,n,&got);
    return r==RES_OK && got!=n ? RES_DISK_FULL:r;
}
static Result closeFile(FHandle f,Result r) {
    Result c=fClose(f); return r==RES_OK?c:r;
}
/* Return 0 for missing or invalid contents, negative for I/O errors. */
static int inspectBank(unsigned bank,unsigned *generation) {
    *generation=0;
    FHandle f; Result r=fOpen(&f,banks[bank],FA_OPEN_EXISTING|FA_READ);
    if(r==RES_FR_NO_FILE) return 0;
    if(r!=RES_OK) return -1;
    unsigned gen=0;
    if(fSize(f)==DEMO_FILE_SIZE) {
        r=readBytes(f,header,sizeof header);
        if(r==RES_OK) gen=demoHeaderGeneration(header);
        if(gen) for(unsigned i=0;i<DEMO_BLOCKS;++i) {
            r=readBytes(f,block,sizeof block);
            if(r!=RES_OK || !demoValidBlock(block)) { gen=0; break; }
        }
    }
    r=closeFile(f,r);
    if(r!=RES_OK) return -1;
    *generation=gen; return 0;
}
static void screen(const char *msg) {
    consoleClear();
    ee_puts("OAF RTS v0.2 - EWRAM demo");
    ee_printf("Game counter: %u\n",counter);
    ee_puts("A: advance   X: quick save");
    ee_puts("Y: quick load   POWER: exit");
    ee_puts(msg);
    ee_snprintf(demoLog,sizeof demoLog,"OAF RTS demo v0.2\ncounter=%u\nstatus=%s\n",counter,msg);
    FHandle f;
    if(fOpen(&f,"sdmc:/3ds/open_agb_firm/rts_demo.log",FA_CREATE_ALWAYS|FA_WRITE)==RES_OK) {
        Result r=writeBytes(f,demoLog,strlen(demoLog));
        if(r==RES_OK) r=fSync(f);
        (void)closeFile(f,r);
    }
}
static void failBus(RtsProbeBus *b,const char *stage) {
    writeBus(b->context,RTS_ABORT); ready=false;
    screen("Transport failed. Power off.");
    ee_printf("Stage: %s last=0x%03x\n",stage,b->last);
    ee_puts("Demo state may be incomplete.");
}
static bool finishBus(RtsProbeBus *b) {
    demoBudget(b);
    if(!rtsWait(b,RTS_MASK,RTS_DONE,RTS_START_POLLS)) return false;
    writeBus(b->context,RTS_IDLE);
    return rtsWait(b,RTS_MASK,RTS_READY,RTS_START_POLLS);
}
static bool beginBus(RtsProbeBus *b,unsigned cmd) {
    demoBudget(b);
    if(!rtsWait(b,RTS_MASK,RTS_READY,RTS_START_POLLS)) return false;
    writeBus(b->context,cmd); return true;
}
static void step(void) {
    RtsProbeBus b=makeBus();
    if(!beginBus(&b,DEMO_STEP) || !rtsReceive(&b,block,8) ||
        demoGet32(block+4)!=demoCrc(block,4) || !finishBus(&b)) {
        failBus(&b,"STEP"); return;
    }
    counter=demoGet32(block); screen("State changed.");
}
static void save(void) {
    unsigned g[2];
    screen("Checking previous snapshots...");
    if(inspectBank(0,&g[0]) || inspectBank(1,&g[1])) { screen("SD read error. Not overwritten."); return; }
    unsigned bank=g[0]<=g[1]?0:1, gen=g[0]>g[1]?g[0]:g[1];
    if(gen==~0u) { screen("Generation limit reached."); return; }
    screen("Saving full EWRAM...");
    FHandle f; Result r=fOpen(&f,banks[bank],FA_CREATE_ALWAYS|FA_WRITE);
    if(r!=RES_OK) { screen("Cannot open snapshot."); return; }
    memset(header,0,sizeof header); r=writeBytes(f,header,sizeof header);
    if(r!=RES_OK) { (void)closeFile(f,r); screen("SD write error."); return; }
    RtsProbeBus b=makeBus();
    if(!beginBus(&b,DEMO_SAVE)) { (void)fClose(f); failBus(&b,"SAVE READY"); return; }
    unsigned savedCounter=0;
    for(unsigned i=0;i<DEMO_BLOCKS;++i) {
        demoBudget(&b);
        if(!rtsReceive(&b,block,DEMO_WIRE) || !rtsWait(&b,RTS_MASK,RTS_TURN,RTS_WAIT_POLLS) ||
            !demoValidBlock(block)) { (void)fClose(f); failBus(&b,"SAVE BLOCK"); return; }
        if(i==0) savedCounter=demoGet32(block);
        memset(block+DEMO_WIRE,0,DEMO_RECORD-DEMO_WIRE);
        r=writeBytes(f,block,sizeof block);
        if(r!=RES_OK) { (void)fClose(f); failBus(&b,"SAVE SD"); return; }
        writeBus(b.context,RTS_COMMIT);
    }
    if(!finishBus(&b)) { (void)fClose(f); failBus(&b,"SAVE DONE"); return; }
    /* Header remains invalid until all blocks are on disk. Older bank untouched. */
    r=fSync(f);
    if(r==RES_OK) r=fLseek(f,0);
    if(r==RES_OK) { demoMakeHeader(header,gen+1u); r=writeBytes(f,header,sizeof header); }
    if(r==RES_OK) r=fSync(f);
    r=closeFile(f,r);
    unsigned verify=0;
    if(r!=RES_OK || inspectBank(bank,&verify) || verify!=gen+1u) {
        screen("Snapshot write/verify failed."); return;
    }
    counter=savedCounter; screen("SAVE OK - 256 KiB verified");
    ee_printf("Generation: %u\n",verify);
}
static void load(void) {
    unsigned g[2];
    screen("Validating snapshots...");
    if(inspectBank(0,&g[0]) || inspectBank(1,&g[1])) { screen("SD read error."); return; }
    unsigned bank=g[1]>g[0]?1:0;
    if(!g[bank]) { screen("No valid snapshot."); return; }
    screen("Loading full EWRAM...");
    FHandle f; Result r=fOpen(&f,banks[bank],FA_OPEN_EXISTING|FA_READ);
    if(r!=RES_OK) { screen("Cannot reopen snapshot."); return; }
    r=readBytes(f,header,sizeof header);
    if(r!=RES_OK || demoHeaderGeneration(header)!=g[bank]) { (void)fClose(f); screen("Snapshot changed."); return; }
    RtsProbeBus b=makeBus();
    if(!beginBus(&b,DEMO_LOAD)) { (void)fClose(f); failBus(&b,"LOAD READY"); return; }
    unsigned restored=0;
    for(unsigned i=0;i<DEMO_BLOCKS;++i) {
        r=readBytes(f,block,sizeof block);
        if(r!=RES_OK || !demoValidBlock(block)) { (void)fClose(f); failBus(&b,"LOAD SD"); return; }
        if(i==0) restored=demoGet32(block);
        demoBudget(&b);
        if(!rtsSend(&b,block,DEMO_WIRE)) { (void)fClose(f); failBus(&b,"LOAD BLOCK"); return; }
        writeBus(b.context,RTS_COMMIT);
        if(i+1u<DEMO_BLOCKS && !rtsWait(&b,RTS_MASK,RTS_TURN,RTS_START_POLLS)) {
            (void)fClose(f); failBus(&b,"LOAD CRC"); return;
        }
    }
    if(!finishBus(&b)) { (void)fClose(f); failBus(&b,"LOAD DONE"); return; }
    r=fClose(f); counter=restored;
    screen(r==RES_OK?"LOAD OK - 256 KiB restored":"Restored; SD close error");
    ee_printf("Generation: %u\n",g[bank]);
}
void rtsDemoInit(void) {
    Lgy11 *reg=getLgy11Regs(); oldSel=reg->pad_sel; oldVal=reg->pad_val;
    reg->pad_val=RTS_IDLE; reg->pad_sel=RTS_MASK; ownsPad=true;
    RtsProbeBus b=makeBus();
    ready=rtsWait(&b,RTS_MASK,RTS_READY,RTS_START_POLLS);
    counter=0;
    if(ready) screen("Ready. Press A to change state.");
    else failBus(&b,"BOOT");
}
void rtsDemoUpdate(void) {
    if(!ready) return;
    u32 down=hidKeysDown();
    if(down&KEY_X) save();
    else if(down&KEY_Y) load();
    else if(down&KEY_A) step();
}
void rtsDemoFinish(void) {
    if(!ownsPad) return;
    Lgy11 *reg=getLgy11Regs(); reg->pad_sel=0; reg->pad_val=oldVal; reg->pad_sel=oldSel;
    ownsPad=false; ready=false;
}

/* PC-only Creator surface registry regression. Own work: djultra64.
 * Regenerating a player keeps the old and new models alive for a while. Every
 * live mip needs its own record: one refusal ends material tracking, and with
 * it every later Save in the session. CPU only; no game data or GPU. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "resource_provenance.h"
enum { LIVE=600, BASE=0x80000000u, RING=0x10000 };
static int faults;
#define CHECK(c) do { if(!(c)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c);faults++;} } while(0)
static int owner(void){return 1;}
static int add(unsigned i,uint64_t *id){
    RjpCheckpoint c={0}; RjpRegister r={0}; RjpRegistered out={0};
    if(rjp_checkpoint_job(NULL,0,&c,sizeof c)!=1)return 0;
    r.version=RJP_VERSION; r.resource=0x100000+i*64; r.parent=0x200000+i*64;
    r.resolved_data=BASE+0x100000+i*1024;
    r.header[0]=0x50001; r.header[1]=r.resolved_data; r.header[3]=0x4410620; r.header[5]=r.parent;
    r.parent_header[0]=0x40001; r.parent_header[1]=r.header[1]; r.parent_header[3]=r.header[3];
    r.width=r.height=16; r.pitch=64; r.format=6; r.guest_epoch=i+1; r.checkpoint=c.serial;
    r.ring_base=BASE; r.ring_limit=BASE+RING; r.begin=BASE; r.end=BASE+64;
    int ok=rjp_register_job(&r,sizeof r,&out,sizeof out)==1;
    *id=out.guest_id; return ok;
}
int main(void){
    static uint64_t id[LIVE]; uint64_t again=0; int result=0;
    CHECK(rjp_configure(owner));
    unsigned n=0; while(n<LIVE && add(n,&id[n])) n++;
    printf("live surfaces registered=%u\n",n);
    CHECK(n==LIVE);
    if(n==LIVE){
        CHECK(add(0,&again) && again==id[0]); /* still the same live record */
        RjpForget gone={0x200000,0};
        CHECK(rjp_forget_job(&gone,sizeof gone,&result,sizeof result)==1 && result==1);
        CHECK(add(0,&again) && again!=id[0]); /* a freed parent never returns */
    }
    printf("%s surface registry (%d failed)\n",faults?"FAIL":"PASS",faults);
    return faults!=0;
}

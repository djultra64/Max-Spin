/* The actual Game event, update and render hooks over synthetic guest RAM.
 * No device, title code or rendering. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    APP = 0x10000, M = 0x18000, E = M+0x10, GROUP = 0x1a000, TABLE = 0x1b000,
    C = 0x1c000, NEXT = C+0x164, K = 0x1d000, MENU = 0x1e000, WIPE = 0x1f000,
    SP = 0x22000, INTERVAL = 0x1b939c
};
static unsigned char memory[0x420000];
_Thread_local uint32_t g_eax, g_ecx, g_esp;
ptrdiff_t g_xbox_mem_offset;
size_t g_xbox_total_ram = sizeof memory;
size_t xbox_GetMappedSize(void) { return sizeof memory; }
uint64_t SDL_GetTicksNS(void) { static uint64_t t; return t += 33333333; }
void (*topspin_draw_observer)(TopspinDrawEvent,uint32_t,uint32_t);
static PcFrameTag tag;
void pc_frame_stats_set_phase(PcFramePhase phase) { (void)phase; }
void pc_frame_tag_init(PcFrameTag *t) { *t = (PcFrameTag){.version=PC_FRAME_TAG_VERSION}; }
int pc_frame_tag_mark(uint32_t at, const PcFrameTag *t) { (void)at; tag=*t; return 1; }
int pc_frame_sequence_begin(const PcFrameTag *t) { return !!t; }
void pc_frame_sequence_end(uint32_t sequence, uint32_t update) { (void)sequence; (void)update; }
void pc_frame_hold(uint32_t update) { (void)update; }

#define UNUSED_CALL(pc) void __real_sub_##pc(void) { abort(); }
UNUSED_CALL(0001563A) UNUSED_CALL(00016437) UNUSED_CALL(00079C40) UNUSED_CALL(000853C0)
UNUSED_CALL(000ED020) UNUSED_CALL(000F5C60) UNUSED_CALL(001006C0) UNUSED_CALL(0013E4F0)
UNUSED_CALL(00143C30) UNUSED_CALL(00143DE0) UNUSED_CALL(00143EB0) UNUSED_CALL(001462C0)
UNUSED_CALL(0014C6D0) UNUSED_CALL(0015AA70) UNUSED_CALL(001B4CD0)
void sub_000EFF40_gen(void) { abort(); }
void __wrap_sub_00162830(void);

static uint32_t word(unsigned p) { uint32_t n; memcpy(&n,memory+p,4); return n; }
static void put(unsigned p, uint32_t n) { memcpy(memory+p,&n,4); }
static unsigned updates, advances, renders, checks, errors;
enum { NORMAL, FIRST, SAME, FREEZE, EXCHANGE, LATE_START, JUMP, GROUP_HELD, TWICE, BAD_CALL, LATE_CHANGE,
       ALSO_SCENE, LOST_OWNER, BAD_RETURN };
static unsigned action;

void __real_sub_000EC950(void)
{
    const int opening = word(g_esp+4)==0xb0007;
    put(INTERVAL,opening ? 2 : 0x80000001u);
    memory[APP+0x11c] = opening;
    g_esp += 16;
}

void __real_sub_00162830(void)
{
    ++advances;
    if (action!=GROUP_HELD) put(GROUP+12,word(GROUP+12)+1);
    if (action==FIRST || action==EXCHANGE || action==LATE_START) {
        const unsigned shot = action==FIRST ? C : NEXT;
        put(E+0x78,shot);
        put(shot+12,action==LATE_START ? 2 : 1);
    } else if (action==FREEZE) {
        /* 1646F0 holds the camera and rewinds by one before 164AB0 increments. */
        memory[K+0x20]=1;
        put(C+12,word(C+8)-1);
    } else if (action!=SAME) {
        const unsigned shot = word(E+0x78)==NEXT ? NEXT : C;
        put(shot+12,word(shot+12)+(action==JUMP ? 2 : 1));
    }
    if (action==LOST_OWNER) put(C+0x14,E+4);
    g_esp+=action==BAD_RETURN ? 4 : 8;
}

void __real_sub_000ED720(void)
{
    ++updates;
    for (unsigned i=0; i<1+(action==TWICE); ++i) {
        g_ecx=E; g_esp=SP;
        put(SP,action==BAD_CALL ? 0xf58cd : action==ALSO_SCENE ? 0xf5a96 : 0xf58cc);
        put(SP+4,APP+0x120);
        __wrap_sub_00162830();
    }
    if (action==LATE_CHANGE) put(C+12,word(C+12)+1);
}

void __real_sub_000EB620(void) { ++renders; }
static void event(uint32_t id)
{
    g_ecx=APP+0x110; g_esp=SP;
    put(SP+4,id ? 0xb0007 : 0xb0008); put(SP+8,id); put(SP+12,0);
    topspin_scene_event();
}

static void start(uint32_t id, int freeze)
{
    memset(memory,0,sizeof memory);
    put(0x413530,APP); put(0x413534,APP+0x120);
    put(APP,0x2366fc); put(APP+0x110,0x2366f8);
    put(APP+0x6414,M); put(APP+0x6424,MENU); put(APP+0x6400,WIPE); put(WIPE,0x244f18);
    put(M,0x236c48); put(M+4,0x236c44); put(M+0x10b0,APP+0x120);
    put(E,0x2476c8); put(E+0xbc,APP); put(E+0x70,GROUP); put(E+0x74,id);
    put(E+0x8c,TABLE); put(E+0x90,0x1b); put(E+0x1c4,0x2fdb30); put(TABLE+4*id,GROUP);
    put(E+0x78,C); put(E+0x7c,C); put(E+0x80,2); put(E+0xb8,K);
    put(GROUP,0x247440); put(GROUP+8,UINT32_MAX); put(GROUP+12,20);
    memory[GROUP+4]=memory[GROUP+0x10]=1;
    for (unsigned p=C; p<=NEXT; p+=0x164) {
        put(p,0x2473b4); put(p+0x14,E); put(p+8,90); put(p+12,7);
        memory[p+4]=memory[p+0x10]=1; memory[p+0x160]=freeze;
    }
    put(K,0x247428); put(K+8,E+0x2f0); put(K+0x14,E);
    event(id);
}

static void check(unsigned op, int whole, int cut, uint32_t phase)
{
    action=op;
    unsigned calls=advances;
    g_ecx=APP; g_esp=SP+0x80;
    topspin_scene_frame();
    g_ecx=APP; g_esp=SP; put(SP,0x86f24);
    topspin_scene_render();
    ++checks;
    if (updates!=checks || renders!=checks || advances!=calls+1+(op==TWICE) ||
        word(INTERVAL)!=2 || tag.phase!=phase || !!(tag.flags & PC_TAG_WHOLE)!=whole ||
        (cut>=0 && !!(tag.flags & PC_TAG_DISCONTINUITY)!=cut)) {
        fprintf(stderr,"check %u, op %u, phase %u flags %x wanted %u/%d/%d\n",checks,op,tag.phase,tag.flags,phase,whole,cut);
        ++errors;
    }
}

int main(void)
{
    g_xbox_mem_offset=(ptrdiff_t)(uintptr_t)memory;
    topspin_scene_rate_init(1,TOPSPIN_CINEMATIC_60);
    const unsigned scene=PC_TAG_PHASE_REACTION;
    const unsigned groups[]={0x16,0x17,0x19};
    for (unsigned i=0; i<sizeof groups/sizeof *groups; ++i) {
        start(groups[i],1);
        put(E+0x78,0);
        check(FIRST,1,1,scene);
        check(NORMAL,1,0,scene);
        check(SAME,0,-1,scene);
        check(NORMAL,1,1,scene);
        check(JUMP,0,-1,scene);
        check(NORMAL,1,1,scene);
        check(GROUP_HELD,0,-1,scene);
        check(TWICE,0,-1,scene);
        check(BAD_CALL,0,-1,scene);
        check(LATE_CHANGE,0,-1,scene);
        put(C+12,88);
        check(NORMAL,1,1,scene);
        check(FREEZE,0,-1,scene);
        check(FREEZE,0,-1,scene);
        memory[K+0x20]=0; put(C+12,10);
        check(NORMAL,1,1,scene);
        check(EXCHANGE,1,1,scene);
        check(ALSO_SCENE,1,0,scene);
        event(0);
    }
    /* The outgoing Victory reaches its exact duration. Only the first
     * tick of a different shot can open the Cup sequence. */
    start(0x16,0);
    put(C+12,89);
    check(NORMAL,0,-1,scene);         /* 90 is not a drawable position */
    check(EXCHANGE,1,1,scene);
    check(NORMAL,1,0,scene);
    event(0);
    for (unsigned i=0; i<5; ++i) {
        start(0x16,i==0);
        put(C+12,i==1 ? 91 : 90);
        memory[C+0x130]=i==2;
        check(i==3 ? LATE_START : i==4 ? NORMAL : EXCHANGE,0,-1,scene);
        event(0);
    }
    start(0x19,1);
    check(ALSO_SCENE,1,1,scene);
    event(0x10019); check(ALSO_SCENE,0,-1,scene);
    event(0);
    start(0x16,0);                    /* Victory has no freeze flag */
    check(NORMAL,1,1,scene);
    check(NORMAL,1,0,scene);
    put(C+0x14,E+4); check(NORMAL,0,-1,scene); put(C+0x14,E);
    put(TABLE+4*0x16,GROUP+4); check(NORMAL,0,-1,scene); put(TABLE+4*0x16,GROUP);
    put(E+0x80,UINT32_MAX); check(NORMAL,0,-1,scene); put(E+0x80,2);
    put(K+0x14,E+4); check(NORMAL,0,-1,scene); put(K+0x14,E);
    put(E+0x74,0x17); check(NORMAL,0,-1,scene); put(E+0x74,0x16);
    memory[MENU+4]=1; check(NORMAL,0,-1,PC_TAG_PHASE_PAUSED); memory[MENU+4]=0;
    memory[WIPE+0x240]=1; check(NORMAL,0,-1,PC_TAG_PHASE_WIPE); memory[WIPE+0x240]=0;
    check(NORMAL,1,1,scene);
    check(ALSO_SCENE,1,0,scene);
    check(LOST_OWNER,0,-1,scene); put(C+0x14,E);
    check(BAD_RETURN,0,-1,scene);
    put(E+0x78,UINT32_MAX-7); check(NORMAL,0,-1,scene); put(E+0x78,C);
    event(0x10016); check(NORMAL,0,-1,scene);
    event(0x16); check(NORMAL,1,1,scene);
    check(NORMAL,1,0,scene);
    event(0);
    start(0x15,0);                   /* court change uses its existing clock */
    put(E+0x78,0);
    check(SAME,1,1,scene);
    check(SAME,1,0,scene);
    event(0);
    printf("%u result checks, %u updates, %u group calls, %u renders, %u errors\n",
           checks,updates,advances,renders,errors);
    return errors!=0;
}

/* Exhibition singles and doubles. The host owns both teams, while the title
 * remains responsible for the player records, saves and match transition.
 * Own work by djultra64. */
#include <stdint.h>
#include <time.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d3d/pc_selector.h"

extern _Thread_local uint32_t g_ecx, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern void sub_000680B0_gen(void);
extern void sub_00068B20_gen(void);
extern void sub_00069440_gen(void);

enum { SLOT_TABLE=0x204, SIDE_TABLE=0x24c, DATABASE=0x378, GENDER=0x384,
       SIDES=0x388, MODE=0x144, CURSOR=0x154, INDIRECT=0x15c, HUMAN=0x169 };
static struct {
    uint32_t scene, extra[16], seed;
    int jump;
    PcSelector view;
} pick;

static int valid(uint32_t p, unsigned size) {
    return p>=0x10000 && (uint64_t)p+size<=0x4000000;
}
static void *address(uint32_t p) { return (void*)((uintptr_t)g_xbox_mem_offset+p); }
static uint32_t read32(uint32_t p) {
    uint32_t v=0;
    if (valid(p,4)) memcpy(&v,address(p),4);
    return v;
}
static void write32(uint32_t p,uint32_t v) {
    if (valid(p,4)) memcpy(address(p),&v,4);
}
static int enabled(void) {
    static int on=-1;
    if (on<0) on=getenv("MAXSPIN_SELECTOR_A")!=NULL;
    return on;
}
static uint32_t side(unsigned s) { return read32(pick.scene+SIDE_TABLE+s*4); }
static unsigned from_slot(unsigned i) {
    return i==8?PC_CAREER:i==17?PC_RANDOM:(pick.view.women?PC_WOMEN:0)+(i>8?i-1:i);
}
static unsigned slot(unsigned id) {
    if (id==PC_CAREER) return 8;
    if (id>=PC_CUSTOM) return 17;
    return (id%16)+(id%16>=8);
}
static int custom(unsigned id) { return id>=16 && id<PC_WOMEN; }

static void begin(uint32_t scene) {
    memset(&pick,0,sizeof pick);
    if (!pc_selector_ready() || !valid(scene,0x398)) return;
    pick.view.sides=read32(scene+SIDES);
    pick.view.women=read32(scene+GENDER);
    if (getenv("TOPSPIN_SCENE_TRACE"))
        fprintf(stderr,"[SELECTOR] sides=%u gender=%u\n",pick.view.sides,pick.view.women);
    if ((pick.view.sides!=2 && pick.view.sides!=4) || pick.view.women>1) return;
    pick.view.focus[1]=pick.view.sides/2;
    uint32_t manager=read32(scene+DATABASE);
    uint32_t list=read32(manager+0x120), count=read32(manager+0x124);
    if (!count || count>512 || !valid(list,640*count)) return;
    struct timespec now={0};
    timespec_get(&now,TIME_UTC);
    pick.seed=(unsigned)now.tv_nsec;
    pick.jump=-1;
    pick.scene=scene;
    for (unsigned i=0;i<16;i++) pick.view.roster[pick.view.count++]=(pick.view.women?PC_WOMEN:0)+i;
    pick.view.roster[pick.view.count++]=PC_CUSTOM;
    pick.view.roster[pick.view.count++]=PC_CAREER;
    pick.view.roster[pick.view.count++]=PC_RANDOM;
    for (unsigned i=0;!pick.view.women && i<16;i++) {
        char alias[16];
        snprintf(alias,sizeof alias,"MSPIN%02u00",i+1);
        for (unsigned j=0;j<count;j++) {
            uint32_t costumes=read32(list+640*j+0x268);
            if (!valid(costumes,0x20c)) continue;
            char path[257];
            memcpy(path,address(costumes),256);
            path[256]=0;
            for (unsigned k=0;path[k];k++)
                if (path[k]>='a' && path[k]<='z') path[k]-=32;
            if (!strstr(path,alias)) continue;
            pick.extra[i]=j;
            pick.view.mask|=1u<<i;
            pick.view.roster[pick.view.count++]=16+i;
            break;
        }
    }
    for (unsigned s=0;s<pick.view.sides;s++) {
        uint32_t row=side(s);
        if (!valid(row,0x16a)) {pick.scene=0;return;}
        pick.view.human[s]=read32(row+HUMAN)&1;
        pick.view.id[s]=pick.view.roster[0];
    }
    fprintf(stderr,"[SELECTOR] exhibition sides=%u catalogue=%u extra=%04x human=%u,%u,%u,%u\n",
        pick.view.sides,count,pick.view.mask,pick.view.human[0],pick.view.human[1],
        pick.view.human[2],pick.view.human[3]);
}

static unsigned advance(unsigned id,int delta) {
    for (int i=0;i<(int)pick.view.count;i++)
        if (pick.view.roster[i]==id) return pick.view.roster[(i+delta+(int)pick.view.count)%pick.view.count];
    return pick.view.roster[0];
}

/* Original per-side selection change. Route only the directional callers,
 * keeping career, input ownership and the original sound path. */
void sub_000680B0(void) {
    uint32_t caller=read32(g_esp), who=read32(g_esp+4), requested=read32(g_esp+8);
    if (enabled() && caller==0x66645 && who==0) begin(g_ecx);
    if (!pick.scene || pick.scene!=g_ecx || who>=pick.view.sides || requested>=18) {
        sub_000680B0_gen(); return;
    }
    unsigned id=from_slot(requested);
    if (caller==0x68bcf || caller==0x68c2e) {
        id=pick.jump>=0 ? (unsigned)pick.jump :
           advance(pick.view.id[who],caller==0x68bcf?-1:1);
        pick.jump=-1;
        write32(g_esp+8,slot(id));
    }
    pick.view.id[who]=id;
    unsigned field=read32(pick.scene+SLOT_TABLE+4*slot(id))+0x20;
    uint32_t saved=read32(field);
    if (custom(id)) write32(field,pick.extra[id-16]);
    sub_000680B0_gen();
    if (custom(id)) write32(field,saved);
    if (getenv("TOPSPIN_SCENE_TRACE"))
        fprintf(stderr,"[SELECTOR] side=%u id=%u slot=%u via=%x\n",who,id,slot(id),caller);
}

/* The two indirect cursor values carry a resolved catalogue entry instead
 * of indexing the legacy grid. Use that exact commit path so a player and
 * the original sharing its template can both be selected in one match. */
void sub_00069440(void) {
    if (g_ecx!=pick.scene || !pick.scene) {sub_00069440_gen();return;}
    uint32_t rows[4],old[4],other[4];
    for (unsigned s=0;s<pick.view.sides;s++) {
        unsigned id=pick.view.id[s];
        rows[s]=custom(id)?side(s):0;
        if (!rows[s]) continue;
        old[s]=read32(rows[s]+CURSOR);
        other[s]=read32(rows[s]+INDIRECT);
        write32(rows[s]+INDIRECT,pick.extra[id-16]);
        write32(rows[s]+CURSOR,17);
    }
    sub_00069440_gen();
    for (unsigned s=0;s<pick.view.sides;s++) if (rows[s]) {
        if (read32(rows[s]+CURSOR)==17) write32(rows[s]+CURSOR,old[s]);
        write32(rows[s]+INDIRECT,other[s]);
    }
}

/* Already decoded title actions, independent of physical button family. */
void sub_00068B20(void) {
    unsigned s=read32(g_esp+4), action=read32(g_esp+8);
    if (!pick.scene || g_ecx!=pick.scene || s>=pick.view.sides) { sub_00068B20_gen(); return; }
    unsigned id=pick.view.id[s];
    pick.view.focus[s/(pick.view.sides/2)]=s;
    // The title's horizontal change paths perform the sound and move the
    // original cursor to the slot resolved by sub_000680B0 above.
    if (action==3 || action==4) {
        write32(g_esp+8,action-2);
    } else if (action==13 || action==14) {
        pick.view.category=(pick.view.category+(action==13?3:1))%4;
    } else if (action==5 || action==11) {
        if (id==PC_CUSTOM) {
            if (pick.view.mask) pick.jump=(int)pick.view.roster[19];
            write32(g_esp+8,pick.jump>=0?2:7);
        } else if (id==PC_RANDOM) {
            // Preview the draw in the same list before the user commits.
            // Include added athletes but never draw an action.
            pick.seed=1664525u*pick.seed+1013904223u;
            unsigned i=(unsigned)(((uint64_t)pick.seed*(pick.view.count-3))>>32);
            pick.jump=(int)pick.view.roster[i<16?i:i+3];
            write32(g_esp+8,2);
        }
    }
    if (getenv("TOPSPIN_SCENE_TRACE"))
        fprintf(stderr,"[SELECTOR] action=%u side=%u id=%u attribute=%u\n",action,s,id,pick.view.category);
    sub_00068B20_gen();
    pick.jump=-1;
}

void menu_selector_update(uint32_t scene, int modal, int faceoff) {
    if (!enabled()) return;
    if (faceoff && !modal) {
        /* The old scene's pointers may have been destroyed already. */
        pc_selector_faceoff();
        return;
    }
    if (!pick.scene || pick.scene!=scene || modal || read32(scene+SIDES)!=pick.view.sides) {
        pc_selector_publish(NULL);
        return;
    }
    for (unsigned s=0;s<pick.view.sides;s++) {
        uint32_t mode=read32(side(s)+MODE);
        if (mode==1 || mode==2) {pc_selector_publish(NULL); return;}
        pick.view.locked[s]=mode==3;
        if (pick.view.sides==4 && mode==0 && read32(side(s^1)+MODE)==3)
            pick.view.focus[s/2]=s;
    }
    pc_selector_publish(&pick.view);
}

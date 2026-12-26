/* The producer side of a replay ball, with its own memory and command
 * marks. No title, window or renderer. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char memory[0x420000];
ptrdiff_t g_xbox_mem_offset;
size_t g_xbox_total_ram = sizeof memory;
size_t xbox_GetMappedSize(void) { return sizeof memory; }
void (*topspin_draw_observer)(TopspinDrawEvent,uint32_t,uint32_t);
static PcFrameTag last;
void pc_frame_tag_init(PcFrameTag *t) { *t = (PcFrameTag){.version=PC_FRAME_TAG_VERSION}; }
int pc_frame_tag_mark(uint32_t at, const PcFrameTag *t) { (void)at; last=*t; return 1; }
int pc_frame_sequence_begin(const PcFrameTag *t) { return !!t; }
void pc_frame_sequence_end(uint32_t sequence, uint32_t update) { (void)sequence; (void)update; }
void pc_frame_hold(uint32_t update) { (void)update; }
static void put(unsigned p, uint32_t value) { memcpy(memory+p,&value,sizeof value); }
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void)
{
    enum { app=0x10000, replay=0x18000, rec=0x19000, wipe=0x1a000, owner=0x1b000,
           model=0x1c000, esp=0x1d000, players=0x1e000, renderer=0x20000,
           options=0x21000, shade=((players-4)&~15u)-0x12c };
    const float world[4][4]={{1},{0,1},{0,0,1},{150,0,-3,1}};
    const float camera[4][4]={{1},{0,1},{0,0,1,1},{0,0,990,1000}};
    const float clip[4][4]={{1},{0,1},{0,0,1,1},{150,0,987,997}};
    PcReplayBall copy;
    g_xbox_mem_offset=(ptrdiff_t)(uintptr_t)memory;
#ifdef _WIN32
    _putenv("TOPSPIN_INTERP=1");
    _putenv("TOPSPIN_INTERP_REPLAY=1");
#else
    setenv("TOPSPIN_INTERP","1",1);
    setenv("TOPSPIN_INTERP_REPLAY","1",1);
#endif
    topspin_motion_connect(0);
    put(app,0x2366fc); put(app+0x6408,owner); put(app+0x6418,replay); put(app+0x6400,wipe);
    put(wipe,0x244f18); put(owner,0x236940); put(owner+0x10,app+0x144); put(owner+0x24,model);
    put(replay,0x237c1c); put(replay+0x10,app+0x144); put(replay+0xe8,rec);
    put(replay+0xec,2); put(replay+0xf4,2); put(rec+0x12,0x400); put(rec+0x54+0x12,0x400);
    put(app+0x144,1); put(model,0x222b9c); put(model+0x11c,2);
    memcpy(memory+app+0x148,world[3],12); memcpy(memory+model+0x130,world[3],12);
    memcpy(memory+model+0x170,world,sizeof world);
    put(model+0x134,0x80000000u); /* negative zero after copying the position */
    memcpy(memory+0x30c290,world,sizeof world);
    memcpy(memory+0x30c250,camera,sizeof camera); memcpy(memory+0x30c2d0,clip,sizeof clip);
    put(0x30c148,renderer); put(0x30c150,options);
    /* The upload pointers still refer to the last pass at mesh entry. */
    put(0x25049c,0x30c350); put(0x2504a0,0x30c310);
    put(players,0xea941); put(players+12,0xeb664); put(esp,0x6bc4c);
    put(esp+0x30,0x6bcd2); put(esp+0x3c,0x6b9fc); put(esp+0x40,model+0x170);
    put(esp+0x44,owner); put(esp+0x48,0xf213d); put(esp+0x90,0xea98e);
    topspin_motion_update(app);
    REQUIRE(topspin_motion_begin(PC_TAG_PHASE_REPLAY,app));
    topspin_motion_sample(replay,0,1);
    topspin_motion_render_begin(app,PC_TAG_PHASE_REPLAY,PC_TAG_WHOLE);
    topspin_motion_actors(owner,players,1);
    topspin_motion_actors(owner,players,0);
    REQUIRE(last.pass==PC_TAG_PASS_SCENE);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    const PcFrameTag original=last;
    REQUIRE(last.pass==PC_TAG_PASS_BALL && topspin_motion_ball(&last,&copy) &&
            !memcmp(copy.world,world,sizeof world) && !memcmp(copy.camera,camera,sizeof camera) &&
            !memcmp(copy.clip,clip,sizeof clip));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    REQUIRE(last.pass==PC_TAG_PASS_SCENE && !(last.valid & PC_TAG_HAS_ACTOR));
    put(renderer+0x6c,1);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_HELD);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(renderer+0x6c,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL && topspin_motion_ball(&last,&copy) && !memcmp(copy.clip,clip,sizeof clip));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(esp+0x48,0xf31c3);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_SCENE);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    memcpy(memory+shade,memory+esp,0x4c);
    put(shade+0x44,renderer+0x110); put(shade+0x78,owner);
    put(players,0xea9c2); put(0x236958,0xf2bd0);
    put(renderer+0x6c,1);
    put(renderer+0xd0,0x3f800000); put(renderer+0xf8,0x3f800000); put(renderer+0x10c,0x3f800000);
    put(renderer+0x104,0x40000000);
    memcpy(memory+0x30c310,camera,sizeof camera); memcpy(memory+0x30c350,clip,sizeof clip);
    put(0x30c324,0); put(0x30c364,0); put(0x30c344,0x40000000); put(0x30c384,0x40000000);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,shade);
    const PcFrameTag shadow=last;
    REQUIRE(last.pass==PC_TAG_PASS_BALL_SHADOW && topspin_motion_ball(&last,&copy) &&
            copy.ground==2 && copy.camera[1][1]==0 && copy.clip[3][1]==2);
    REQUIRE(topspin_motion_ball(&original,&copy) && copy.camera[1][1]==1 && copy.ground==0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(options+0x64,1);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,shade);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_SHADOW_HELD);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(renderer+0x6c,0);
    /* F2430 reuses the call slot. The most recent points straddle the
     * end of the ring. The depth order is opposite to increasing age. */
    enum { fx=0x22000, trail=0x23000, copies=0x23100, ring=0x24000,
           ordered=0x30d1c8, sp=((players-0x38)&~7u)-0x8c };
    put(owner+0x28,fx); put(owner+0x2c,trail); put(model+0x11c,0);
    put(fx,0x222b9c); put(fx+0x11c,2); put(players,0xea9d8); put(0x236954,0xf2430);
    put(trail,copies); put(trail+0x10,PC_TRAIL_RING); put(trail+0x14,ring); put(trail+0x18,1);
    put(copies,0x243074); put(0x243078,0x135030); put(copies+4,fx);
    put(copies+8,PC_BALL_TRAILS); put(copies+12,3);
    put(players-0x34,0x1343b1); put(players-0x30,trail+0x10); put(players-0x2c,0xf2313);
    put(sp,0x6bc97); put(sp+0x30,0x6bcd2); put(sp+0x3c,0x6b9fc);
    put(sp+0x40,fx+0x170); put(sp+0x44,copies); put(sp+0x48,0x13529a);
    PcBallPath expected={.head=1};
    for (unsigned i=0; i<PC_TRAIL_SAMPLES; ++i) {
        expected.xyz[i][0]=150.0f-30.0f*i;
        expected.xyz[i][2]=-3;
        memcpy(memory+ring+12*((PC_TRAIL_RING+1-i)%PC_TRAIL_RING),expected.xyz[i],12);
    }
    PcFrameTag first_copy={0};
    for (unsigned i=0; i<PC_BALL_TRAILS; ++i) {
        const float xyz[3]={90.0f+6.0f*i,0,-3};
        put(sp+0x34,i); put(sp+0x18,ordered+12*i);
        memcpy(memory+ordered+12*i,xyz,12);
        memcpy(memory+fx+0x130,xyz,12); put(fx+0x134,0x80000000u);
        memcpy(memory+fx+0x170,world,sizeof world); memcpy(memory+fx+0x1a0,xyz,12);
        memcpy(memory+0x30c290,memory+fx+0x170,sizeof world);
        memcpy(memory+0x30c300,xyz,4);
        topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,sp);
        if (!i) first_copy=last;
        REQUIRE(last.pass==PC_TAG_PASS_BALL_TRAIL+i && topspin_motion_ball(&last,&copy));
        REQUIRE(!memcmp(&copy.path,&expected,sizeof expected) && !memcmp(copy.world[3],xyz,12) &&
                !memcmp(copy.camera,camera,sizeof camera) && copy.clip[3][0]==xyz[0]);
        topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
        REQUIRE(last.pass==PC_TAG_PASS_SCENE);
    }
    /* Keep a recognizable but unconfirmed copy out of the general
     * scene, without publishing over any confirmed pose. */
    const struct { uint32_t at, value; } bad[]={
        {sp+0x34,PC_BALL_TRAILS}, {sp+0x18,ordered}, {sp+0x44,owner}, {sp+0x48,0xf213d},
        {players-0x30,trail}, {0x236954,0xf2bd0}, {0x243078,0x135550}, {copies+4,model}, {owner+0x24,fx},
        {copies+8,9}, {copies+12,2}, {trail+0x1c,1}, {trail+0x1c,2},
        {trail+0x10,PC_TRAIL_RING-1}, {trail+0x18,PC_TRAIL_RING}, {trail+0x14,sizeof memory-8},
        {ring+12,0}, {ring,0x7f800000}, {ordered+12*(PC_BALL_TRAILS-1),0}, {fx+0x1a0,0}, {0x30c290,0}
    };
    for (unsigned i=0; i<sizeof bad/sizeof *bad; ++i) {
        uint32_t saved;
        memcpy(&saved,memory+bad[i].at,4);
        put(bad[i].at,bad[i].value);
        topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,sp);
        REQUIRE(last.pass==PC_TAG_PASS_BALL_TRAIL_HELD && !topspin_motion_ball(&last,&copy));
        topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
        REQUIRE(last.pass==PC_TAG_PASS_SCENE);
        put(bad[i].at,saved);
    }
    REQUIRE(topspin_motion_ball(&first_copy,&copy) && copy.world[3][0]==90 &&
            !memcmp(&copy.path,&expected,sizeof expected));
    REQUIRE(topspin_motion_ball(&shadow,&copy) && copy.ground==2 && !copy.path.head);
    REQUIRE(topspin_motion_ball(&original,&copy) && !memcmp(copy.world,world,sizeof world) && !copy.path.head);
    put(model+0x11c,2);
    memcpy(memory+0x30c290,world,sizeof world); memcpy(memory+0x30c2d0,clip,sizeof clip);
    put(esp+0x48,0xf213d); put(rec+0x54+0x12,0);
    topspin_motion_sample(replay,0,1);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_HELD && !topspin_motion_ball(&last,&copy));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    topspin_motion_sample(replay,0,0);
    put(model+0x130,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_HELD);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    memcpy(memory+model+0x130,world[3],12); put(model+0x170,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_HELD && topspin_motion_ball(&original,&copy));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(0x30c290,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,esp);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_HELD && !topspin_motion_ball(&original,&copy));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);

    /* The nearest player's projector uses the trail model too. Exercise
     * the second sorted light of a doubles player on a fresh update. */
    enum { aligned=(players-4)&~15u, frame=aligned-0xe0, lit=aligned-0x1a8,
           manager=0x27000, lights=0x28000, entry=owner+0x50+0xb0+0x58 };
    const float root[3]={10,2,3}, source[3]={14,12,5}, direction[3]={4,10,2};
    const float plane[4][4]={{10},{-4,0,-2},{0,0,10},{0,0,0,10}};
    const float projected[4][4]={{10},{-4,0,-2,-2},{0,0,10,10},{0,0,9900,10000}};
    const float product[4][4]={{10},{-4,0,-2,-2},{0,0,10,10},{1500,0,9870,9970}};
    put(0x41346c,2); put(entry,manager); memcpy(memory+manager+0x10,root,12);
    put(0x222b9c+0x14,0x6bca0); put(0x222b9c+0x18,0x6b9e0);
    put(model+0x11c,0); put(fx+0x11c,2); memory[owner+0x31]=1;
    memcpy(memory+model+0x170,world,sizeof world); memcpy(memory+fx+0x170,world,sizeof world);
    memcpy(memory+fx+0x130,world[3],12); memcpy(memory+0x30c290,world,sizeof world);
    put(options+0x64,0); put(renderer+0x6c,1);
    put(owner+0x1a0,2); put(owner+0x1a4,lights);
    memcpy(memory+lights+28,source,12); memcpy(memory+lights+40,direction,12);
    memcpy(memory+renderer+0x110,direction,12); memcpy(memory+renderer+0xd0,plane,sizeof plane);
    memcpy(memory+0x30c310,projected,sizeof projected); memcpy(memory+0x30c350,product,sizeof product);
    put(players,0xea941); put(0x236958,0xf2bd0);
    topspin_motion_update(app);
    topspin_motion_sample(replay,0,0);
    topspin_motion_render_begin(app,PC_TAG_PHASE_REPLAY,PC_TAG_WHOLE);
    topspin_motion_actors(owner,players,1); topspin_motion_actors(owner,players,0);
    put(players,0xea9c2);
    put(frame-8,0xf2f5f); put(frame-4,fx); put(frame+0x2c,owner);
    put(frame+0x54,1); put(frame+0x28,1); put(frame+0x50,1); put(frame+0x20,1);
    put(lit,0x6bc74); put(lit+0x30,0x6bcd2); put(lit+0x3c,0x6b9fc); put(lit+0x40,fx+0x170);
    put(lit+0x44,renderer+0xd0); put(lit+0x48,0x146b54); put(lit+0x68,owner+0x19c);
    put(lit+0x5c,28); put(lit+0x60,1); put(lit+0x64,lights+28);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,lit);
    const PcFrameTag cast=last;
    REQUIRE(last.pass==PC_TAG_PASS_BALL_CAST+1 && topspin_motion_ball(&last,&copy));
    REQUIRE(copy.light.actor==4 && copy.light.tracks==2 && copy.light.count==2 &&
            !memcmp(copy.light.source,source,12) && !memcmp(copy.light.player,root,12) &&
            !memcmp(copy.light.direction,direction,12) && !memcmp(copy.clip,product,sizeof product));
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    const struct { uint32_t at, value; } invalid[]={
        {lit+0x5c,0}, {lit+0x60,2}, {lit+0x64,lights}, {lit+0x68,owner},
        {frame-8,0xf31c3}, {frame-4,model}, {frame+0x2c,manager}, {frame+0x54,0}, {frame+0x50,0},
        {0x41346c,1}, {entry,sizeof memory-4}, {owner+0x1a4,sizeof memory-12},
        {0x222b9c+0x18,0}, {owner+0x1a0,0}, {owner+0x1a0,PC_BALL_LIGHTS+1},
        {fx+0x130,0}, {fx+0x1a0,0}, {model+0x130,0}, {renderer+0x6c,0}, {options+0x64,1},
        {renderer+0xe0,0}, {renderer+0xe8,0}, {renderer+0x110,0}, {lights+28,0x7f800000}
    };
    for (unsigned i=0; i<sizeof invalid/sizeof *invalid; ++i) {
        uint32_t saved;
        memcpy(&saved,memory+invalid[i].at,4);
        put(invalid[i].at,invalid[i].value);
        topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,lit);
        REQUIRE(last.pass==PC_TAG_PASS_BALL_CAST_HELD && !topspin_motion_ball(&last,&copy));
        topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
        put(invalid[i].at,saved);
    }
    REQUIRE(topspin_motion_ball(&cast,&copy) && copy.light.actor==4);
    /* 1469B1 has no light list. Its inherited projection needs an
     * independent vertical-plane check. The previous oblique one fails. */
    enum { simple=aligned-0x19c };
    memmove(memory+simple,memory+lit,0x44);
    put(simple+0x44,entry); put(simple+0x48,0x1469b1); put(simple+0x5c,owner+0x19c);
    put(owner+0x1a0,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,simple);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_CAST_HELD);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    const float vertical[4][4]={{1},{0},{0,0,1},{0,0,0,1}};
    memcpy(memory+renderer+0xd0,vertical,sizeof vertical);
    memcpy(memory+0x30c310,camera,sizeof camera); memcpy(memory+0x30c350,clip,sizeof clip);
    put(0x30c324,0); put(0x30c364,0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,fx+4,simple);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_CAST && topspin_motion_ball(&last,&copy) &&
            copy.light.actor==4 && !copy.light.count && !copy.ground);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    /* The list can be much longer than the set of tracked cameras. */
    enum { director=0x33000, list=0x34000 };
    put(app+0x499c,director); put(director,0x236774); put(director+4,app);
    put(director+0x2c,64); put(director+0x30,list);
    const unsigned places[]={0,4,5,31,63};
    for (unsigned i=0; i<sizeof places/sizeof *places; ++i) {
        const unsigned place=places[i], entry=list+place*0xa0;
        put(entry,0x101);
        put(esp,0xf0527); topspin_motion_view(esp,entry);
        put(esp,0xf0716); topspin_motion_view(esp,entry);
        if (place < 5) REQUIRE((last.valid & PC_TAG_HAS_VIEW) && last.view == place+1);
        else REQUIRE(!(last.valid & PC_TAG_HAS_VIEW));
    }
    put(esp,0xf07a2); topspin_motion_view(esp,0);
    REQUIRE((last.valid & PC_TAG_HAS_VIEW) && !last.view && last.pass==PC_TAG_PASS_OVERLAY);
    puts("replay ball marks and samples ok");
    return 0;
}

/* The producer side of a replay ball, with its own memory and command
 * marks. No title, window or renderer. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char memory[0x310000];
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
    REQUIRE(last.pass==PC_TAG_PASS_BALL_SHADOW && topspin_motion_ball(&last,&copy) &&
            copy.ground==2 && copy.camera[1][1]==0 && copy.clip[3][1]==2);
    REQUIRE(topspin_motion_ball(&original,&copy) && copy.camera[1][1]==1 && copy.ground==0);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(options+0x64,1);
    topspin_draw_observer(TOPSPIN_DRAW_MESH,model+4,shade);
    REQUIRE(last.pass==PC_TAG_PASS_BALL_SHADOW_HELD);
    topspin_draw_observer(TOPSPIN_DRAW_MESH_END,0,0);
    put(renderer+0x6c,0);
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
    puts("replay ball marks and samples ok");
    return 0;
}

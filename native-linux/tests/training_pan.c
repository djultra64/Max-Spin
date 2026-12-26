/* CPU only. Synthetic Training command boundaries, no renderer. djultra64. */
#include "training_pan.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static unsigned char memory[0x405ba8];
ptrdiff_t g_xbox_mem_offset;
size_t g_xbox_total_ram = sizeof memory;
size_t xbox_GetMappedSize(void) { return sizeof memory; }
static void put(uint32_t p, uint32_t v) { memcpy(memory + p, &v, sizeof v); }
static PcFrameTag worker = {.version=PC_FRAME_TAG_VERSION, .valid=PC_TAG_HAS_WORKER,
                            .image=PC_IMAGE_TRAINING}, last;
static uint32_t at, jump, reset, closed, tail;
static unsigned marks;
void pc_frame_tag_init(PcFrameTag *t) { *t = worker; }
int pc_frame_tag_mark(uint32_t p, const PcFrameTag *t)
{
    ++marks; at = p; last = *t;
    return 1;
}
void pc_frame_tag_wrap(uint32_t p, uint32_t start) { jump = p; reset = start; }
int pc_frame_sequence_begin(const PcFrameTag *t) { return t->sequence != 0; }
void pc_frame_sequence_end(uint32_t seq, uint32_t update) { closed = seq; tail = update; }

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

enum {
    app=0x10000, renderer=0x17000, arena=0x18000, wipe=0x19000, sp=0x1a000, dev=0x1c5550,
    outer=0x20000, manager=0x22000, engine=manager+0x10, entry=manager+0x10f0,
    group=0x24000, groups=0x25000, shot=0x26000, camera=0x27000, view=0x28000,
    players=0x29000, man=players+0x34, body=0x2a000, menu=0x2b000, movie=0x2c000,
    sides=0x30000, side=0x31000, lights=0x32000, projector=players+0x19c,
    s=0x34000, visit=s-0x10, cast=((visit-4)&~15)-0xe4, light=cast-0x78
};

static void result_objects(void)
{
    put(0x312890, outer); put(0x3eb154, app); put(0x313224, app+0x120);
    put(renderer, 0x22e42c); put(renderer+0xc70, outer);
    put(outer, 0x22f164); put(outer+4, renderer); put(outer+0x174, app);
    put(app+0x6408, players); put(app+0x6414, manager); put(app+0x6418, movie);
    put(app+0x6424, menu); put(menu, 0x232390); put(app+0x499c, view); put(view, 0x232dcc);
    put(0x1c54ac, 2); memory[app+0x11c] = 1;
    put(manager, 0x2330f0); put(manager+4, 0x2330ec); put(manager+0x10b0, app+0x120);
    put(manager+0x10c4, movie); memory[manager+0x10b4] = memory[manager+0x10b5] = 1;
    memory[manager+0x11ec] = 1; put(manager+0x11f0, 2);
    put(manager+0x11e0, 1); put(manager+0x11e4, 2);
    put(entry, 1); put(entry+8, UINT32_MAX); memory[entry+12] = 1;
    put(engine, 0x24ff70); put(engine+0xbc, app); put(engine+0x70, group);
    put(engine+0x8c, groups); put(groups+4*0x16, group); put(groups+4*0x17, group);
    put(group, 0x24fcec); memory[group+4] = memory[group+0x10] = 1; put(group+8, UINT32_MAX);
    put(engine+0x78, shot); put(engine+0x7c, shot); put(engine+0x80, 1);
    put(shot, 0x24fc60); put(shot+0x14, engine); put(shot+8, 5);
    memory[shot+4] = memory[shot+0x10] = memory[shot+0x160] = 1;
    put(engine+0xb8, camera); put(camera, 0x24fcd4); put(camera+8, engine+0x2f0);
    put(camera+0x14, engine);
    put(players, 0x232d50); put(players+0x10, app+0x144); put(players+0x18, app);
    put(0x232d60, 0x42fe0); put(0x232d64, 0x441d0); put(0x232d68, 0x439e0);
    put(0x405ba4, 1); put(app+0x144+0x48, sides); put(sides+4, side); memory[side] = 1;
    put(man, 0x237104); put(man+0x1c, body); put(projector+4, 1); put(projector+8, lights);
    put(lights, 0x3f800000);
}

static void advance(uint32_t id, unsigned n, unsigned delta)
{
    put(entry+4, id); put(engine+0x74, id);
    put(group+12, n+10); put(shot+12, n);
    put(s, 0x1e159); put(s+8, renderer); put(s+16, 0x128c4);
    topspin_training_result_tick(app, s, 0x21074);
    put(s-0x40, app+0x120); put(s-0x1c, 0x493af); put(s-0x18, entry);
    put(s-0x14, app); put(s-0x10, 0x4122e); put(s-12, app); put(s-8, 0x4140b); put(s-4, outer);
    topspin_training_result_before(manager, entry, engine, s-0x40);
    put(group+12, n+11); put(shot+12, n+delta);
    topspin_training_result_after(manager, entry, s-0x3c);
    topspin_training_result_ready(renderer, s+0x14, 0);
    put(s+4, 0x1903b); put(s+8, 0x632a4); put(s+12, renderer); put(s+16, 0x128d0);
    topspin_training_result_frame(app, s+4, 0x21084);
    put(s-4, 0x3f304); put(s, renderer);
    topspin_training_result_scene(app, s-4);
}

static int result_picture(uint32_t id, unsigned n, int changed_light)
{
    advance(id, n, 1);
    const PcFrameTag scene = last;
    REQUIRE(pc_frame_training_draw(&last) && last.phase == PC_TAG_PHASE_REACTION);
    REQUIRE(last.pass == PC_TAG_PASS_SCENE && last.shot == 1 && !(last.valid & PC_TAG_HAS_ACTOR));
    REQUIRE(!!(last.flags & PC_TAG_DISCONTINUITY) == (n == 1));
    put(visit, 0x3e551); put(visit+8, app);
    topspin_training_result_actor(man+0x1c, man, visit-0x34, 0x43188);
    REQUIRE(pc_frame_training_draw(&last) && last.pass == PC_TAG_PASS_TRAINING_MODEL && last.actor == 1);
    topspin_training_result_restore(0x43188);
    REQUIRE(!memcmp(&last, &scene, sizeof last));
    put(visit, 0x3e5e8); put(cast, body);
    topspin_training_result_actor(man+0x1c, projector, cast, 0x4446e);
    REQUIRE(pc_frame_training_draw(&last) && last.pass == PC_TAG_PASS_TRAINING_CAST && last.actor == 1);
    put(light+0x74, 0x4446e); put(light+0x18, lights); put(light+0x1c, projector);
    if (changed_light) put(lights, 0x40000000);
    topspin_training_result_light(light);
    if (!changed_light) REQUIRE(last.pass == PC_TAG_PASS_TRAINING_CAST+1 && last.actor == 1);
    topspin_training_result_restore(0x4446e);
    topspin_training_result_overlay(app, s-12);
    if (changed_light) REQUIRE(!last.phase && closed == scene.sequence);
    else REQUIRE(last.pass == PC_TAG_PASS_OVERLAY && !(last.valid & PC_TAG_HAS_ACTOR));
    topspin_training_result_end(app, s);
    REQUIRE(!last.phase && last.update == scene.update);
    if (n == 3) REQUIRE(closed == scene.sequence && tail == scene.update);
    return 0;
}

static int results(void)
{
    result_objects();
    const unsigned start = marks;
    advance(0x16, 1, 1);
    REQUIRE(marks == start);                          /* Pan only */
    REQUIRE(topspin_training_init(2));
    topspin_training_enter(app, sp+12, 0x210a5);
    topspin_training_leave();
    memory[menu+4] = 1;
    advance(0x16, 1, 1);
    memory[menu+4] = 0;
    memory[view+0xac] = 1;
    advance(0x16, 1, 1);
    memory[view+0xac] = 0;
    advance(0x18, 1, 1);
    REQUIRE(marks == start);
    advance(0x16, 1, 0);
    REQUIRE(!last.phase);                             /* only one clock moved */
    for (unsigned i = 1; i <= 3; ++i) REQUIRE(!result_picture(0x16, i, 0));
    const unsigned frozen = marks;
    advance(0x16, 4, 0);
    REQUIRE(marks == frozen);
    REQUIRE(!result_picture(0x17, 1, 0));
    REQUIRE(!result_picture(0x17, 2, 1));             /* light order changed */
    return 0;
}

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    put(0x313220, app); put(0x232b38, 0x40cf0); put(app, 0x232b2c); put(app+0x110, 0x232b28);
    put(app+4, renderer); put(app+0x6348, 0x24f14c); put(app+0x6404, arena); put(arena, 0x234218);
    put(app+0x6400, wipe); put(wipe, 0x236f8c); memory[app+0xfc] = 1;
    put(0x1c54ac, 0x80000002u); put(0x1c5548, dev); put(dev, 0x80020000u);
    put(sp+4, app); put(sp+8, 0x40f22); put(sp+12, 0x1c180);
    REQUIRE(!topspin_training_init(1));
    worker.generation = 3;
    worker.image = PC_IMAGE_GAME;
    REQUIRE(!topspin_training_init(1));
    worker.image = PC_IMAGE_TRAINING;
    REQUIRE(!topspin_training_init(0) && topspin_training_init(1));
    topspin_training_enter(app, sp+12, 0x21080);
    topspin_training_step(app, 0x40eba);
    REQUIRE(!marks);
    topspin_training_enter(app, sp+12, 0x210a5);
    topspin_training_leave();                 /* Synchronous load, no pan. */
    topspin_training_step(app, 0x40eba);
    REQUIRE(!marks);

    topspin_training_enter(app, sp+12, 0x210a5);
    topspin_training_step(app, 0x1e14a);      /* The lesson also calls this camera. */
    REQUIRE(!marks);
    for (unsigned i = 1; i <= 3; ++i) {
        if (i == 3) put(sp+8, 0x41018);
        topspin_training_step(app, i == 3 ? 0x40fdf : 0x40eba);
        REQUIRE(last.update == i && last.valid == (PC_TAG_HAS_WORKER | PC_TAG_HAS_UPDATE));
        put(dev, 0x80020000u + 16*i);
        topspin_training_scene(app, renderer, sp);
        REQUIRE(at == 0x80020000u + 16*i && last.update == i && last.sequence == (i == 3 ? 2u : 1u));
        REQUIRE(last.phase == (i == 3 ? PC_TAG_PHASE_INPUT_WAIT : PC_TAG_PHASE_LOAD));
        REQUIRE(last.valid == (PC_TAG_HAS_WORKER | PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE |
                               PC_TAG_HAS_UPDATE | PC_TAG_HAS_VIEW | PC_TAG_HAS_VIEW_COUNT | PC_TAG_HAS_PASS));
        REQUIRE(last.flags == (PC_TAG_WHOLE | (i == 2 ? 0 : PC_TAG_DISCONTINUITY)));
        REQUIRE(last.pass == PC_TAG_PASS_SCENE && !last.view && last.view_count == 1);
        PcFrameTag expected = last;
        expected.pass = PC_TAG_PASS_OVERLAY;
        put(dev, at+4);
        topspin_training_overlay(app);
        REQUIRE(!memcmp(&last, &expected, sizeof last));
        put(dev, at+4);
        topspin_training_end(app);
        REQUIRE(last.update == i && !last.phase && !last.pass && !last.flags);
    }
    REQUIRE(marks == 12 && closed == 1 && tail == 2);
    topspin_training_wrap(0x80020040u, 0x80020000u);
    REQUIRE(jump == 0x80020040u && reset == 0x80020000u);
    put(dev, reset);
    memory[wipe+0x240] = 1;
    topspin_training_step(app, 0x40fdf);
    topspin_training_scene(app, renderer, sp);
    REQUIRE(!last.phase && closed == 2 && tail == 3);
    memory[wipe+0x240] = 0;
    topspin_training_step(app, 0x40fdf);
    topspin_training_scene(app, renderer, sp);
    REQUIRE(last.update == 5 && last.sequence == 3 && (last.flags & PC_TAG_DISCONTINUITY));
    put(dev, 0x80000002u);                    /* Never fall back to MARK_NEXT. */
    topspin_training_overlay(app);
    REQUIRE(marks == 15);
    put(dev, 0x80020010u);
    topspin_training_end(app);
    REQUIRE(marks == 16 && !last.phase && at == 0x80020010u);
    topspin_training_leave();
    return results();
}

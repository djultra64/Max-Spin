/* CPU only. Synthetic Training command boundaries, no renderer. djultra64. */
#include "training_pan.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static unsigned char memory[0x313224];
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

int main(void)
{
    enum { app=0x10000, renderer=0x17000, arena=0x18000, wipe=0x19000, sp=0x1a000, dev=0x1c5550 };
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
    return 0;
}

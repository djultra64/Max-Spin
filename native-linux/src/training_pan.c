/* Original steps of the USA Training fly-over and lesson result. Read-only guest access. djultra64. */
#include "training_pan.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"

#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
extern size_t g_xbox_total_ram;
extern size_t xbox_GetMappedSize(void);

enum { IDLE, CAMERA, SCENE, OVERLAY, TICK, ADVANCING, ADVANCED, UPDATED, DRAWING };
/* Only the first verified 40CF0 entry can claim this worker. The
 * thread that started the title need not run the match loop. */
static _Atomic int ready;
static atomic_flag claimed = ATOMIC_FLAG_INIT;
static _Thread_local struct {
    PcFrameTag worker, tag;
    uint32_t app, serial, sequences, phase;
    int stage, tracked, named, adaptive;
    unsigned load, wait, complete, lost;
} pan;

static int ram(uint32_t p, uint32_t bytes)
{
    const uint64_t end = (uint64_t)p + bytes;
    return p >= 0x10000 && !(p & 3) && end <= g_xbox_total_ram && end <= xbox_GetMappedSize();
}

static const uint8_t *address(uint32_t p)
{
    return (const uint8_t *)((uintptr_t)g_xbox_mem_offset + p);
}

static uint32_t word(uint32_t p)
{
    uint32_t v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static int application(uint32_t app)
{
    return ram(app, 0x6480) && ram(0x313220, 4) && word(0x313220) == app &&
           word(app) == 0x232b2c && word(0x232b38) == 0x40cf0 && word(app + 0x110) == 0x232b28;
}

static int stadium(uint32_t app)
{
    if (!application(app) || !*address(app + 0xfc) || word(0x1c54ac) != 0x80000002u) return 0;
    const uint32_t arena = word(app + 0x6404), wipe = word(app + 0x6400);
    return word(app + 0x6348) == 0x24f14c && ram(arena, 4) && word(arena) == 0x234218 &&
           ram(wipe, 0x241) && word(wipe) == 0x236f8c && !*address(wipe + 0x240);
}

/* The command owner checks the allocation and epoch. Never guess a boundary
 * at the next PUT, which could include both the stadium and its overlay. */
static uint32_t cursor(void)
{
    const uint32_t device = ram(0x1c5548, 4) ? word(0x1c5548) : 0;
    const uint32_t at = ram(device, 4) ? word(device) : 0;
    const uint32_t offset = at & 0x7fffffffu;
    return offset && offset < 0x04000000u && !(offset & 3) ? at : 0;
}

static int mark(uint32_t at, const PcFrameTag *tag)
{
    if (at && pc_frame_tag_mark(at, tag)) {
        pan.named = (tag->valid & PC_TAG_HAS_PHASE) != 0;
        return 1;
    }
    ++pan.lost;
    return 0;
}

static int neutral(void)
{
    PcFrameTag tag = pan.worker;
    tag.valid |= PC_TAG_HAS_UPDATE;
    tag.update = pan.serial;
    return mark(cursor(), &tag);
}

static void close_sequence(void)
{
    if (pan.tracked) pc_frame_sequence_end(pan.tag.sequence, pan.tag.update);
    pan.tracked = 0;
    pan.tag.sequence = 0;
    pan.stage = IDLE;
}

/* A failed boundary breaks continuity. A named range remains outstanding
 * until the producer can place an exact neutral mark again. */
static void cut(void)
{
    if (pan.named) neutral();
    close_sequence();
}

static void finish_result(void);

int topspin_training_init(int mode)
{
    PcFrameTag worker;
    if (mode != 1 && mode != 2) return 0;
    pc_frame_tag_init(&worker);
    if (worker.version != PC_FRAME_TAG_VERSION || !(worker.valid & PC_TAG_HAS_WORKER) ||
        !worker.generation || worker.image != PC_IMAGE_TRAINING) return 0;
    atomic_store_explicit(&ready, mode, memory_order_release);
    return 1;
}

void topspin_training_enter(uint32_t app, uint32_t esp, uint32_t site)
{
    const int mode = atomic_load_explicit(&ready, memory_order_acquire);
    if (!mode) return;
    if (pan.app) {
        topspin_training_leave();
        return;
    }
    if (site != 0x210a5 || !ram(esp, 4) || word(esp) != 0x1c180 || !application(app)) return;
    if (!pan.worker.generation) {
        if (atomic_flag_test_and_set_explicit(&claimed, memory_order_acquire)) return;
        pc_frame_tag_init(&pan.worker);
    }
    finish_result();
    pan.adaptive = mode == 2;
    pan.app = app;
    pan.phase = 0;
    pan.load = pan.wait = pan.complete = pan.lost = 0;
}

static void begin_step(int stage)
{
    if (!++pan.serial) {
        close_sequence();
        pan.serial = 1;
    }
    if (neutral()) pan.stage = stage;
    else close_sequence();
}

void topspin_training_step(uint32_t app, uint32_t camera_return)
{
    if (!pan.app) return;
    const uint32_t phase = camera_return == 0x40eba ? PC_TAG_PHASE_LOAD :
                           camera_return == 0x40fdf ? PC_TAG_PHASE_INPUT_WAIT : 0;
    if (app != pan.app || !phase || (phase == PC_TAG_PHASE_LOAD && pan.wait)) {
        cut();
        return;
    }
    if (pan.stage != IDLE || pan.phase != phase) cut();
    pan.phase = phase;
    if (phase == PC_TAG_PHASE_LOAD) ++pan.load;
    else ++pan.wait;
    begin_step(CAMERA);
}

static void begin_scene(void)
{
    PcFrameTag tag = pan.worker;
    tag.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE |
                 PC_TAG_HAS_VIEW | PC_TAG_HAS_VIEW_COUNT | PC_TAG_HAS_PASS;
    tag.flags = PC_TAG_WHOLE;
    tag.phase = pan.phase;
    tag.update = pan.serial;
    tag.view_count = 1;
    tag.pass = PC_TAG_PASS_SCENE;
    tag.sequence = pan.tag.sequence;
    if (pan.phase == PC_TAG_PHASE_REACTION) {
        tag.valid |= PC_TAG_HAS_SHOT;
        tag.shot = 1;                   /* each result sequence covers just one cut */
    }
    const uint32_t at = cursor();
    if (at && !tag.sequence) {
        if (!++pan.sequences || pan.sequences == UINT32_MAX) pan.sequences = 1;
        tag.sequence = pan.sequences;
        tag.flags |= PC_TAG_DISCONTINUITY;
    }
    if (!mark(at, &tag)) {
        cut();
        return;
    }
    /* A rejected mark must not leave an unretirable sequence in the queue. */
    if (!pan.tag.sequence) pan.tracked = pc_frame_sequence_begin(&tag);
    pan.tag = tag;
    pan.stage = SCENE;
}

void topspin_training_scene(uint32_t app, uint32_t renderer, uint32_t esp)
{
    if (!pan.app) return;
    /* Before pushing 3E481, the stack holds zero, saved ESI and the caller
     * of 3E470. This pairs one camera call with exactly one original draw. */
    const uint32_t caller = pan.phase == PC_TAG_PHASE_LOAD ? 0x40f22 : 0x41018;
    if (pan.stage != CAMERA || app != pan.app || !ram(esp, 12) || word(esp) ||
        word(esp + 4) != app || word(esp + 8) != caller || !stadium(app) ||
        !ram(renderer, 4) || word(app + 4) != renderer) {
        cut();
        return;
    }
    begin_scene();
}

static void begin_overlay(void)
{
    pan.tag.pass = PC_TAG_PASS_OVERLAY;
    if (mark(cursor(), &pan.tag)) pan.stage = OVERLAY;
    else cut();
}

void topspin_training_overlay(uint32_t app)
{
    if (!pan.app) return;
    if (pan.stage == SCENE && app == pan.app && stadium(app)) begin_overlay();
    else cut();
}

static void end_step(void)
{
    ++pan.complete;
    pan.stage = IDLE;
    if (!neutral()) close_sequence();
}

void topspin_training_end(uint32_t app)
{
    if (!pan.app) return;
    /* The final PUT has returned. The last input poll may already have
     * cleared the wait flag while this frame was still being drawn. */
    if (pan.stage != OVERLAY || app != pan.app) {
        cut();
        return;
    }
    end_step();
}

void topspin_training_leave(void)
{
    if (!pan.app) return;
    cut();
    pan.app = 0;
    pan.phase = 0;
    fprintf(stderr, "[TRAINING-PAN] load=%u wait=%u tagged=%u lost-marks=%u\n",
            pan.load, pan.wait, pan.complete, pan.lost);
}

void topspin_training_wrap(uint32_t at, uint32_t reset)
{
    /* The next PUT can commit the last neutral mark after the pan exits. */
    if (pan.worker.generation) pc_frame_tag_wrap(at, reset);
}

#include "training_result.inc"

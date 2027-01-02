/* The picture in between through whole waits for the display, with a clock, a
 * display and a renderer of its own: which image gets which refresh at the
 * start and at every end of a replay, what counts as a delay, what is tried and
 * which views move. The code under test is nv2a_between.inc itself, called as
 * the executor calls it. djultra64. */
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/pc_frame_tag.h"
#include "../src/replay_ball.h"
#include "kernel/nv2a_vsh_interp.h"
#include "d3d/pc_vulkan.h"
#include "d3d/pc_between_timing.h"

static unsigned errors, test_line;
#define CHECK(x, ...) do { if (!(x) && errors++ < 12) { fprintf(stderr, "line %d (from %u): %s: ", __LINE__, test_line, #x); \
    fprintf(stderr, "" __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define MS 1000000ull
#define R 16666667ull

/* ── The clock and the display ─────────────────────────────────────────── */
static uint64_t now, slot, tick, release_at;    /* release_at: the picture is let go, 0 if it was at once */
static int slot_known, clock_silent;    /* the host knows the request; the clock says nothing at all */
static uint64_t untold;                 /* the request is known this long after each tick */
static uint64_t wake_late_at;
static int jitter;                      /* the clock lets go this much later than it said */
static uint64_t id;                     /* of the picture */
static unsigned slot_queries;
static uint64_t pc_commands_now(void) { return now; }
static int guest_turn_leave(void) { return 1; }
static void guest_turn_return(int left) { (void)left; }
static int nv2a_flip_stalled(void) { return now < release_at; }
static void nv2a_flip_rest(uint64_t ns) { now += ns; }
static int nv2a_flip_wait_until(uint64_t t)
{
    if (now < release_at && now < t) now = t < release_at ? t : release_at;
    if (wake_late_at && now == wake_late_at) now += 500000;
    return now < release_at;
}
/* The ticks stay on their beat, also after a late one. */
static int next_flip(PcFlipSlot *s)
{
    ++slot_queries;
    const int gone = s->released && !s->epoch, same = s->epoch && s->serial == (uint32_t)id;
    if (clock_silent || (!gone && !slot_known) || (s->epoch && !same)) return 0;
    if (gone || (same && !nv2a_flip_stalled())) {
        uint64_t last = tick;
        while (last + R <= now) last += R;
        *s = (PcFlipSlot){ .epoch = 1, .due = last + (last == tick ? (uint64_t)jitter : 0), .after = last + R,
                           .serial = (uint32_t)id, .released = 1 };
        return 1;
    }
    if (!nv2a_flip_stalled() || (now + 8 * R - slot) % R < untold) return 0;
    *s = (PcFlipSlot){ .epoch = 1, .before = slot - R, .due = slot, .after = slot + R, .serial = (uint32_t)id };
    return 1;
}
static ReplayBallHistory balls;
static int read_ball(const PcFrameTag *t, PcReplayBall *pose) { return replay_ball_read(&balls, t, pose); }
static const PcFrameCallbacks host = { .version = PC_FRAME_TAG_VERSION, .pan_source = PC_FRAME_PAN_MATCH,
                                       .next_flip = next_flip, .replay_ball = read_ball };
const PcFrameCallbacks *pc_frame_callbacks(void) { return &host; }

/* The display's refresh, this long after each beat of the clock. */
static uint64_t phase, beat_from, latch;    /* latch: what a picture needs before it */
static uint64_t refresh_of(uint64_t at)
{
    return (at + latch - beat_from - phase + R - 1) / R * R + beat_from + phase;
}
static int tells;                       /* the driver tells the refresh */
static uint64_t display_generation;
static uintptr_t display_output = 1;
uintptr_t pc_vk_display_output(void) { return display_output; }
static unsigned change_after;
uint64_t pc_vk_display_generation(void)
{
    if (change_after && !--change_after) ++display_generation;
    return display_generation;
}
int pc_vk_next_refresh(uint64_t after, uint64_t *at, uint64_t *refresh)
{
    if (!tells) return 0;
    *refresh = R;
    *at = (after - beat_from - phase) / R * R + R + beat_from + phase;
    return 1;
}

/* ── The renderer ──────────────────────────────────────────────────────── */
typedef struct { uint64_t at, id; } Shown;      /* id: 0 for one in between */
static struct {
    Shown shown[4096];
    unsigned n;
    uint64_t kept, kept_due, keep, queued, late_ns, submit_at, prepare_before;
    int waiting, told, ready, took, can_keep, refuse_keep, window_refuses;
    uint64_t reported;
    PcVkResult receipt;
    int skip_title, no_stamp;
    PcVkKept out;
    unsigned draws, submits, prepares, parts_on, waits, made, missing, inspections, replay_ids;
    unsigned returns, attempts;
    int repeating, refuse_part;
    uint64_t part_ns;
    int parts, keeping, disabled;
    uint64_t title_ns, second_ns, prepare_ns;
    uint64_t rest_ns;                   /* of the title's picture that went in parts, once it is complete */
    int went;                           /* this one did */
    int busy;                           /* the title's copy finds the slot of the one in between in use */
    int reject_host;                    /* the callback returns before touching the renderer */
    PcVkBetweenResult result;           /* of the next drawing */
    int display;                        /* the driver tells its times: 0 no, 1 yes, 2 never answers */
    uint64_t missed, missed_next;       /* pictures shown a refresh late */
    uint64_t move_after_flip;           /* output changes just as a confirmed result arrives */
    int replaced;                       /* those pictures never got a refresh */
    uint64_t feedback_ns, between_ns;    /* late feedback or a blocked intermediate present */
    unsigned title_waits;
    int lose_slot;                      /* next_flip stops recognizing this request during drawing */
    int slow_submit;                    /* only the GPU tail could still fit */
    int estimate_only, change_display;   /* veto before a second submission, or swapchain replaced during drawing */
    int partial_wait;                  /* the deadline, without a signaled second fence */
    PcVkBetweenBank bank;
} v;
static void show(uint64_t id) { v.shown[v.n++] = (Shown){ now, id }; }
static void told(PcVkResult result)
{
    v.waiting = 0;
    v.told = 1;
    v.out = (PcVkKept){ v.kept, v.kept_due, result == PC_VK_QUEUED ? now : PC_VK_NS_UNKNOWN, result };
}
int pc_vk_can_keep(void) { return v.can_keep && !v.disabled; }
int pc_vk_between_took(void) { return v.took; }
void pc_vk_between_forget(void) { v.ready = 0; }
void pc_vk_between_keep(uint64_t due) { v.keep = due; }
uint64_t pc_vk_later_due(void) { return v.waiting ? v.kept_due : 0; }
int pc_vk_show_later(void)
{
    if (!v.waiting) return 0;
    now += v.late_ns;
    if (v.window_refuses) { told(PC_VK_SKIPPED); return -1; }
    show(v.kept);
    told(PC_VK_QUEUED);
    return 1;
}
void pc_vk_drop_later(void) { if (v.waiting) told(PC_VK_SKIPPED); }
int pc_vk_kept_outcome(PcVkKept *out)
{
    if (!v.told) return 0;
    v.told = 0;
    *out = v.out;
    return 1;
}
static void renderer_present(uint64_t id)
{
    v.took = 0;
    v.waits += v.busy != 0;
    pc_vk_drop_later();
    now += 200000;
    v.reported = id;
    if (v.skip_title) {
        v.receipt = v.skip_title == 1 ? PC_VK_SKIPPED : PC_VK_FAILED;
        v.queued = PC_VK_NS_UNKNOWN;
    } else if (v.keep && !v.refuse_keep) {
        v.receipt = PC_VK_KEPT;
        if (v.ready) { show(0); v.took = 1; }
        v.waiting = 1;
        v.kept = id;
        v.kept_due = v.keep;
        v.queued = PC_VK_NS_UNKNOWN;
    } else {
        now += v.late_ns;
        show(id);
        v.receipt = PC_VK_QUEUED;
        v.queued = v.no_stamp ? PC_VK_NS_UNKNOWN : now;
    }
    v.ready = 0;
    v.keep = 0;
    v.submit_at = 0;
    v.went = 0;
}
uint64_t pc_vk_title_queued_ns(void) { return v.queued; }
int pc_vk_title_result(uint64_t id, PcVkResult *result)
{
    if (!id || id != v.reported) return 0;
    *result = v.receipt;
    return 1;
}
int pc_vk_title_shown(uint64_t id, uint64_t *flip)
{
    if (!v.display) return -1;
    if (v.display == 2) return 0;
    for (unsigned i = v.n; i-- > 0; )
        if (v.shown[i].id == id) {
            if (now < v.shown[i].at + (v.feedback_ns ? v.feedback_ns : 20 * MS)) return 0;
            if (v.replaced && (v.missed == id || v.missed_next == id)) return PC_VK_TITLE_REPLACED;
            *flip = (phase ? refresh_of(v.shown[i].at) : v.shown[i].at + 10 * MS) +
                    (v.missed == id || v.missed_next == id ? R : 0);
            if (v.move_after_flip == id) {
                ++display_output;
                ++display_generation;
            }
            return 1;
        }
    return -1;
}
unsigned pc_vk_between_delayed(void) { return v.waits; }
unsigned pc_vk_between_redone(void) { return 0; }
const char *pc_vk_between_refusal(void) { return "a reason"; }
const char *pc_vk_between_off(void) { return v.disabled ? "window shows every image in turn" : NULL; }
void pc_vk_between_log(int on) { (void)on; }
const char *pc_vk_between_check(char *s, uint32_t n) { ++v.inspections; if (n) *s = 0; return "ok"; }
const char *pc_vk_between_detail(void) { return ""; }
void pc_vk_between_rest(void) {}
void pc_vk_between_parts(int on) { v.parts = on; v.parts_on += on != 0; v.went |= on != 0; }
int pc_vk_live_part(uint32_t color, uint64_t latest, uint64_t display)
{
    ++v.attempts;
    if (color != 1 || !latest || now >= latest || display != display_generation || v.repeating ||
        v.keeping || v.waiting || v.parts || v.disabled || v.refuse_part) return 0;
    now += v.part_ns;
    ++v.returns;
    return 1;
}
static uint64_t title_time(void) { return v.went && v.rest_ns ? v.rest_ns : v.title_ns; }
void pc_vk_keep_draws(int on) { v.keeping = on; }
uint64_t pc_vk_recent_gpu_ns(void) { return v.title_ns; }
void pc_vk_between_submit(void)
{
    ++v.submits;
    if (!v.submit_at) v.submit_at = now;
    if (v.slow_submit) now = slot - R + MS;
}
uint64_t pc_vk_between_title(uint64_t latest)
{
    ++v.title_waits;
    const uint64_t end = v.submit_at + title_time();
    if (now < end && end < latest) now = end;
    return title_time();
}
int pc_vk_between_prepare(uint64_t before)
{
    ++v.prepares;
    CHECK(v.submit_at, "surfaces before the title's own work");
    v.prepare_before = before;
    now += v.prepare_ns;
    const unsigned made = v.missing;
    v.missing = 0;
    v.made += made;
    return (int)made;
}
PcVkBetweenResult pc_vk_draw_between(PcVkBetweenBank bank, uint64_t latest, PcVkBetweenCost *cost)
{
    *cost = (PcVkBetweenCost){ PC_VK_NS_UNKNOWN, PC_VK_NS_UNKNOWN, PC_VK_NS_UNKNOWN,
                               v.missing != 0, 1, PC_VK_NS_UNKNOWN, 0 };
    v.bank = bank;
    ++v.draws;
    if (v.missing) return PC_VK_BETWEEN_REFUSED;
    if (!v.submit_at) v.submit_at = now;
    if (v.estimate_only || v.partial_wait) {
        if (now < v.submit_at + title_time()) now = v.submit_at + title_time();
        cost->title_ns = v.title_ns;
        cost->left_ns = now - v.submit_at;
        cost->record_ns = 400000;
        if (v.partial_wait) {
            now += MS / 2;
            return PC_VK_BETWEEN_LATE;
        }
        cost->shortfall_ns = 200000;
        return PC_VK_BETWEEN_NO_TIME;
    }
    if (v.result != PC_VK_BETWEEN_DRAWN) return v.result;
    if (now < v.submit_at + title_time()) now = v.submit_at + title_time();
    for (const uint64_t end = now + v.second_ns; now < end; now += MS / 4)
        if (v.waiting && now >= v.kept_due) pc_vk_show_later();         /* as the renderer does in its work */
    *cost = (PcVkBetweenCost){ v.title_ns, v.second_ns, title_time(), 0, 1, 400000, 0 };
    if (v.lose_slot) slot_known = 0;
    if (v.change_display) ++display_generation;
    v.ready = now <= latest;
    return v.ready ? PC_VK_BETWEEN_DRAWN : PC_VK_BETWEEN_LATE;
}
int pgraph_d3d11_between_available(void) { return 1; }
int pgraph_d3d11_between(int present)
{
    if (!present) return !v.repeating;
    if (!v.ready) return 0;
    if (v.reject_host) return v.reject_host < 0 ? -1 : 0;
    v.ready = 0;
    now += 200000 + v.between_ns;
    show(0);
    return 1;
}
void pgraph_d3d11_replay_id(uint32_t id) { v.replay_ids += id != 0; }
void pgraph_d3d11_replay_screen(const float corner[6][4]) { (void)corner; }

/* ── What the executor has beside it ───────────────────────────────────── */
enum { IP_EMPTY, IP_FLAT, IP_RIGID, IP_SKINNED, IP_ODD, IP_SCREEN, IP_KINDS };
enum { IP_NONE = 0xffff };
typedef struct { uint8_t kind, base, dots, n_index, input[4], part[4]; } ProbeProgram;
static struct { ProbeProgram program[4]; } probe = { .program = { [1] = { IP_RIGID, 96, 1, 0, {0}, {0} } } };
static struct { uint32_t imm_count, inline_count, format, color_offset; } s_gpu;
typedef Nv2aVshOutput NvVshOutput;
static PcFrameTag current, staged;      /* of the draw and the flip request */
static float bank[NV2A_VSH_CONSTANTS][4];
static uint32_t bank_revision;
static const PcFrameTag *probe_tag(void) { return &current; }
static unsigned probe_program(void) { return 1; }
static uint64_t probe_mix(uint64_t h, uint64_t w) { h = (h ^ w) * UINT64_C(0x9E3779B97F4A7C15); return h ^ (h >> 32); }
static uint32_t mesh, texture, address_requests;
static uint64_t probe_signature(unsigned list, unsigned actor, unsigned inlined, int sized, uint32_t *textures)
{
    (void)inlined; (void)sized;
    if (textures) { *textures = texture; ++address_requests; }
    return probe_mix(probe_mix(list, actor), mesh);
}
static unsigned pose_reads;
const float *nv2a_vsh_constants(uint32_t *revision) { ++pose_reads; *revision = bank_revision; return bank[0]; }
static int mesh_vertex_run(const float in[NV2A_VSH_INPUTS][4], Nv2aVshOutput *out) { (void)in; (void)out; return 0; }
void nv2a_pb_between_poll(void);
static unsigned camera_sorts;
#define qsort(...) (++camera_sorts, qsort(__VA_ARGS__))
#include "kernel/nv2a_between.inc"
#undef qsort

/* ── The title ─────────────────────────────────────────────────────────── */
enum { PAN = 1, PAN_OPEN, PAN_MIXED, RESULT };
typedef struct {
    uint32_t phase, sequence, interval; /* interval 0: 2 */
    int cut;
    uint64_t work;                      /* ns until it is finished, 0: 9 ms */
    int unknown;                        /* names no phase */
    int opening;                        /* probe_tag recognizes the pan before match tags */
    int unstepped;                      /* a repeated original without a new simulation step */
    int late_interval;                  /* interval only published by the flip request */
    int training;                       /* complete, missing overlay or changed update */
    int views;                          /* 0: one, 1: two, 2: it does not say */
    uint32_t inset;                     /* flags of the second view's draws; 1u << 31: they name no view */
    float inset_cam;
} Picture;
static uint32_t update;
static float camera;
static uint64_t slot_of[4096];

/* 40 things that stand still, seen by a camera that moves with each step. */
static void draws(uint32_t view, float cam, double size, uint32_t flags, int named, unsigned actors, int shadow)
{
    static const float point[100 * 4] = { 1, 1, 1, 1 };
    static const uint16_t index[12];
    for (unsigned i = 0; i < 40u + actors; ++i) {
        const float x = (float)(i % 8) * 90 - 300, y = (float)(i / 8) * 60 - 100, z = 900 + (float)(i % 5) * 40;
        memset(bank, 0, sizeof bank);
        bank[58][0] = (float)(320 * size);
        bank[58][1] = (float)(240 * size);
        const float rows[4][4] = { { 2, 0, 0, 2 * (x - cam) }, { 0, 2, 0, 2 * y }, { 0, 0, 1, z - 10 }, { 0, 0, 1, z } };
        memcpy(bank[96], rows, sizeof rows);
        if (i >= 40 && shadow) memcpy(bank[99], (const float[4]){ 0, 0, 0, 1 }, sizeof bank[99]);
        ++bank_revision;
        mesh = i;
        const uint32_t valid = current.valid, pass = current.pass;
        current.flags = flags;
        if (named) current.valid |= PC_TAG_HAS_VIEW, current.view = view;
        if (i >= 40) current.valid |= PC_TAG_HAS_ACTOR, current.actor = i - 39;
        if (i >= 40 && between_training) {
            current.pass = PC_TAG_PASS_TRAINING_MODEL;
            between_tag(&current);
        }
        s_gpu.format = i >= 40 && shadow ? 0x0113u : 0x0128u;
        s_gpu.color_offset = i >= 40 && shadow == 1 ? 0 : 1;
        if (between_on) between_draw(point, 100, 1, 5, index, 12);
        current.valid = valid;
        current.pass = pass;
        current.flags = 0;
    }
}

/* One picture as the executor sees it: tags, draws, the wait and the present. */
static void picture(const Picture *asked)
{
    Picture whole = *asked, *const p = &whole;
    if (!p->interval) p->interval = 2;
    if (!p->work) p->work = 9 * MS;
    PcFrameTag t = { .present_id = ++id, .version = PC_FRAME_TAG_VERSION, .valid = PC_TAG_HAS_PRESENT | PC_TAG_HAS_INTERVAL,
                     .interval = p->interval };
    ++update;
    if (!p->unknown) {
        t.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SHOT;
        if (!p->unstepped && p->sequence) t.flags |= PC_TAG_WHOLE;
        t.phase = p->phase;
        t.sequence = p->sequence;
        t.update = update;
        t.shot = 1;
        if (p->views != 2) t.valid |= PC_TAG_HAS_VIEW_COUNT, t.view_count = 1 + (p->views == 1);
    }
    if (p->cut) t.flags |= PC_TAG_DISCONTINUITY;
    if (p->training) {
        t.valid |= PC_TAG_HAS_WORKER;
        t.generation = 1;
        t.image = 5;
        if (t.phase != PC_TAG_PHASE_REACTION) t.valid &= ~PC_TAG_HAS_SHOT, t.shot = 0;
    }
    PcFrameTag packet = t;
    if (p->late_interval) packet.valid &= ~PC_TAG_HAS_INTERVAL;
    if (p->training) {
        packet.valid |= PC_TAG_HAS_PASS | PC_TAG_HAS_VIEW;
        packet.pass = PC_TAG_PASS_SCENE;
    }
    current = p->training ? packet : t;
    current.flags = 0;
    if (p->opening) {
        current = (PcFrameTag){.valid=PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE,
                               .phase=PC_TAG_PHASE_INTRO,.sequence=UINT32_MAX,.update=update};
    }
    if (between_use) between_tag(&packet);
    /* The work, with a look at the clock now and then. */
    const uint64_t end = now + p->work;
    while (now < end) {
        now += end - now < MS / 2 ? end - now : MS / 2;
        if (mid.later) between_later(0);
    }
    camera += 2;
    draws(0, camera, 1, p->training ? t.flags : p->cut ? PC_TAG_DISCONTINUITY : 0,
          1, p->training == RESULT, 0);
    if (p->training && p->training != PAN_OPEN) {
        packet.pass = PC_TAG_PASS_OVERLAY;
        if (p->training == PAN_MIXED) ++packet.update;
        between_tag(&packet);
    }
    if (p->views == 1) draws(1, p->inset_cam ? p->inset_cam : camera, 0.3, p->inset & 0xff, !(p->inset >> 31), 0, 0);
    /* The display. */
    const uint64_t due = tick + p->interval * R;
    slot = due;
    slot_of[id] = due;
    release_at = due > now ? due + (uint64_t)jitter : 0;
    tick = due > now ? due : due + (now - due) / R * R;
    t.valid |= PC_TAG_HAS_FLIP;
    t.flip = (uint32_t)id;
    staged = t;
    if (between_mode()) between_show(&t);
    between_later_wait(&t);
    between_return(&t, 1);
    const int waited = nv2a_flip_stalled();
    if (now < release_at) now = release_at + 100000;
    release_at = 0;
    if (jitter >= (int)R) tick += R;                    /* that beat was left out */
    if (between_use) between_released(&t, waited);
    renderer_present(id);
    if (between_use) between_presented(&t);
    staged = (PcFrameTag){0};
}
static void run(Picture p, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        picture(&p);
        p.cut = 0;
    }
}
static void settle(uint64_t ns)
{
    const uint64_t end = now + ns;
    while (now < end) { now += MS / 2; if (mid.later) between_later(0); }
}
#define REPLAY(seq, ...) (Picture){ .phase = PC_TAG_PHASE_REPLAY, .sequence = seq, ## __VA_ARGS__ }
#define SCENE(seq, ...) (Picture){ .phase = PC_TAG_PHASE_REACTION, .sequence = seq, ## __VA_ARGS__ }
#define LIVE(n) (Picture){ .phase = PC_TAG_PHASE_LIVE, .interval = n }
#define OF(what, n) (Picture){ .phase = PC_TAG_PHASE_ ## what, .interval = n }

static void begin(unsigned line)
{
    test_line = line;
    BetweenStep *const a = mid.step[0], *const b = mid.step[1];
    memset(&mid, 0, sizeof mid);
    memset(&v, 0, sizeof v);
    mid.step[0] = a;
    mid.step[1] = b;
    if (a) { between_reset_step(a); between_reset_step(b); }
    v.can_keep = slot_known = 1;
    v.title_ns = v.second_ns = 3 * MS;
    v.result = PC_VK_BETWEEN_DRAWN;
    v.queued = PC_VK_NS_UNKNOWN;
    jitter = clock_silent = tells = 0;
    change_after = 0;
    phase = latch = 0;
    between_on = between_closed = between_two = 0;
    between_turn = (PcFlipSlot){0};
    now += 100 * MS;
    beat_from = tick = now;
    release_at = 0;
    id = 0;
    picture(&OF(LIVE, 1));
}
#define BEGIN() begin(__LINE__)

/* When this picture was shown after its slot, or -1 if never. Twice is an error. */
static int64_t behind(uint64_t which)
{
    int64_t at = -1;
    unsigned times = 0;
    for (unsigned i = 0; i < v.n; ++i) if (v.shown[i].id == which) ++times, at = (int64_t)(v.shown[i].at - slot_of[which]);
    CHECK(times < 2, "picture %llu shown %u times", (unsigned long long)which, times);
    return at;
}
static unsigned between_shown(void) { unsigned n = 0; for (unsigned i = 0; i < v.n; ++i) n += !v.shown[i].id; return n; }
enum { NOW, LATER, NEVER };
static void expect(unsigned line, uint64_t from, uint64_t to, int when)
{
    test_line = line;
    for (uint64_t i = from; i <= to; ++i) {
        const int64_t at = behind(i), want = when == LATER ? (int64_t)R : 0;
        if (when == NEVER) CHECK(at == -1, "picture %llu was shown", (unsigned long long)i);
        else CHECK(at >= want && at < want + (int64_t)MS, "picture %llu: %lld us after its slot", (unsigned long long)i,
                   (long long)at / 1000);
    }
    /* Nothing goes back. */
    uint64_t last = 0;
    for (unsigned i = 0; i < v.n; ++i) {
        if (v.shown[i].id) {
            CHECK(v.shown[i].id > last, "order");
            last = v.shown[i].id;
        }
        if (i) CHECK(v.shown[i].at >= v.shown[i - 1].at, "time");
    }
}
#define EXPECT(...) expect(__LINE__, __VA_ARGS__)

/* Opening originals are delivered at their own time until the display
 * receives an intermediate. Then the offset stays fixed for the shot. */
static void check_constant(void)
{
    BEGIN();
    run(LIVE(1), 5);                                    /* 1..6 */
    run(REPLAY(1, .cut = 1), 40);                       /* 7..46 */
    run(LIVE(1), 5);
    EXPECT(2, 6, NOW);
    EXPECT(7, 7, NOW);
    EXPECT(8, 45, LATER);
    EXPECT(47, 51, NOW);
    CHECK(between_shown() == 39 && mid.delayed == 0, "%u in between, %u delays", between_shown(), mid.delayed);

    /* Multiple views, a cold pipeline or insufficient GPU time may leave
     * the first few slots without an intermediate. Keep every original. */
    BEGIN();
    run(SCENE(2, .cut=1),5);
    run(LIVE(1),1);
    v.result=PC_VK_BETWEEN_REFUSED;
    run(REPLAY(3, .cut=1, .views=1),6);
    EXPECT(8,13,NOW);
    CHECK(!mid.later && mid.priming && !v.waiting,"buffered an empty turn");
    const unsigned earlier=between_shown();
    v.result=PC_VK_BETWEEN_DRAWN;
    run(REPLAY(3, .views=1),10);
    settle(R);
    CHECK(between_shown()>earlier && !mid.priming,"never got the first pair");
    for (unsigned i=1;i<v.n;i++) if (v.shown[i].at>=slot_of[8])
        CHECK(v.shown[i].at-v.shown[i-1].at<2*R+MS,"three-refresh gap in displayed output");

    /* Shown, failed, shown: attempts without a picture, refusals, pauses. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 6);
    for (unsigned i = 0; i < 30; ++i) {
        v.result = i % 3 ? PC_VK_BETWEEN_DRAWN : i % 2 ? PC_VK_BETWEEN_NO_TIME : PC_VK_BETWEEN_REFUSED;
        run(REPLAY(1), 1);
    }
    v.result = PC_VK_BETWEEN_NO_TIME;
    run(REPLAY(1), 40);
    v.result = PC_VK_BETWEEN_DRAWN;
    run(REPLAY(1, .cut = 1), 20);                       /* a cut in the replay */
    settle(R);
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);
    CHECK(between_shown() > 25 && mid.delayed == 0, "%u in between", between_shown());

    /* The one before is due while the picture in between is drawn. */
    BEGIN();
    run(REPLAY(1, .cut = 1, .work = 14 * MS), 20);
    settle(R);
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);
    CHECK(between_shown() == 19 && !mid.delayed && !mid.left_out, "%u in between", between_shown());

    /* One that is finished after its slot, and ticks that come late. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 6);
    run(REPLAY(1, .work = 34 * MS), 1);
    run(REPLAY(1), 6);
    jitter = 1500000;
    run(REPLAY(1), 6);
    jitter = 0;
    settle(R);
    EXPECT(2, 2, NOW);
    EXPECT(3, 7, LATER);
    EXPECT(8, 8, LATER);
    EXPECT(9, id, LATER);
}

/* Whatever comes after a replay has its own time, and the last picture of the
 * replay makes way for it. */
static void check_ends(void)
{
    static const struct { const char *what; Picture next; int last; } ends[] = {
        { "end or skip, live at 60", { .phase = PC_TAG_PHASE_LIVE, .interval = 1 }, NEVER },
        { "end or skip, live at 30", { .phase = PC_TAG_PHASE_LIVE, .interval = 2 }, LATER },
        { "live, finished at once", { .phase = PC_TAG_PHASE_LIVE, .interval = 1, .work = MS }, NEVER },
        { "a wipe", { .phase = PC_TAG_PHASE_WIPE, .interval = 1 }, NEVER },
        { "pause menu", { .phase = PC_TAG_PHASE_PAUSED, .interval = 1 }, NEVER },
        { "instant replay menu", { .phase = PC_TAG_PHASE_PAUSED, .interval = 2 }, LATER },
        { "another mode", { .unknown = 1, .interval = 1 }, NEVER },
        { "another mode, loading", { .phase = PC_TAG_PHASE_LOAD, .interval = 2 }, LATER },
        { "after the last point: a scene", { .phase = PC_TAG_PHASE_REACTION, .sequence = 9, .interval = 2 }, LATER },
        { "after the last point: walk-on", { .phase = PC_TAG_PHASE_INTRO, .interval = 2 }, LATER },
    };
    for (unsigned e = 0; e < sizeof ends / sizeof *ends; ++e)
        for (unsigned length = 1; length < 5; ++length)
            for (int known = 0; known < 2; ++known) {   /* also if the host does not know the slot */
                const unsigned before = errors;
                BEGIN();
                run(LIVE(1), 3);                        /* ..4 */
                run(REPLAY(1, .cut = 1), length);       /* 5.. */
                slot_known = known;
                run(ends[e].next, 4);
                settle(2 * R);
                EXPECT(5, 5, NOW);
                EXPECT(6, 4 + length - 1, LATER);
                if (length>1) EXPECT(4 + length, 4 + length, ends[e].last);
                EXPECT(5 + length, 8 + length, NOW);
                CHECK(!mid.later && mid.hold.state == HOLD_NONE && !v.waiting, "nothing is left");
                if (errors != before) fprintf(stderr, "  %s, %u pictures, slot %d\n", ends[e].what, length, known);
            }
    /* Back to back: each has its own, and the first of the next is not lost. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 8);
    run(REPLAY(2, .cut = 1), 8);
    run(REPLAY(3), 8);                                  /* without a mark */
    run(LIVE(1), 3);
    EXPECT(2, 2, NOW);
    EXPECT(3, 24, LATER);
    EXPECT(26, 28, NOW);
    CHECK(between_shown() == 21, "%u in between", between_shown());
    /* The game quits with one kept: nobody asks any more. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 3);
    CHECK(mid.later && v.waiting, "one is kept");
    /* The tick lets the next one go before it was expected. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 5);                        /* ..6 */
    tick -= R;
    slot_known = 0;
    run(LIVE(2), 1);
    EXPECT(7, 7, NOW);
    EXPECT(6, 6, NEVER);

    /* A pause command can precede the interval. Once the request arrives
     * the kept picture is overdue and the next original is 1 ms away. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    run((Picture){ .phase = PC_TAG_PHASE_PAUSED, .interval = 2, .late_interval = 1, .work = 32 * MS }, 1);
    EXPECT(5, 5, NEVER);
    EXPECT(6, 6, NOW);
}

/* A missing timestamp alone does not imply a missing original. */
static void check_original_receipt(void)
{
    for (int miss = 0; miss < 3; ++miss) {
        BEGIN();
        run(SCENE(3, .cut = 1), 3);
        v.no_stamp = 1;
        v.skip_title = miss;
        run(SCENE(3), 1);
        CHECK(!!mid.step[0]->n == !miss && !!mid.recording == !miss, "wrong reference after receipt %d",miss);
        const unsigned before = v.draws;
        v.no_stamp = v.skip_title = 0;
        run(SCENE(3), 1);
        CHECK(v.draws == before + !miss, "paired across an unshown title %d",miss);
        run(SCENE(3), 1);
        CHECK(v.draws == before + !miss + 1, "did not recover on the first complete pair %d",miss);
    }
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    settle(2*R);
    v.skip_title = 1;
    run(REPLAY(1), 1);
    CHECK(!mid.later && !mid.step[0]->n && mid.hold.state == HOLD_REFUSED,
          "kept an unqueued replay as a reference");
    v.skip_title = 0;
    run(REPLAY(1), 2);
    CHECK(!mid.later && mid.hold.state == HOLD_REFUSED, "restarted a hold in mid-shot");
    run(REPLAY(1, .cut = 1), 2);
    CHECK(mid.hold.state == HOLD_ON && (mid.later || mid.priming), "did not resume after a cut");
    run(REPLAY(1), 12);
    CHECK(mid.later && !mid.priming, "did not buffer after the first new pair");
    settle(2*R);
}

/* Inside a shot it ends once and does not begin again. After a pause the title
 * marks a cut; without that mark the rest of it stays at its own time. */
static void check_never_back(void)
{
    BEGIN();
    run(REPLAY(1, .cut = 1), 5);                        /* 2..6 */
    v.refuse_keep = 1;
    run(REPLAY(1), 1);
    v.refuse_keep = 0;
    run(REPLAY(1), 10);                                 /* ..17 */
    run(REPLAY(1, .cut = 1), 5);                        /* 18..22 */
    v.can_keep = 0;
    run(REPLAY(1), 1);
    v.can_keep = 1;
    run(REPLAY(1), 5);                                  /* ..28 */
    run(OF(PAUSED, 1), 4);                              /* 29..32 */
    run(REPLAY(1), 5);                                  /* ..37 */
    run(OF(PAUSED, 1), 4);                              /* 38..41 */
    run(REPLAY(1, .cut = 1), 5);                        /* 42..46 */
    run(REPLAY(1, .interval = 1), 1);
    run(REPLAY(1), 5);                                  /* 48..52 */
    settle(2 * R);
    EXPECT(2, 2, NOW);
    EXPECT(3, 6, LATER);
    EXPECT(7, 17, NOW);
    EXPECT(18, 18, NOW);
    EXPECT(19, 22, LATER);
    EXPECT(23, 41, NOW);
    EXPECT(42, 42, NOW);
    EXPECT(43, 45, LATER);
    EXPECT(46, 46, NEVER);                              /* its successor had the same refresh */
    EXPECT(47, 52, NOW);
}

/* What counts as a delay, from the window and from the display. */
static void check_delays(void)
{
    /* Kept, and given to the window too late: twice forgiven, then no more in
     * between, and at the next shot the replay goes back to its own time. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 8);
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(mid.delayed == i && !mid.plan.ended, "%u delays", mid.delayed);
        run(REPLAY(1), 1);
        v.late_ns = 5 * MS;
        settle(R);
        v.late_ns = 0;
        run(REPLAY(1), 9);
    }
    CHECK(mid.delayed == 3 && mid.plan.ended && mid.hold.state == HOLD_ON, "%u delays", mid.delayed);
    const unsigned draws_then = v.draws;
    const unsigned reads_then = pose_reads, steps_then = mid.steps, limited_then = mid.limited;
    uint64_t from = id + 1;
    run(REPLAY(1), 5);
    settle(R);
    EXPECT(from, id, LATER);
    from = id + 1;
    run(REPLAY(1, .cut = 1), 5);
    EXPECT(from, id, NOW);
    CHECK(v.draws == draws_then, "tried again");
    CHECK(pose_reads == reads_then && !mid.step[0]->n && !mid.step[0]->banks,
          "%u unused pose reads after the final pause", pose_reads - reads_then);
    CHECK(mid.steps == steps_then + 10 && mid.limited == limited_then + 10, "lost the passage counters");
    /* The next replay begins anew. */
    from = id + 1;
    run(REPLAY(2, .cut = 1), 5);
    settle(R);
    EXPECT(from, from, NOW);
    EXPECT(from+1, id, LATER);
    CHECK(pose_reads == reads_then + 200 && v.draws == draws_then + 4,
          "missed the first pose of another sequence (%u reads, %u attempts)", pose_reads - reads_then, v.draws - draws_then);

    /* The window refuses the one that was kept. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    settle(R);
    run(REPLAY(1), 1);
    v.window_refuses = 1;
    settle(R);
    v.window_refuses = 0;
    CHECK(mid.left_out == 1 && mid.delayed == 1, "%u left out, %u delays", mid.left_out, mid.delayed);

    /* A successor repeatedly wins the slot. Once interpolation stops,
     * do not keep sacrificing originals for the remainder of the shot. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 6);
    const PcFrameTag next = { .valid = PC_TAG_HAS_INTERVAL | PC_TAG_HAS_PHASE,
                              .interval = 2, .phase = PC_TAG_PHASE_REPLAY, .sequence = 1 };
    for (unsigned i = 0; i < 3; ++i) {
        if (i) run(REPLAY(1), 1);
        CHECK(v.waiting && mid.later, "missing pending picture %u", i);
        pc_vk_drop_later();
        between_outcome(&next);
    }
    CHECK(mid.plan.ended && mid.left_out == 3, "did not see replay losses");
    from = id + 1;
    run(REPLAY(1), 64);
    EXPECT(from, id, NOW);
    CHECK(!mid.later && mid.left_out == 3 && mid.hold.state == HOLD_REFUSED,
          "kept delaying originals with interpolation stopped");
    from = id + 1;
    run(REPLAY(2, .cut = 1), 8);
    settle(R);
    EXPECT(from, from, NOW);
    EXPECT(from+1, id, LATER);

    /* A scene: at its own time, one before it. The first delay ends it. */
    BEGIN();
    run(SCENE(3, .cut = 1), 12);
    EXPECT(2, id, NOW);
    CHECK(between_shown() == 11 && !mid.held_back, "%u in between", between_shown());
    v.late_ns = 5 * MS;
    run(SCENE(3), 1);
    v.late_ns = 0;
    CHECK(mid.delayed == 1 && mid.plan.ended, "without display times the window's decide: %u", mid.delayed);
    const unsigned before_log = pose_reads;
    between_log = 1;
    run(SCENE(3), 1);
    between_log = 0;
    CHECK(pose_reads == before_log + 40 && mid.step[0]->n == 40, "lost detailed diagnostics");
    run(SCENE(3, .unstepped = 1), 1);
    CHECK(!mid.step[0]->n && mid.steps == 14, "counted a repeated pose as a complete step");

    /* The title's copy has to wait for that of the one in between. A replay's
     * picture is only due a refresh later, a scene's is not. */
    BEGIN();
    v.busy = 1;
    run(REPLAY(1, .cut = 1), 40);
    settle(R);
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);
    CHECK(between_shown() == 39 && !mid.delayed, "%u in between, %u delays", between_shown(), mid.delayed);
    BEGIN();
    v.busy = 1;
    run(SCENE(3, .cut = 1), 12);
    CHECK(between_shown() == 1 && mid.delayed == 1 && mid.plan.ended, "%u in between, %u delays", between_shown(), mid.delayed);

    /* With display times: late at the window, in time on the screen. */
    BEGIN();
    v.display = 1;
    run(SCENE(3, .cut = 1), 12);
    v.late_ns = 5 * MS;
    run(SCENE(3), 1);
    v.late_ns = 0;
    CHECK(mid.watch[(mid.watched - 1) % 8].doubted, "not yet decided");
    run(SCENE(3), 4);
    CHECK(!mid.delayed && !mid.plan.ended, "%u delays", mid.delayed);
    /* And in time at the window, a refresh late on the screen: the first can
     * have another reason, the second ends it. */
    for (unsigned i = 1; i < 3; ++i) {
        v.missed = id + 1;
        run(SCENE(3), 10);
        CHECK(mid.delayed == i && mid.plan.ended == (i == 2), "%u delays", mid.delayed);
    }

    /* A driver that never answers: it is waited for, but not for ever, and
     * nothing is tried meanwhile. */
    BEGIN();
    v.display = 2;
    run(REPLAY(1, .cut = 1), 6);
    run(REPLAY(1), 1);
    v.late_ns = 5 * MS;
    settle(R);
    v.late_ns = 0;
    run(REPLAY(1), 1);                                  /* asks for it; this one was let go at its tick */
    const unsigned then = v.draws;
    run(REPLAY(1), 5);
    CHECK(v.draws == then && !mid.delayed, "tried while in doubt");
    run(REPLAY(1), 5);
    CHECK(mid.delayed == 1, "%u delays", mid.delayed);
    run(REPLAY(1), 8);
    CHECK(v.draws > then, "never again");

    /* What was left over of one passage does not touch the next. */
    BEGIN();
    run(SCENE(3, .cut = 1), 4);
    run(SCENE(3, .work = 34 * MS), 1);                  /* the title's own is late */
    CHECK(mid.plan.calm, "calm");
    const unsigned before = v.draws;
    run(REPLAY(1, .cut = 1), 2);
    CHECK(v.draws == before + 1 && !mid.plan.calm, "the replay is tried at once");
}

/* One missed refresh can leave two originals in the queue by the time
 * feedback arrives. Log both, let the queue drain and try again. A later
 * independent miss must still stop the scene. */
static void check_backlog(void)
{
    /* The cut has no preceding intermediate. The following one can
     * still displace it. Feedback arrives two originals later. */
    BEGIN();
    v.replaced = v.display = 1;
    v.feedback_ns = 40 * MS;
    v.missed = id + 1;
    v.missed_next = id + 2;
    run(SCENE(3, .cut = 1), 4);
    CHECK(mid.displaced == 2 && mid.delayed == 2 && mid.backlog == 1 && !mid.plan.ended && !mid.usual.n,
          "replacement evidence %u/%u, times %u", mid.delayed, mid.backlog, mid.usual.n);
    const unsigned displaced = between_shown();
    run(SCENE(3), 9);
    CHECK(mid.delayed == 2 && !mid.plan.ended && between_shown() > displaced && between_shown() < displaced + 9,
          "did not drain once and recover from replacements");
    EXPECT(2, id, NOW);
    v.missed = id + 1;
    run(SCENE(3), 5);
    CHECK(mid.plan.ended && mid.displaced == 3, "independent replacement did not stop the scene");
    ++display_output;
    ++display_generation;
    tells = 1;
    run(SCENE(3), 12);
    CHECK(mid.plan.ended, "a replacement was mistaken for a late scanout");

    BEGIN();
    v.display = 1;
    v.feedback_ns = 40 * MS;
    run(SCENE(3, .cut = 1), 10);
    v.missed = id + 1;
    v.missed_next = id + 2;
    const unsigned before = between_shown();
    run(SCENE(3), 12);
    CHECK(mid.delayed == 2 && !mid.plan.ended && between_shown() == before + 6,
          "%u late, %u in between after the miss", mid.delayed, between_shown() - before);
    EXPECT(2, id, NOW);
    v.missed = id + 1;
    run(SCENE(3), 4);
    CHECK(mid.delayed == 3 && mid.plan.ended, "a separate miss must end the scene");
    const unsigned submits = v.submits, parts = v.parts_on, waits = v.title_waits;
    run(SCENE(3), 4);
    CHECK(v.submits == submits && v.parts_on == parts && v.title_waits == waits, "optional work after stop");
}

static void check_deadlines(void)
{
    /* On recovery the clock can take back more than the smoother's step. */
    BetweenHold h = {0};
    BetweenRelease r = { .replay = 1, .wanted = 1, .possible = 1, .sequence = 1, .next = 1002 * MS };
    CHECK(between_hold(&h, &r) == r.next);
    r.next = 1000 * MS + 2 * R;
    CHECK(between_hold(&h, &r) <= r.next, "a replay cannot borrow time past the next tick");

    /* On another replay a slow display in the last one must not take away
     * the time this one has for drawing. */
    BEGIN();
    phase = 1400000;
    tells = v.display = 1;
    run(REPLAY(1, .cut = 1), 12);
    v.missed = id + 1;
    run(REPLAY(1), 6);
    CHECK(mid.hold.lead >= 4 * MS, "the first replay moved");
    run(LIVE(1), 2);
    run(REPLAY(2, .cut = 1), 2);
    CHECK(mid.hold.lead == 2600000 && !mid.hold.moved, "the next replay inherited the move");
    tells = 0;
    run(REPLAY(2), 1);
    CHECK(!mid.hold.lead, "used a stale refresh prediction");

    /* An interval-one successor that arrives late already owns this refresh.
     * Do not queue the kept picture first, even in a poll during drawing. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    const uint64_t last = id;
    run((Picture){ .phase = PC_TAG_PHASE_LIVE, .interval = 1, .work = R + MS }, 1);
    EXPECT(last, last, NEVER);
    CHECK(behind(id) >= 0 && behind(id) < 2 * (int64_t)MS && !mid.later, "live picture behind the replay");

    /* A ready intermediate image cannot be used for an unidentified slot. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    const unsigned before = between_shown();
    v.lose_slot = 1;
    run(REPLAY(1), 1);
    CHECK(between_shown() == before, "showed an image after losing the queue serial");

    /* A blocked intermediate presentation cannot use the newest tick to
     * erase an overrun of the original promise. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    v.between_ns = 2 * R + MS;
    run(REPLAY(1), 1);
    settle(2 * R);
    CHECK(mid.overran == 1, "missed the original deadline");
}

/* The renderer finished the original but its estimate rejected the second
 * submission. The next affordable step must not be hidden by a long pause.
 * An actual timeout waiting for the original still needs the long pause. */
static void check_estimates(void)
{
    for (int predicted = 0; predicted < 2; ++predicted) {
        BEGIN();
        run(REPLAY(1, .cut = 1), 4);
        const unsigned shown = between_shown(), draws_before = v.draws;
        v.estimate_only = predicted;
        v.result = PC_VK_BETWEEN_NO_TIME;
        run(REPLAY(1), 24);
        CHECK(between_shown() == shown, "presented a rejected picture");
        const unsigned tries = v.draws - draws_before;
        v.estimate_only = 0;
        v.result = PC_VK_BETWEEN_DRAWN;
        run(REPLAY(1), 3);
        settle(R);
        if (predicted) {
            CHECK(tries >= 8 && tries < 24 && between_shown() > shown, "%u estimates, %u resumed", tries,
                  between_shown() - shown);
        } else CHECK(tries < 8 && between_shown() == shown, "ignored a real timeout");
        CHECK(!mid.delayed && !mid.overran, "cost an original");
        EXPECT(2, 2, NOW);
        EXPECT(3, id, LATER);
    }
}

static void check_training(void)
{
    const int saved = between_replays;
    between_training = 1;
    between_replays = 0;
    BEGIN();
    Picture pan = { .phase = PC_TAG_PHASE_LOAD, .sequence = 17, .training = PAN,
                    .late_interval = 1, .cut = 1, .work = 3 * MS };
    run(pan, 4);
    CHECK(between_shown() == 3, "loading gave %u", between_shown());
    pan.phase = PC_TAG_PHASE_INPUT_WAIT;
    ++pan.sequence;
    run(pan, 3);
    CHECK(between_shown() == 5 && !between_on && !mid.recording, "crossed phases or kept recording");
    pan.cut = 0;
    pan.training = PAN_OPEN;
    run(pan, 1);
    pan.training = PAN;
    run(pan, 2);
    CHECK(between_shown() == 6, "paired across a missing overlay");
    pan.training = PAN_MIXED;
    run(pan, 1);
    CHECK(!mid.step[0]->n && !mid.step[0]->banks, "kept a partial pose");
    pan.training = PAN;
    pan.interval = 1;
    run(pan, 1);
    const unsigned reads = pose_reads;
    run(OF(INTRO, 2), 3);
    run(LIVE(1), 3);
    CHECK(between_shown() == 6 && pose_reads == reads && !between_on && !mid.recording,
          "unmarked Training or lesson captured");
    pan.phase = PC_TAG_PHASE_REACTION;
    pan.interval = 2;
    ++pan.sequence;
    pan.cut = 1;
    run(pan, 2);
    CHECK(between_shown() == 6 && !mid.step[0]->n, "accepted a result with no visible player");
    pan.training = RESULT;
    run(pan, 3);
    CHECK(between_shown() == 8 && !between_on && !mid.recording, "result gave %u", between_shown() - 6);
    pan.training = PAN_OPEN;
    pan.cut = 0;
    run(pan, 1);
    CHECK(between_shown() == 8 && !mid.step[0]->n, "result crossed incomplete picture");
    EXPECT(2, id, NOW);

    /* A confirmed load can start with unfinished work. A repeated stall
     * restarts recovery, and the first real attempt ends this exception. */
    BEGIN();
    Picture load = { .phase = PC_TAG_PHASE_LOAD, .sequence = 21, .training = PAN, .late_interval = 1 };
    Picture slow = load;
    slow.work = 34 * MS;
    run(slow, 3);
    CHECK(mid.past_pan && !mid.attempted && mid.plan.calm == BT_OPENING_CALM,
          "marked load took %u steps to recover", mid.plan.calm);
    run(load, 1);
    run(slow, 1);
    run(load, 2);
    CHECK(!mid.attempted && !mid.plan.calm, "need two consecutive punctual load originals");
    run(load, 1);
    CHECK(mid.attempted == 1 && mid.shown == 1 && !mid.delayed, "marked load did not resume");
    run(slow, 1);
    CHECK(mid.plan.calm == BT_CALM, "short Training pause after an actual attempt");
    BEGIN();
    run(slow, 3);
    between_late(BETWEEN_CLOCK, 3 * MS, mid.phase, mid.sequence);
    run(slow, 1);
    CHECK(mid.plan.calm == BT_CALM && !mid.attempted, "load shortened a clock recovery");
    for (unsigned i = 0; i < 2; ++i) {
        BEGIN();
        slow.phase = i ? PC_TAG_PHASE_REACTION : PC_TAG_PHASE_INPUT_WAIT;
        slow.training = i ? RESULT : PAN;
        run(slow, 3);
        CHECK(!mid.attempted && mid.plan.calm == BT_CALM, "short pause in Training phase %u", slow.phase);
    }
    between_training = 0;
    between_replays = saved;
}

static void check_endpoints(void)
{
    BEGIN();
    const PcFrameTag pan = { .phase = PC_TAG_PHASE_INTRO, .sequence = UINT32_MAX };
    CHECK(between_wanted(&pan), "opening pan disabled");
    run(REPLAY(1, .cut = 1), 4);
    CHECK(!between_wanted(&pan), "mistook a later transition for the opening pan");
    const unsigned before = between_shown();
    run(REPLAY(1, .unstepped = 1), 1);
    CHECK(!mid.step[0]->n && before == between_shown(), "used a repeated original");
    run(REPLAY(1), 1);
    CHECK(before == between_shown(), "paired across a held update");
    run(REPLAY(1), 1);
    settle(R);
    CHECK(before + 1 == between_shown(), "did not resume on two whole steps");
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);

    BetweenStep *p = mid.step[0];
    PcFrameTag t = current;
    t.flags = PC_TAG_WHOLE;
    CHECK(between_endpoint(p, &t), "missed a whole step");
    ++t.update;
    CHECK(!between_endpoint(p, &t), "mismatched update");
    t.update = p->update;
    t.phase = PC_TAG_PHASE_REACTION;
    CHECK(!between_endpoint(p, &t), "mismatched phase");
    t.phase = p->phase;
    t.valid &= ~PC_TAG_HAS_SEQUENCE;
    CHECK(!between_endpoint(p, &t), "unknown sequence");
    t.valid |= PC_TAG_HAS_SEQUENCE;
    t.flags |= PC_TAG_MIXED;
    CHECK(!between_endpoint(p, &t), "mixed endpoint");
    t.flags = PC_TAG_INTERMEDIATE;
    CHECK(!between_endpoint(p, &t), "intermediate endpoint");
    t = (PcFrameTag){ .valid = PC_TAG_HAS_INTERVAL, .interval = 2 };
    p->phase = PC_TAG_PHASE_INTRO;
    p->sequence = UINT32_MAX;
    CHECK(between_endpoint(p, &t), "unmarked opening pan");
    t.valid |= PC_TAG_HAS_PHASE;
    t.phase = PC_TAG_PHASE_PAUSED;
    CHECK(!between_endpoint(p, &t), "pause in the opening pan");
}

/* A refusal ends that picture. The title's copy can also take a ready
 * intermediate, so leaving it ready would silently retry it there. */
static void check_refused_turn(void)
{
    for (int busy = -1; busy <= 1; busy += 2) {
        BEGIN();
        run(REPLAY(1, .cut = 1), 4);
        const unsigned shown = between_shown(), draws_before = v.draws;
        const unsigned samples = mid.present.n;
        v.reject_host = busy;
        run(REPLAY(1), 1);
        CHECK(v.draws == draws_before + 1 && !v.took && between_shown() == shown, "retried a refused image");
        CHECK(mid.present.n == samples, "refusal counted as a hand-over");
        v.reject_host = 0;
        run(REPLAY(1), 1);
        settle(R);
        CHECK(between_shown() == shown + 1 && !mid.delayed, "lost the next turn");
        EXPECT(2, 2, NOW);
        EXPECT(3, id, LATER);
    }

    /* The previous original is due while drawing the next intermediate.
     * Losing it changes the plan even though this draw finished on time. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 4);
    const unsigned shown = between_shown(), draws_before = v.draws;
    v.window_refuses = 1;
    run(REPLAY(1, .work = 14 * MS), 1);
    v.window_refuses = 0;
    CHECK(v.draws == draws_before + 1 && mid.left_out == 1 && mid.plan.calm, "did not see the loss during drawing");
    CHECK(between_shown() == shown && !v.took, "showed an image without its earlier original");
    run(REPLAY(1), BT_CALM + 1);
    settle(R);
    CHECK(between_shown() == shown + 1 && mid.delayed == 1, "did not resume after the pause");
    EXPECT(6, id, LATER);

    /* A late hand-over with display feedback still pending. The pending
     * intermediate must not follow less than half a refresh behind it. */
    BEGIN();
    v.display = 1;
    run(REPLAY(1, .cut = 1), 4);
    const unsigned count = between_shown();
    v.late_ns = 9 * MS;
    run(REPLAY(1, .work = 14 * MS), 1);
    CHECK(between_doubt() && between_shown() == count && !v.took, "crowded the previous original");
    v.late_ns = 0;
    settle(R);
    EXPECT(6, 6, LATER);
}

/* A beat or image learned on one display cannot be handed to the next. */
static void check_change_display(void)
{
    BEGIN();
    phase = 1400000;
    tells = v.display = 1;
    run(REPLAY(1, .cut = 1), 5);
    const unsigned shown = between_shown();
    CHECK(mid.hold.lead, "first display had no lead");
    ++display_generation;
    tells = v.display = 0;
    run(REPLAY(1), 1);
    CHECK(between_shown() == shown && !mid.hold.lead, "inherited the previous display's beat");
    CHECK(!mid.present.n, "inherited the previous display's hand-over times");
    run(REPLAY(1), 1);
    CHECK(between_shown() == shown + 1, "did not recover on the new display");
    v.change_display = 1;
    const unsigned before = between_shown();
    run(REPLAY(1), 1);
    CHECK(between_shown() == before && !v.ready, "used an image after the display changed");
    v.change_display = 0;
    run(REPLAY(1), 1);
    settle(R);
    CHECK(between_shown() == before + 1 && !mid.delayed && !mid.left_out, "lost an original or the next turn");
}

/* Changing the timing source can retire a display-only refusal once. It
 * cannot erase delays caused by the renderer, or serve as display feedback. */
static void check_display_recovery(void)
{
    BEGIN();
    tells = v.display = 1;
    run(SCENE(3, .cut = 1), 12);
    for (unsigned i = 0; i < 2; ++i) {
        v.missed = id + 1;
        run(SCENE(3), 10);
    }
    const unsigned stopped = between_shown();
    run(SCENE(3), 10);
    CHECK(mid.plan.ended && mid.delayed == 2 && between_shown() == stopped, "retried on the same display");
    ++display_generation;
    run(SCENE(3), 10);
    CHECK(mid.plan.ended, "resizing the window counted as a new output");
    ++display_output;
    ++display_generation;
    v.display = 0;
    run(SCENE(3), 10);
    CHECK(mid.plan.ended, "silence counted as display feedback");
    v.display = 1;
    tells = 0;
    run(SCENE(3), 10);
    CHECK(mid.plan.ended, "no fixed refresh to confirm");
    tells = 1;
    v.disabled = 1;
    run(SCENE(3), 10);
    CHECK(mid.plan.ended, "resumed on an unsuitable window");
    v.disabled = 0;
    run(SCENE(3), 5);
    run(SCENE(3, .unstepped = 1), 1);
    run(SCENE(3), 5);
    CHECK(mid.plan.ended && between_shown() == stopped, "joined two short runs over a repeated pose");
    run(SCENE(3), 6);
    CHECK(!mid.plan.ended && mid.plan.delays == 2 && between_shown() > stopped, "stuck on the previous display");
    v.missed = id + 1;
    run(SCENE(3), 5);
    CHECK(mid.plan.ended && mid.delayed == 3, "forgave another miss after resuming");
    ++display_output;
    ++display_generation;
    run(SCENE(3), 12);
    CHECK(mid.plan.ended, "more than one retry in the passage");
    EXPECT(2, id, NOW);

    BEGIN();
    v.busy = 1;
    run(SCENE(3, .cut = 1), 12);
    v.busy = 0;
    tells = v.display = 1;
    ++display_output;
    ++display_generation;
    run(SCENE(3), 12);
    CHECK(mid.plan.ended && between_shown() == 1, "forgot waiting for the intermediate");

    /* The last flip belongs to A even if the host has just moved to B.
     * Neither going back to A nor a third output can inherit B's retry. */
    BEGIN();
    const uintptr_t original = display_output;
    tells = v.display = 1;
    run(SCENE(5, .cut = 1), 12);
    v.missed = id + 1;
    run(SCENE(5), 10);
    v.move_after_flip = v.missed = id + 1;
    run(SCENE(5), 2);
    CHECK(mid.plan.ended && mid.recovery.refused == original, "charged the new output for an old flip");
    const unsigned before = between_shown();
    run(SCENE(5), 10);
    CHECK(!mid.plan.ended && between_shown() > before, "lost the new output's clean run");
    ++display_generation;
    run(SCENE(5), 3);
    CHECK(!mid.plan.ended, "resize revoked a valid retry on the same output");
    const unsigned accepted = between_shown();
    display_output = original;
    ++display_generation;
    run(SCENE(5), 10);
    display_output = original + 2;
    ++display_generation;
    run(SCENE(5), 10);
    CHECK(mid.plan.ended && between_shown() == accepted, "retry followed the window to another output");
    run(SCENE(6, .cut = 1), 4);
    CHECK(!mid.plan.ended && between_shown() > accepted, "old output block crossed a sequence");
    EXPECT(2, id, NOW);
}

/* A late tick, one that is left out and a clock that says nothing. None of it
 * is the doing of the picture in between, and a replay stays one tick behind. */
static void check_clock(void)
{
    for (int replay = 0; replay < 2; ++replay)
        for (int skip = 0; skip < 2; ++skip) {
            BEGIN();
            run(replay ? REPLAY(1, .cut = 1) : SCENE(3, .cut = 1), 12);
            const unsigned shown = between_shown();
            jitter = skip ? (int)R : 5 * (int)MS;
            run(replay ? REPLAY(1) : SCENE(3), 1);
            jitter = 0;
            const uint64_t late = id;
            run(replay ? REPLAY(1) : SCENE(3), 20);
            settle(R);
            EXPECT(2, 2, NOW);
            EXPECT(3, late - 1, replay ? LATER : NOW);
            EXPECT(late + 1, id, replay ? LATER : NOW);
            const int64_t at = behind(late), want = (int64_t)((replay ? R : 0) + (skip ? R : replay ? 0 : 5 * MS));
            CHECK(at >= want && at < want + (int64_t)MS, "%lld us after its slot", (long long)at / 1000);
            /* A replay is not handed over at the ticks, so only a beat that is left out counts there. */
            CHECK(mid.clock == (!replay || skip) && !mid.delayed && !mid.plan.ended && !mid.left_out && between_shown() > shown + 10,
                  "replay %d, skip %d: clock %u, delays %u, left out %u", replay, skip, mid.clock, mid.delayed, mid.left_out);
        }
    BEGIN();
    clock_silent = 1;
    run(REPLAY(1, .cut = 1), 10);
    run(SCENE(3, .cut = 1), 10);
    EXPECT(2, id, NOW);
    CHECK(!between_shown() && !v.draws && !mid.delayed && !mid.held_back, "%u drawn", v.draws);
    /* It stops inside a shot: the rest of that stays at its own time. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 6);
    clock_silent = 1;
    run(REPLAY(1), 1);
    clock_silent = 0;
    run(REPLAY(1), 6);
    EXPECT(2, 2, NOW);
    EXPECT(3, 7, LATER);
    EXPECT(8, id, NOW);
}

static unsigned uneven_replay_intervals(void)
{
    if (v.n<3) { CHECK(0, "missing replay frames"); return 1; }
    unsigned n = 0;
    /* The original at the cut is shown immediately. The next original
     * supplies the first possible pair. Never leave a three-refresh hole. */
    CHECK(behind(2)>=0 && behind(2)<(int64_t)MS, "late first replay original");
    const uint64_t first=refresh_of(v.shown[2].at)-refresh_of(v.shown[1].at);
    CHECK(first==R || first==2*R, "opening gap %llu", (unsigned long long)first);
    for (unsigned i = 3; i < v.n; ++i) n += refresh_of(v.shown[i].at) - refresh_of(v.shown[i - 1].at) != R;
    return n;
}

/* On a display with its refresh so long after the beats. The ticks come up to
 * 2 ms late, and so does each hand-over by a little less. How many pictures of a
 * replay did not stay for one refresh. */
static unsigned uneven(unsigned line, uint64_t at, int told, uint64_t needs, uint64_t late, unsigned pictures)
{
    begin(line);
    phase = at;
    tells = told;
    latch = needs;
    v.display = told;
    for (unsigned i = 0; i < pictures; ++i) {
        jitter = (int)(i * 7919u % 2000u) * 1000;
        v.late_ns = late ? i * 104729u % late : 0;
        run(REPLAY(1, .cut = !i), 1);
    }
    jitter = 0;
    settle(R);
    const unsigned n = uneven_replay_intervals();
    CHECK(between_shown() + 1 >= pictures && !mid.delayed && !mid.plan.ended && !mid.left_out,
          "phase %llu us, told %d: %u in between, %u delays", (unsigned long long)at / 1000, told, between_shown(), mid.delayed);
    return n;
}
static void check_display(void)
{
    /* Where it tells its refresh, none at any phase, also with hand-overs that are late. */
    for (uint64_t at = 100000; at < R; at += 100000) {
        const unsigned n = uneven(__LINE__, at, 1, 0, 1500000, 120);
        CHECK(!n && mid.hold.lead <= 5 * MS, "phase %llu us: %u uneven, lead %llu us", (unsigned long long)at / 1000, n,
              (unsigned long long)mid.hold.lead / 1000);
    }
    /* Where it does not, only a hand-over that is late itself can miss one:
     * late ticks alone are nothing. */
    for (uint64_t at = 800000; at < R; at += 100000) CHECK(!uneven(__LINE__, at, 0, 0, 0, 120), "phase %llu us", (unsigned long long)at / 1000);
    for (uint64_t at = 1800000; at < R; at += 100000) CHECK(!uneven(__LINE__, at, 0, 0, 1500000, 120), "phase %llu us", (unsigned long long)at / 1000);
    /* This one needs more time before the refresh than expected. That moves the
     * hand-over, and does not end the replay. */
    const unsigned n = uneven(__LINE__, 1400000, 1, 3500000, 1500000, 300);
    CHECK(n && n < 40 && mid.hold.moved && mid.hold.left >= 6 * MS, "%u uneven, moved %u", n, mid.hold.moved);
    /* More than can be moved for: the third that is left ends it as ever. */
    BEGIN();
    v.display = 1;
    run(REPLAY(1, .cut = 1), 10);
    for (unsigned i = 0; i < 3; ++i) { v.missed = id + 1; run(REPLAY(1), 10); }
    CHECK(mid.delayed == 3 && mid.plan.ended && !mid.hold.moved, "%u delays", mid.delayed);
}

/* The switches with which another machine's conditions are tried on this one. */
static void check_switches(void)
{
    uint64_t ns[2];
    CHECK(!between_numbers(NULL, '-', ns) && !between_numbers("", '-', ns) && !between_numbers("x", '-', ns) &&
          !between_numbers("12-", '-', ns) && !between_numbers("1-2-3", '-', ns) && !between_numbers("12:3", '-', ns) &&
          !between_numbers("-3", '-', ns) && !between_numbers("30001", '-', ns));
    CHECK(between_numbers("5000", '-', ns) == 1 && ns[0] == 5 * MS);
    CHECK(between_numbers("1400:1600", ':', ns) == 2 && ns[0] == 1400000 && ns[1] == 1600000);
    /* What is left for scenes, for a second picture that takes 2 or 4 ms. */
    static const struct { const char *room; uint64_t second; unsigned least, most; } want[] = {
        { "5000", 2 * MS, 36, 39 }, { "4800-6400", 4 * MS, 30, 39 }, { "1800-3400", 2500000, 10, 30 }, { "1800-3400", 4 * MS, 0, 0 } };
    for (unsigned i = 0; i < sizeof want / sizeof *want; ++i) {
        BEGIN();
        between_tests(want[i].room, NULL);
        v.title_ns = 6 * MS;
        v.rest_ns = 300000;
        v.second_ns = want[i].second;
        run(SCENE(3, .cut = 1), 40);
        EXPECT(2, id, NOW);
        CHECK(between_shown() >= want[i].least && between_shown() <= want[i].most && !mid.delayed,
              "room %s: %u of 39", want[i].room, between_shown());
        run(LIVE(1), 4);
        run(REPLAY(1, .cut = 1), 20);
        CHECK(!mid.delayed && !between_test.phased, "replays are not held back");
    }
    /* A display that tells nothing, with the refresh 1.4 ms after the beat and
     * hand-overs up to 1.6 ms late. */
    for (int on = 0; on < 2; ++on) {
        BEGIN();
        phase = 1400000;
        between_tests(NULL, on ? "1400:1600" : "14000:1600");
        for (unsigned i = 0; i < 300; ++i) {
            jitter = (int)(i * 7919u % 2000u) * 1000;
            run(REPLAY(1, .cut = !i), 1);
        }
        jitter = 0;
        settle(R);
        const unsigned n = uneven_replay_intervals();
        CHECK((on ? !n && mid.hold.lead == 2600000 : n > 20 && !mid.hold.lead) && between_shown() == 299 && !mid.delayed,
              "refresh known %d: %u uneven of %u, lead %llu us", on, n, between_shown(), (unsigned long long)mid.hold.lead / 1000);
    }
    between_tests(NULL, NULL);
}

/* During loading the original may not make its own tick. The probe
 * recognizes the opening pan, the actual presents still have no tags. */
static void check_opening_recovery(void)
{
    const Picture early = { .opening=1,.unknown=1 }, late = { .opening=1,.unknown=1,.work=34*MS };
    BEGIN();
    run(late,4);
    CHECK(mid.phase == PC_TAG_PHASE_INTRO && mid.sequence == UINT32_MAX && !mid.past_pan &&
          !mid.attempted && mid.plan.calm == 2, "opening load pause %u",mid.plan.calm);
    run(early,1);
    run(late,1);
    run(early,2);
    CHECK(!mid.attempted && !mid.plan.calm, "two consecutive punctual originals before a retry");
    run(early,1);
    CHECK(mid.attempted == 1 && mid.shown == 1 && !mid.delayed, "did not recover the opening pan");
    run(late,1);
    CHECK(mid.plan.calm == BT_CALM, "shortened a normal pause after an attempt");
    run(early,BT_CALM);
    CHECK(mid.attempted == 1 && !mid.plan.calm, "retried early after a real attempt");
    run(early,1);
    CHECK(mid.shown == 2 && !mid.delayed, "did not recover after the normal pause");

    BEGIN();
    run(late,3);
    between_late(BETWEEN_CLOCK,3*MS,mid.phase,mid.sequence);
    run(late,1);
    CHECK(mid.clock && mid.plan.calm == BT_CALM && !mid.attempted, "shortened a clock recovery");
}

/* A step without room costs itself. */
static void check_room(void)
{
    BEGIN();
    run(SCENE(3, .cut = 1), 6);
    const unsigned shown = between_shown();
    for (unsigned i = 0; i < 40; ++i) run(SCENE(3, .work = i % 4 ? 9 * MS : 17 * MS), 1);
    CHECK(between_shown() == shown + 30 && !mid.delayed && !mid.plan.calm, "%u of 40", between_shown() - shown);
    EXPECT(2, id, NOW);
    /* In a replay too, and the rest is as late as ever. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 6);
    const unsigned first = between_shown();
    for (unsigned i = 0; i < 40; ++i) run(REPLAY(1, .work = i % 4 ? 9 * MS : 30 * MS), 1);
    settle(R);
    CHECK(between_shown() >= first + 28, "%u of 40", between_shown() - first);
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);

    /* Presentation starts at the turn. When the lead covers its measured
     * cost and the original's margin, finishing just before the turn fits.
     * The same estimate must fail if the lead is short, or work is late. */
    for (unsigned mode = 0; mode < 7; ++mode) {
        BEGIN();
        phase = mode == 3 ? 5 * MS : mode == 1 ? 1900000 : mode == 6 ? 400000 : 1400000;
        tells = 1;
        if (mode == 4) v.between_ns = 500000;
        if (mode == 6) v.between_ns = 1500000;
        run(REPLAY(1, .cut = 1), 6);
        const uint64_t lead = mid.hold.lead, turn = between_turn_of(&mid.hold);
        const uint64_t present = between_expect(&mid.present, MS);
        CHECK(lead == (mode == 3 ? 0 : 4 * MS - phase) && present == 200000 + v.between_ns,
              "setup lead %llu present %llu", (unsigned long long)lead, (unsigned long long)present);
        const unsigned before = between_shown();
        if (mode == 5) wake_late_at = turn;
        /* An estimate may fall after repeated misses. This does not
         * make a 700/1700 us hand-over fit into 600/1600 us. */
        for (unsigned i = 0; i < (mode == 4 || mode == 6 ? 20u : 1u); ++i) {
            const uint64_t next = between_turn_of(&mid.hold);
            const uint64_t work = next - now - v.title_ns - v.second_ns - 100000 + (mode == 2 ? 200000 : 0);
            run(REPLAY(1, .work = work), 1);
            CHECK(v.waiting && v.kept == id && v.kept_due == next + R, "moved the original %u", mode);
        }
        wake_late_at = 0;
        CHECK(between_shown() == before + !mode && !mid.delayed, "replay turn with margin %u", mode);
        if (!mode) CHECK(v.shown[v.n-1].at == turn + present, "moved the turn");
        if (mode == 5) CHECK(!v.ready, "late wake kept an obsolete image");
        if (mode == 6) CHECK(between_expect(&mid.estimate, MS) == MS && between_expect(&mid.present, MS) == present,
                             "misses changed the measured hand-over");
        settle(R);
    }
}

/* A picture that is complete just after a tick, when its slot is not told yet. */
static void check_untold(void)
{
    for (uint64_t late = 300000; late <= 900000; late += 300000) {
        BEGIN();
        run(REPLAY(1, .cut = 1), 2);
        untold = late;
        run(REPLAY(1, .work = R + 100000), 30);
        CHECK(between_shown() == 31 && !mid.delayed, "told %llu us after: %u of 31", (unsigned long long)late / 1000, between_shown());
        settle(R);
        EXPECT(2, 2, NOW);
        EXPECT(3, id, LATER);
        BEGIN();
        run(SCENE(3, .cut = 1), 2);
        untold = late;
        run(SCENE(3), 30);
        CHECK(between_shown() == 31 && !mid.delayed, "told %llu us after: %u of 31", (unsigned long long)late / 1000, between_shown());
        EXPECT(2, id, NOW);
    }
    untold = 0;
}

/* A close-up with many draws: 6 ms on the GPU, and complete 3 ms before the
 * refresh in between. In parts only the last 1.5 ms are left, and the second one
 * takes 2.5. What scenes and replays take is known apart. */
static void check_heavy(void)
{
    for (int parts = 0; parts < 2; ++parts) {
        BEGIN();
        v.title_ns = 6 * MS;
        v.second_ns = 2500000;
        v.rest_ns = parts ? 1500000 : 0;
        run(SCENE(3, .cut = 1, .work = 13600000), 40);
        EXPECT(2, id, NOW);
        CHECK((parts ? between_shown() > 30 : !between_shown()) && !mid.delayed, "in parts %d: %u of 39", parts, between_shown());
    }
    CHECK(v.parts_on > 30, "%u in parts", v.parts_on);
    const BetweenCosts scene = mid.costs[0];
    v.second_ns = 5 * MS;
    run(REPLAY(1, .cut = 1), 20);
    CHECK(!memcmp(&scene, &mid.costs[0], sizeof scene) && mid.costs[1].second.n, "a replay's are another");
    v.second_ns = 2500000;
    const unsigned before = between_shown();
    run(SCENE(4, .cut = 1, .work = 13600000), 10);
    CHECK(between_shown() == before + 9, "%u of 9 after a replay", between_shown() - before);
}

/* Surfaces are only made after the title's work went to the GPU, for a step
 * that lacked them, and it answers for the time. */
static void check_prepare(void)
{
    BEGIN();
    v.missing = 40;
    run(SCENE(3, .cut = 1), 1);
    CHECK(!v.prepares, "at a cut");
    const uint64_t at = tick + 2 * R;
    run(SCENE(3), 1);
    CHECK(v.prepares == 1 && v.made == 40 && v.prepare_before <= at - 4 * MS, "made %u", v.made);
    run(SCENE(3), 5);
    CHECK(v.prepares == 1 && between_shown() == 5 && !mid.delayed, "%u in between", between_shown());
    /* A call that takes longer than all there is. */
    v.missing = 1;
    v.prepare_ns = 40 * MS;
    run(SCENE(3), 1);
    CHECK(mid.overran == 1 && mid.plan.ended, "%u", mid.overran);
    BEGIN();
    run(SCENE(3, .cut = 1), 4);
    v.missing = 1;                                      /* and one that comes to nothing */
    v.prepare_ns = 40 * MS;
    run(SCENE(3), 1);
    CHECK(mid.overran == 1, "%u", mid.overran);
}

/* The first live original after a replay deliberately reuses the canvas.
 * Only its direct successors may start their drawing in an existing wait. */
static void check_return(void)
{
    enum { NORMAL, NO_TIME, UNKNOWN, LOST, NO_HOLD, NO_GPU, LATE, STALE, REPLACED, BUSY,
           BROKEN, CHANGED, SLACK, NO_CLOCK, RESTART, BLOCKED, UNTIMED, SLOW, ENDS };
    for (int why = NORMAL; why < ENDS; ++why) {
        BEGIN();
        run(REPLAY(1, .cut = 1), 5);
        const uint64_t first = id + 1;
        phase = why == SLACK ? 8 * MS : 3 * MS;
        tells = why != NO_CLOCK;
        v.display = why == UNTIMED ? 2 : 1;
        v.repeating = why != NO_HOLD;
        v.skip_title = why == LOST;
        v.no_stamp = why == STALE;
        v.part_ns = why == SLOW ? MS : 50000;
        if (why == LATE || why == REPLACED) {
            v.feedback_ns = MS;
            v.missed = first;
            v.replaced = why == REPLACED;
        }
        run((Picture){ .phase = PC_TAG_PHASE_LIVE, .interval = 1, .cut = 1 }, 1);
        CHECK(!v.attempts && !v.waiting, "return %d: repeated original", why);
        v.repeating = v.skip_title = v.no_stamp = 0;
        if (why == NO_GPU) v.title_ns = 0;
        if (why == UNKNOWN) slot_known = 0;
        if (why == CHANGED) ++display_generation;
        if (why == RESTART) ++update;
        v.refuse_part = why == BUSY;
        v.disabled = why == BLOCKED;
        run((Picture){ .phase = PC_TAG_PHASE_LIVE, .interval = 1, .cut = why == BROKEN,
                       .work = why == NO_TIME ? R - MS : 9 * MS }, 1);
        slot_known = 1;
        v.refuse_part = v.disabled = 0;
        run(LIVE(1), 32);
        const unsigned expected = why == NORMAL ? 29 : why == SLOW ? 1 : why == UNTIMED ? 3 : 0;
        CHECK(v.returns == expected && v.attempts == expected + (why == BUSY || why == BLOCKED),
              "return %d: %u starts in %u attempts, expected %u", why, v.returns, v.attempts, expected);
        EXPECT(first + 1, id, NOW);
        const unsigned queries = slot_queries;
        run(LIVE(1), 3);
        CHECK(slot_queries == queries && !v.keeping, "return %d: more work", why);
    }
}

/* Ordinary live play costs nothing: no list, no parts, no work at the GPU. */
static void check_live(void)
{
    BEGIN();
    run(REPLAY(1, .cut = 1), 10);
    CHECK(v.parts_on, "a replay goes to the GPU in parts");
    PcFrameTag live = { .valid = PC_TAG_HAS_PHASE, .phase = PC_TAG_PHASE_LIVE };
    current = (PcFrameTag){ .valid = PC_TAG_HAS_PHASE, .phase = PC_TAG_PHASE_REPLAY, .sequence = 1 };
    between_tag(&current);
    CHECK(v.parts && v.keeping, "in it");
    between_tag(&live);
    CHECK(!v.parts && !v.keeping && !between_on, "the first live command ends it");
    run(LIVE(1), 1);
    const unsigned submits = v.submits, draws_then = v.draws, parts = v.parts_on, prepares = v.prepares;
    const unsigned queries = slot_queries;
    run(LIVE(1), 50);
    run(LIVE(2), 50);
    CHECK(slot_queries == queries, "%u optional clock lookups in live play", slot_queries - queries);
    CHECK(v.submits == submits && v.draws == draws_then && v.parts_on == parts && v.prepares == prepares && !v.keeping &&
          !mid.step[0]->n && !mid.step[1]->n, "work in live play");
    EXPECT(13, id, NOW);
    /* Nor is a replay in parts that is shown at its own time. */
    BEGIN();
    v.can_keep = 0;
    run(REPLAY(1, .cut = 1), 10);
    CHECK(!v.parts_on && !v.draws && !v.replay_ids, "%u in parts, %u IDs", v.parts_on, v.replay_ids);

    /* No command list or early submission on a FIFO-only display. A
     * capable window can still use the last pose when it comes back. */
    BEGIN();
    v.disabled = 1;
    run(SCENE(3, .cut = 1), 5);
    CHECK(!v.keeping && !v.parts_on && !v.replay_ids && !v.draws && !v.submits, "recorded while disabled");
    v.disabled = 0;
    run(SCENE(3), 2);
    CHECK(v.keeping && v.parts_on && v.replay_ids == 40 && v.draws == 1, "did not resume after FIFO");

    /* A mode change in a replay keeps the last original. It must not
     * change the delay of a shot twice when the old display comes back. */
    BEGIN();
    run(REPLAY(1, .cut = 1), 5);                        /* 2..6 */
    v.disabled = 1;
    ++display_generation;
    const unsigned recorded = v.replay_ids, attempts = v.draws;
    const unsigned parts_before = v.parts_on, submits_before = v.submits;
    run(REPLAY(1), 4);
    CHECK(!v.keeping && v.parts_on == parts_before && v.replay_ids == recorded && v.draws == attempts &&
          v.submits == submits_before, "%u extra IDs, %u parts, %u draws, %u submits on a slower display",
          v.replay_ids - recorded, v.parts_on - parts_before, v.draws - attempts, v.submits - submits_before);
    v.disabled = 0;
    ++display_generation;
    run(REPLAY(1), 3);                                  /* ..13 */
    run(REPLAY(1, .cut = 1), 4);                        /* 14..17 */
    settle(2 * R);
    EXPECT(2, 2, NOW);
    EXPECT(3, 6, LATER);
    EXPECT(7, 13, NOW);
    EXPECT(14, 14, NOW);
    EXPECT(15, 17, LATER);
}

static void check_submission_budget(void)
{
    BEGIN();
    CHECK(pc_between_title_fallback(11*MS,10*MS,6*MS) == 6*MS &&
          pc_between_title_fallback(18*MS,10*MS,6*MS) == 8*MS &&
          pc_between_title_fallback(11*MS,10*MS,0) == MS &&
          pc_between_title_fallback(9*MS,10*MS,6*MS) == PC_VK_NS_UNKNOWN,
          "mistook the final submission for a full split frame");
    /* A 3 ms draw with 4 ms left fits until the queue owner holds it
     * up for 700 us. The last 500 us are reserved for sending and waking. */
    const uint64_t need = pc_between_need(3 * MS, 256);
    CHECK(need == 3500000 && !pc_between_shortfall(10*MS,14*MS,need) &&
          !pc_between_shortfall(10500000,14*MS,need) &&
          pc_between_shortfall(10700000,14*MS,need) == 200000 &&
          !pc_between_shortfall(10700000,0,need), "lost the queue margin");
    CHECK(pc_between_share(256,6700000,500000,0) == 256 &&
          pc_between_share(256,6700000,500000,1) == 232 &&
          pc_between_share(256,2000000,4000000,0) == 512,
          "an incomplete wait reduced the expected cost");
    run(REPLAY(1, .cut = 1), 5);
    BetweenCosts *c = between_costs();
    const unsigned cpu = c->cpu.n, second = c->second.n, timed = mid.timed;
    const uint64_t recorded = mid.work.record_ns;
    v.partial_wait = 1;
    run(REPLAY(1), 1);
    CHECK(c->cpu.n == cpu && c->second.n == second && mid.timed == timed &&
          mid.work.timeouts == 1 && mid.work.record_ns == recorded + 400000,
          "mistook a partial wait for a complete measurement");
    CHECK(!mid.estimates && !v.ready && mid.work.searched, "retried as an estimate");
    v.partial_wait = 0;
    v.estimate_only = 1;
    run(REPLAY(1), 4);
    CHECK(mid.work.short_count && mid.work.short_ns == 200000u * mid.work.short_count,
          "lost the estimate deficit");
    settle(2*R);
    EXPECT(2, 2, NOW);
    EXPECT(3, id, LATER);
    between_line();
    CHECK(!mid.work.record_ns && !mid.work.searched && !mid.work.timeouts && !mid.work.short_count,
          "carried timings across sequences");
}

static void check_options(void)
{
    const struct { const char *value, *replays; int mode, pairs; } choices[] = {
        {NULL, NULL, 0, 0}, {"0", "1", 0, 0}, {"other", "1", 0, 0},
        {"pan", NULL, 1, 0}, {"pan", "1", 1, 0}, {"1", "0", 2, 0},
        {"1", NULL, 2, 1}, {"1", "1", 2, 1}
    };
    for (unsigned i = 0; i < sizeof choices / sizeof *choices; ++i) {
        PcBetweenOptions o = pc_between_options(choices[i].value, choices[i].replays);
        CHECK(o.mode == choices[i].mode && o.replays == choices[i].pairs, "window policy %u", i);
    }
}

/* Which views move. The camera of the second one is another. */
static int moves(unsigned first)
{
    const float *rows;
    unsigned n = 0;
    for (unsigned i = first; i < first + 40; ++i) n += between_bank(i + 1, 0, &rows) != 0;
    return n == 40 ? 1 : n ? -1 : 0;
}
static void check_views(void)
{
    const Picture two = REPLAY(1, .views = 1);
    struct { const char *what; Picture p; int drawn, second; } cases[] = {
        { "both known", two, 1, 1 },
        { "the second not named", two, 1, 0 },
        { "the second begins a shot", two, 1, 0 },
        { "the title does not say how many", two, 0, 0 },
        { "one view", two, 1, 1 },
    };
    cases[1].p.inset = 1u << 31;
    cases[2].p.inset = PC_TAG_VIEW_CUT;
    cases[3].p.views = 2;
    cases[4].p.views = 0;
    for (unsigned i = 0; i < 5; ++i) {
        BEGIN();
        Picture first = cases[i].p;
        first.cut = 1;
        first.inset &= 1u << 31;
        run(first, 1);
        v.draws = 0;
        /* As in picture(), up to the search. */
        run(cases[i].p, 1);
        CHECK((int)v.draws == cases[i].drawn, "%s: %u drawn", cases[i].what, v.draws);
        if (!cases[i].drawn || cases[i].p.views != 1) continue;
        /* The steps have changed places. */
        BetweenStep *const x = mid.step[0];
        mid.step[0] = mid.step[1];
        mid.step[1] = x;
        CHECK(moves(0) == 1, "%s: the first view", cases[i].what);
        CHECK(moves(40) == cases[i].second, "%s: the second view is %d", cases[i].what, moves(40));
        mid.step[1] = mid.step[0];
        mid.step[0] = x;
    }
    /* The view that fills the picture cuts by itself. */
    BEGIN();
    BetweenStep *old = mid.step[0], *new = mid.step[1];
    for (unsigned shadow = 0; shadow < 5; ++shadow) {
        for (unsigned s = 0; s < 2; ++s) {
            current = (PcFrameTag){ .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_VIEW_COUNT, .phase = PC_TAG_PHASE_REPLAY,
                                    .sequence = 1, .view_count = 2 };
            BetweenStep *const target = s ? new : old;
            mid.step[1] = target;
            target->n = target->banks = target->revision = target->cut_views = target->view_count = 0;
            between_on = 1;
            camera += 2;
            draws(0, camera, 1, 0, 1, 2, 1);            /* two shadows of players in the first */
            draws(1, camera, 0.3, s ? PC_TAG_VIEW_CUT : 0, 1, shadow ? 2 : 0, 0);
            if (shadow >= 2) draws(1, camera, 0.3, 0, 1, shadow == 3 ? 1 : 2, shadow == 4 ? 2 : 1);
        }
        mid.step[0] = old;
        for (uint32_t i = 0; i < new->n; ++i) new->draw[i].pair = BT_NONE;
        between_pair(old, new, NULL);
        const int ok = between_camera(old, new, NULL);
        /* No players, no local shadows, both local shadows, only one,
         * or two flat draws into a color surface of the same format. */
        CHECK(ok == (shadow == 0 || shadow == 2), "shadow %u: %d, %s", shadow, ok, mid.why ? mid.why : "");
        mid.still = 1;                 /* the moving body now borrows from the still view */
        CHECK(between_shared_shadow(new) == (shadow != 0 && shadow != 2),
              "shadow from the still view %u", shadow);
        new->cut_views = 1;
        CHECK(!between_camera(old, new, NULL) && !strcmp(mid.why, "cut"), "a cut of the first view");
    }
    between_on = 0;
}

static void check_view_sources(void)
{
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    between_on = 1;
    for (unsigned s = 0; s < 2; ++s) {
        BetweenStep *p = mid.step[1] = s ? b : a;
        p->n = p->banks = p->revision = p->cut_views = p->ball_views = p->view_count = 0;
        current = (PcFrameTag){ .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_VIEW_COUNT, .phase = PC_TAG_PHASE_REPLAY,
                                .sequence = 1, .view_count = 2 };
        draws(0, 2*s, 1, 0, 1, 0, 0);
        draws(1, 2*s, 0.3, 0, 1, 0, 0);
        /* A large depth target, flat text, projection and ball in the inset.
         * None determines how much of the display its camera occupies. */
        for (unsigned i = 76; i < 80; ++i) {
            float (*k)[4] = p->bank[p->draw[i].bank];
            k[58][0] = 255.5f;
            k[58][1] = -511;
        }
        p->draw[76].shadow = 1;
        memset(p->bank[p->draw[77].bank][99], 0, 3 * sizeof(float));
        p->draw[78].projected = 1;
        p->draw[79].ball = 1;
    }
    mid.step[0] = a;
    between_pair(a, b, NULL);
    b->cut_views = 2;
    CHECK(between_camera(a, b, NULL) && (mid.still & 3u) == 2, "inset hid the main view");
    float *viewport = b->bank[b->draw[40].bank][58];
    viewport[0] = 320; viewport[1] = 240;
    CHECK(!between_camera(a,b,NULL) && !strcmp(mid.why,"cut"), "missed a full-size cut");
    viewport[0] = 96; viewport[1] = 72;
    b->cut_views = 0;
    for (unsigned i = 23; i < 40; ++i) a->draw[i].shadow = 1;
    CHECK(!between_camera(a,b,NULL), "accepted a former depth pass as scenery");
    for (unsigned i = 23; i < 40; ++i) b->draw[i].shadow = 1;
    CHECK(!between_camera(a,b,NULL), "depth-only passes provided the main camera");
    for (unsigned i = 0; i < 40; ++i) a->draw[i].view = b->draw[i].view = 1;
    CHECK(!between_camera(a,b,NULL), "used an inset instead of a missing main view");
    b->n = b->banks = b->revision = b->cut_views = 0;
    draws(32, 4, 0.25, PC_TAG_VIEW_CUT, 1, 0, 0);
    between_ball_part(b, &current, NULL, 0);
    CHECK(b->n == 40 && b->draw[0].view == BT_VIEWS-1 && !(b->cut_views & 1u) && !(b->ball_views & 1u),
          "camera 32 changed the main view");
    between_on = 0;
}

/* A key collision, an equal-distance tie, the 30/150 cm boundaries and
 * an original that another part of the same player has claimed first. */
static void check_matching(void)
{
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    const float clip[4][4] = {{1}, {0,1}, {0,0,1}, {0,0,1,1}};
    memcpy(a->bank[0][96], clip, sizeof clip);
    memcpy(b->bank[0][96], clip, sizeof clip);
    for (unsigned i = 0; i < 4; ++i) mid.half[0][i][i] = 1;
    const struct { int key, x, actor; } was[] = {
        {1,100,0}, {257,0,0}, {1,-10,0}, {1,10,0}, {1,200,0}, {1,300,0}, {1,30,0},
        {2,30,0}, {3,150,129}, {4,151,130}, {5,0,130}, {6,100,131}, {6,50,131}
    };
    const uint16_t initial[] = {0,4,5,7,8,9,10,11,12};
    const uint16_t expected[] = {2,3,BT_NONE,7,8,BT_NONE,BT_NONE,BT_NONE,BT_NONE};
    a->n = sizeof was / sizeof *was;
    b->n = sizeof initial / sizeof *initial;
    for (unsigned i = 0; i < a->n; ++i)
        a->draw[i] = (BetweenDraw){ .key = was[i].key, .kind = IP_RIGID, .base = 96, .dots = 1,
                                    .actor = was[i].actor, .point = { was[i].x, 0, 0, 1 },
                                    .pair = (uint16_t)(BT_DRAWS - 1 - i) };
    for (unsigned i = 0; i < b->n; ++i) {
        b->draw[i] = a->draw[initial[i]];
        b->draw[i].pair = initial[i];
        b->draw[i].point[0] = i == 8 ? 100 : 0;
    }
    CHECK(between_settle(a, b, NULL), "interrupted without a deadline");
    for (unsigned i = 0; i < b->n; ++i)
        CHECK(b->draw[i].pair == expected[i], "draw %u paired with %u", i, b->draw[i].pair);
    CHECK(mid.again == 3 && mid.lone == 3 && mid.stiff == 2, "unexpected matching totals");
    for (unsigned i = 0; i < a->n; ++i)
        CHECK(a->draw[i].pair == BT_DRAWS - 1 - i, "changed historical draw %u", i);

    /* The last allowed poll in a dense group expires. No partial result
     * may become a drawn frame. */
    release_at = now + R;
    a->n = 400;
    for (unsigned i = 0; i < a->n; ++i) a->draw[i] = a->draw[0];
    b->n = 1;
    b->draw[0].pair = 0;
    BetweenSearch search = { .until = release_at, .display = display_generation };
    change_after = 3;
    CHECK(!between_settle(a, b, &search) && search.stop && !strcmp(search.stop, "display changed"),
          "completed after losing the display");
    release_at = 0;
    CHECK(a->draw[0].pair == BT_DRAWS - 1 && a->draw[399].pair == BT_DRAWS - 1, "partial search wrote history");
    b->draw[0].pair = 0;
    a->draw[1].point[0] = 0;
    CHECK(between_settle(a, b, NULL) && b->draw[0].pair == 1, "claims survived a cancelled search");
}

static void check_camera_motion(void)
{
    static const unsigned sizes[] = {8, 9, 12, 23, 24, 35, 61, 165, 217, 219, 237, 302, 379, BT_DRAWS};
    float points[BT_DRAWS], ordered[BT_DRAWS];
    unsigned cases = 0;
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; ++k) {
        const unsigned n = sizes[k], counts[] = {0, n / 2 - 1, n / 2, n / 2 + 1, n};
        for (unsigned j = 0; j < sizeof counts / sizeof *counts; ++j) {
            for (unsigned i = 0; i < n; ++i)
                points[i] = i < counts[j] ? (i & 1 ? 0 : nextafterf(0.2f, 0.0f)) : (i & 1 ? 0.2f : 4);
            for (unsigned i = 1; i < n; ++i) {
                const unsigned other = (i * 127u + 41u) % (i + 1);
                float x = points[i]; points[i] = points[other]; points[other] = x;
            }
            memcpy(ordered, points, n * sizeof *points);
            qsort(ordered, n, sizeof *ordered, between_order);
            CHECK(between_camera_motion(points, n) == ((double)ordered[n / 2] <= 0.2),
                  "upper median with %u of %u within the limit", counts[j], n);
            ++cases;
        }
    }
    points[3] = NAN;
    CHECK(between_camera_motion(points, 8) < 0, "NaN motion");
    points[3] = INFINITY;
    CHECK(between_camera_motion(points, 8) < 0, "infinite motion");
    printf("camera motion: %u finite comparisons, 2 invalid samples\n", cases);
}

static void check_camera_search(void)
{
    BEGIN();
    run(SCENE(3, .cut = 1), 4);
    const unsigned previous = v.draws;
    const unsigned ids = v.replay_ids;
    between_log = 1;
    mid.plan.calm = 1;
    run(SCENE(3), 1);
    CHECK(!mid.camera_status && !mid.list_status && !mid.camera_of.pairs && !v.inspections,
          "searched just to log a paused step");
    CHECK(ids && v.replay_ids == ids && mid.step[0]->n == 40 && v.keeping, "need only poses during a pause");
    v.slow_submit = 1;
    run(SCENE(3), 1);
    CHECK(v.draws == previous && v.replay_ids == ids + 40 && !v.inspections && !mid.failed && mid.limit_why &&
          !strcmp(mid.limit_why, "no time in the search"), "started drawing past the search budget");
    between_log = 0;
    EXPECT(2, id, NOW);

    /* Two equally large groups agree on different cameras. The first one
     * wins. It needs eight points in front and uses the upper median. */
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    const float clip[4][4] = {{1}, {0,1}, {0,0,1}, {0,0,1,1}};
    memcpy(a->bank[0][96], clip, sizeof clip);
    memcpy(a->bank[1][96], clip, sizeof clip);
    memcpy(b->bank[0][96], clip, sizeof clip);
    a->bank[1][96][3] = 0.5f;
    a->n = b->n = 24;
    for (unsigned i = 0; i < a->n; ++i) {
        b->draw[i] = (BetweenDraw){ .kind = IP_RIGID, .base = 96, .dots = 1, .pair = i,
                                    .point = {0, 0, i < 4 ? 1 : i < 8 ? 0 : -2, 1} };
        a->draw[i] = b->draw[i];
        a->draw[i].bank = i >= 12;
    }
    camera_sorts = 0;
    CHECK(between_camera_of(a, b, 0, NULL) && mid.camera_of.fit == 12 && mid.camera_of.measured == 8, "camera tie");
    b->draw[7].point[2] = -2;
    CHECK(!between_camera_of(a, b, 0, NULL), "accepted seven visible points");
    b->draw[7].point[2] = 0;
    a->bank[0][96][3] = 0.2f;
    CHECK(!between_camera_of(a, b, 0, NULL) && !strcmp(mid.why, "cut"), "upper median at the cut");
    CHECK(!camera_sorts && between_camera_distance() == (double)0.2f && camera_sorts == 1,
          "exact value on the first cut diagnostic");
    CHECK(between_camera_distance() == (double)0.2f && camera_sorts == 1, "same diagnostic sorted twice");
    camera_sorts = 0;
    a->bank[0][96][3] = nextafterf(0.2f, 0.0f);
    CHECK(between_camera_of(a, b, 0, NULL), "motion below the cut");
    CHECK(!camera_sorts, "%u sorts to decide camera motion without a log", camera_sorts);
    between_log = 1;
    CHECK(between_camera_of(a, b, 0, NULL) && mid.camera_of.move == (double)nextafterf(0.2f, 0.0f),
          "exact movement in the step log");
    CHECK(camera_sorts == 1, "%u sorts for one step log", camera_sorts);
    between_log = 0;
    /* Eight projected points remain usable, but an invalid ninth point
     * cannot be put in any order relative to them. */
    b->draw[8].point[2] = INFINITY;
    b->draw[8].point[1] = INFINITY;
    CHECK(!between_camera_of(a, b, 0, NULL), "invalid camera point");
    b->draw[8].point[1] = 0;
    b->draw[8].point[2] = -2;
    b->draw[0].dots = 0;
    CHECK(!between_scenery(b,&b->draw[0]), "flat transposed transform");
    b->bank[0][98][3] = 1;
    CHECK(between_scenery(b,&b->draw[0]), "perspective transposed transform");
}

static void check_actor_geometry(void)
{
    BEGIN();
    CHECK(interp_bone_row(-96.0f) == 0 && interp_bone_row(-95.0005f) == 1 &&
          interp_bone_row(93.998f) == 189 && interp_bone_row(93.9995f) < 0 &&
          interp_bone_row(-97.0f) < 0 && interp_bone_row(NAN) < 0 && interp_bone_row(INFINITY) < 0,
          "bone rows must follow ARL with three readable rows");
    const ProbeProgram pose = { .kind = IP_SKINNED, .n_index = 1, .input = {1} };
    float verts[24] = {0};
    uint16_t order[] = {0,1,2};
    const uint64_t key = between_actor_key(9, &pose, verts, 3, 3, order, 3);
    verts[12] = 3;
    CHECK(key != between_actor_key(9, &pose, verts, 3, 3, order, 3), "bone assignment ignored");
    verts[12] = 0;
    verts[17] = 2;
    CHECK(key != between_actor_key(9, &pose, verts, 3, 3, order, 3), "mesh position ignored");
    verts[17] = 0;
    order[1] = 2;
    CHECK(key != between_actor_key(9, &pose, verts, 3, 3, order, 3), "mesh topology ignored");
    order[1] = 1;
    CHECK(key == between_actor_key(9, &pose, verts, 3, 3, order, 3), "stable player mesh");

    current = (PcFrameTag){ .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_PASS,
        .phase = PC_TAG_PHASE_REACTION, .sequence = 2, .update = 2, .pass = PC_TAG_PASS_OVERLAY };
    mid.recording = 1;
    const unsigned ids = v.replay_ids;
    between_draw(verts, 3, 3, 5, order, 3);
    CHECK(!mid.step[1]->n && v.replay_ids == ids, "assigned a camera to the overlay");
    current.pass = PC_TAG_PASS_SCENE;
    const unsigned addresses = address_requests;
    s_gpu.format = 0x0113;
    s_gpu.color_offset = 1;
    between_draw(verts, 3, 3, 5, order, 3);
    s_gpu.color_offset = 0;
    between_draw(verts, 3, 3, 5, order, 3);
    CHECK(mid.step[1]->n == 2 && !mid.step[1]->draw[0].shadow && mid.step[1]->draw[1].shadow &&
          v.replay_ids == ids + 2, "color and depth are different targets");
    CHECK(address_requests == addresses, "computed texture addresses for an ordinary mesh");
}

/* With a half-turn about Z the average of the two bases flattens the ball.
 * Its centre moved 150 cm and the camera zoomed, so projecting the halfway
 * position puts it at 82.5, not 90. Each material must follow the same rule. */
static void check_ball(void)
{
    const ProbeProgram saved = probe.program[1];
    enum { COLUMNS, DOTS, MISSING, PARTIAL, WRONG_VIEW, WRONG_PROJECTION, SEEK, LEAP, CUT, HELD,
           STALE, SHADOW, MATERIAL, TEXTURE, SINGULAR, UNSUPPORTED, CAMERA_ONLY, PRODUCT,
           OTHER_PLANE, WRONG_RECEIVER, OTHER_MODEL, HELD_SHADOW, FAULTS };
    for (unsigned fault = 0; fault < FAULTS; ++fault) {
        BEGIN();
        const int dots = fault == DOTS;
        probe.program[1].dots = (uint8_t)dots;
        BetweenStep *a = mid.step[0], *b = mid.step[1];
        a->cut_views = b->cut_views = 0;
        for (unsigned s = 0; s < 2; ++s) {
            mid.step[1] = s ? b : a;
            mid.recording = (int)s;
            /* Fault cases stay inside the generic 30 cm radius where possible. */
            const float spin = s && fault <= DOTS ? -1 : 1, zoom = s ? 1.2f : 1;
            const float x = !s ? 0 : fault == LEAP ? 350 : (fault == CAMERA_ONLY || fault == PRODUCT) ? 1 :
                            fault <= DOTS ? 150 : 5;
            float world[4][4] = { {spin}, {0,spin}, {0,0,1}, {x,0,0,1} };
            if (s && fault == SINGULAR) world[1][1] = 0;
            const float clip[4][4] = { {spin * zoom,0,0,x * zoom}, {0,spin}, {0,0,1,990}, {0,0,1,1000} };
            PcReplayBall pose = { .camera = { {zoom}, {0,1}, {0,0,1,1}, {0,0,990,1000} } };
            memcpy(pose.world, world, sizeof world);
            for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) pose.clip[c][r] = clip[r][c];
            if (s && fault == PRODUCT) pose.clip[3][0] = 0;
            current = (PcFrameTag){ .version = PC_FRAME_TAG_VERSION, .phase = PC_TAG_PHASE_REPLAY, .sequence = 94 + fault,
                .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_PASS | PC_TAG_HAS_VIEW,
                .flags = PC_TAG_WHOLE, .pass = PC_TAG_PASS_BALL, .update = 1 + s + (s && fault == SEEK) };
            if (s && fault == CUT) current.flags |= PC_TAG_VIEW_CUT;
            if (s && fault == WRONG_VIEW) current.view = 1;
            if (!(s && fault == MISSING)) CHECK(replay_ball_publish(&balls, &current, PC_BALL_VISIBLE, &pose), "publish");
            if (s && fault == STALE) {
                PcFrameTag later = current;
                later.update += REPLAY_BALL_HISTORY;
                CHECK(replay_ball_publish(&balls, &later, PC_BALL_VISIBLE, &pose) && !read_ball(&current, &pose), "stale world");
            }
            current.view = 0;
            if (s && fault == HELD) current.pass = PC_TAG_PASS_BALL_HELD;
            memset(bank, 0, sizeof bank);
            for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c)
                bank[96+r][c] = dots ? clip[r][c] : clip[c][r];
            memcpy(bank[100],world,sizeof world);
            if (s && fault == WRONG_PROJECTION) bank[99][0] += 30;
            if (s && (fault == CAMERA_ONLY || fault == PRODUCT)) bank[99][0] = 0;  /* VP alone */
            ++bank_revision;
            for (unsigned i = 0; i < 2; ++i) {
                const uint16_t tri[3] = {0,1,2};
                const float pts[12] = {0,1,0,1, 1,0,0,1, 0,0,1,1};
                if (s && i && fault == PARTIAL) break;
                mesh = i + (s && i && fault == MATERIAL ? 30 : 0);
                texture = s && i && fault == TEXTURE ? 456 : 0;
                s_gpu.format = 0x0113u;
                s_gpu.color_offset = !(s && i && fault == SHADOW);
                probe.program[1].kind = s && i && fault == UNSUPPORTED ? IP_ODD : IP_RIGID;
                between_draw(pts, 3, 1, 5, tri, 3);
                texture = 0;
            }
            if (fault == COLUMNS || fault >= OTHER_PLANE) {
                const uint16_t tri[3] = {0,1,2};
                const float pts[12] = {0,1,0,1, 1,0,0,1, 0,0,1,1};
                pose.ground = s && fault == OTHER_PLANE ? 3 : 2;
                pose.camera[1][1] = pose.clip[1][1] = 0;
                pose.camera[3][1] = pose.clip[3][1] = s && fault == WRONG_RECEIVER ? 4 : pose.ground;
                if (s && fault == OTHER_MODEL) pose.world[3][1] = 2;
                current.pass = s && fault == HELD_SHADOW ? PC_TAG_PASS_BALL_SHADOW_HELD : PC_TAG_PASS_BALL_SHADOW;
                CHECK(replay_ball_publish(&balls, &current, PC_BALL_SHADOW, &pose), "publish shadow");
                memcpy(bank[96], pose.clip, sizeof pose.clip);
                memcpy(bank[100], pose.world, sizeof pose.world);
                ++bank_revision;
                mesh = 4;
                between_draw(pts, 3, 1, 5, tri, 3);
            }
        }
        for (unsigned i = 0; i < 4; ++i) mid.half[0][i][i] = i ? 1 : 0.5 * (1 + 1 / 1.2);
        CHECK(between_pair(a, b, NULL) && between_settle(a, b, NULL), "ball search %u", fault);
        if (fault == COLUMNS) CHECK(mid.ball_shadows == 1 && b->n == 3, "missing projected group");
        if (fault >= OTHER_PLANE) CHECK(mid.ball_shadow_kept == 1 && !mid.ball_pairs, "ignored receiver %u", fault);
        const float *rows = NULL;
        for (unsigned i = 0; i < b->n; ++i) {
            if (fault > DOTS) {
                CHECK(b->draw[i].pair == BT_NONE && !between_bank(i+1, 0, &rows),
                      "partial ball movement, fault=%u draw=%u", fault, i);
                continue;
            }
            CHECK(b->draw[i].pair == i && between_bank(i+1, 0, &rows) && rows &&
                  fabs(mid.out[96][0]+1.1) < 1e-5 &&
                  (i == 2 ? mid.out[97][1] == 0 && mid.out[99][1] == 2 : mid.out[97][1] == -1) &&
                  fabs((dots ? mid.out[96][3] : mid.out[99][0])-82.5) < 1e-4 &&
                  mid.out[103][0] == (dots ? 150 : 75), "ball centre, spin or lighting %u/%u", fault, i);
        }
    }
    probe.program[1] = saved;
}

/* Two lights exchange ranks while the player, ball and camera all move.
 * Averaging the two already projected cameras would skew the result. */
static void check_ball_cast(void)
{
    enum { LIT, SIMPLE, LOST, HELD, OTHER_PLAYER, OTHER_LIGHT, AMBIGUOUS, OFFSET, DIRECTION, RECEIVER,
           OTHER_CAMERA, SWITCH, FAR_PLAYER, WRONG_PRODUCT, CASES };
    const ProbeProgram saved = probe.program[1];
    probe.program[1].dots = 0;
    for (unsigned fault = 0; fault < CASES; ++fault) {
        BEGIN();
        BetweenStep *a = mid.step[0], *b = mid.step[1];
        for (unsigned s = 0; s < 2; ++s) {
            mid.step[1] = s ? b : a;
            mid.recording = (int)s;
            current = (PcFrameTag){ .version = PC_FRAME_TAG_VERSION, .phase = PC_TAG_PHASE_REPLAY, .sequence = 450+fault,
                .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_PASS | PC_TAG_HAS_VIEW,
                .flags = PC_TAG_WHOLE, .update = 1+s };
            const float x = s ? 90 : 10, y = s ? 6 : 2, zoom = s ? 1.2f : 1;
            for (unsigned i = 0; i < (fault == SIMPLE || (fault == LOST && s) ? 2u : 3u); ++i) {
                const unsigned group = i ? PC_BALL_CAST+i-1 : PC_BALL_VISIBLE;
                current.pass = i ? PC_TAG_PASS_BALL_CAST+i-1 : PC_TAG_PASS_BALL;
                PcReplayBall pose = { .world = {{1},{0,1},{0,0,1},{x,y,0,1}},
                    .camera = {{zoom},{0,1},{0,0,1,1},{0,0,990,1000}} };
                if (i) {
                    const int simple = fault == SIMPLE || (fault == SWITCH && s);
                    const float light = fault == AMBIGUOUS || i == 1+s ? 4 : 8;
                    const float px = s ? (fault == FAR_PLAYER ? 200 : 2) : 0;
                    const float dx = light-px;
                    pose.light = (PcBallLight){ .actor=4, .tracks=2, .count=simple ? 0 : 2,
                        .source={light,10,light}, .player={px,0,px}, .direction={dx,10,dx} };
                    if (simple) pose.camera[1][1] = 0;
                    else {
                        const float projected[4][4]={{zoom*10},{-dx*zoom,0,-dx,-dx},{0,0,10,10},{0,0,9900,10000}};
                        memcpy(pose.camera,projected,sizeof projected);
                    }
                    if (s && i == 1) {
                        if (fault == HELD) current.pass = PC_TAG_PASS_BALL_CAST_HELD;
                        if (fault == OTHER_PLAYER) pose.light.actor = 3;
                        if (fault == OTHER_LIGHT) pose.light.source[0] += 1;
                        if (fault == OFFSET) pose.world[3][0] += 1;
                        if (fault == DIRECTION) pose.light.direction[0] += 1;
                        if (fault == RECEIVER) pose.camera[1][0] += 1;
                        if (fault == OTHER_CAMERA) pose.camera[3][2] += 5;
                    }
                }
                for (unsigned c=0; c<4; ++c) for (unsigned r=0; r<4; ++r) for (unsigned k=0; k<4; ++k)
                    pose.clip[c][r] += pose.camera[k][r] * pose.world[c][k];
                if (s && i == 1 && fault == WRONG_PRODUCT) pose.clip[3][0] += 5;
                CHECK(replay_ball_publish(&balls,&current,group,&pose), "cast publication %u/%u", fault, i);
                memcpy(bank[96],pose.clip,sizeof pose.clip);
                memcpy(bank[100],pose.world,sizeof pose.world);
                ++bank_revision;
                mesh = i != 0;
                s_gpu.format = 0x0113u;
                s_gpu.color_offset = 1;
                const uint16_t tri[3] = {0,1,2};
                const float pts[12] = {0,1,0,1, 1,0,0,1, 0,0,1,1};
                between_draw(pts,3,1,5,tri,3);
            }
        }
        for (unsigned i=0; i<4; ++i) mid.half[0][i][i] = i ? 1 : 0.5 * (1 + 1 / 1.2);
        CHECK(between_pair(a,b,NULL) && between_settle(a,b,NULL), "cast search %u", fault);
        CHECK(fault <= SIMPLE ? mid.ball_pairs == 1 && mid.ball_shadows == 1 :
              !mid.ball_pairs && mid.ball_shadow_kept == 1, "cast group %u", fault);
        for (unsigned i=0; i<b->n; ++i) {
            const float *rows = NULL;
            if (fault > SIMPLE) {
                CHECK(b->draw[i].pair == BT_NONE && !between_bank(i+1,0,&rows), "detached cast %u/%u", fault, i);
                continue;
            }
            const int lit = i && fault == LIT;
            const double d = i == 1 ? 7 : 3;
            CHECK(b->draw[i].pair == (lit ? 3-i : i) && between_bank(i+1,0,&rows) && rows &&
                  mid.out[103][0] == 50 && mid.out[103][1] == 4 &&
                  fabs(mid.out[99][0] - (lit ? (500-4*d)*1.1 : 55)) < 1e-4 &&
                  mid.out[99][1] == (i ? 0 : 4) && mid.out[99][3] == (lit ? 10000-4*d : 1000),
                  "cast centre %u/%u", fault, i);
        }
    }
    probe.program[1] = saved;
}

/* A bounce at (0,0), from (-80,60) to (100,50). At age 0.2 the
 * intermediate copy should be on the outgoing segment at (30,15).
 * 135030 reverses the draw order here. Other views repeat a sample. */
static void check_ball_trail(void)
{
    static const float path[][2] = { {100,50}, {0,0}, {-80,60}, {-140,120}, {-200,160} };
    enum { SINGLE, FIRST, SECOND, THIRD, LOST, RESET, WRONG_PAST, WRONG_COPY, WRONG_SHADER, UNVERIFIED, CASES };
    const ProbeProgram saved = probe.program[1];
    probe.program[1].dots = 0;
    for (unsigned trial = 0; trial < CASES; ++trial) {
        BEGIN();
        const unsigned views = trial == THIRD ? 3 : trial == FIRST || trial == SECOND ? 2 : 1;
        const unsigned copies = trial == FIRST ? 1 : views;
        BetweenStep *a = mid.step[0], *b = mid.step[1];
        for (unsigned s = 0; s < 2; ++s) {
            mid.step[1] = s ? b : a;
            mid.recording = (int)s;
            current = (PcFrameTag){ .version = PC_FRAME_TAG_VERSION, .phase = PC_TAG_PHASE_REPLAY, .sequence = 300+trial,
                .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_VIEW |
                         PC_TAG_HAS_VIEW_COUNT | PC_TAG_HAS_PASS, .view_count = views,
                .flags = PC_TAG_WHOLE, .update = 1+s };
            PcBallPath history = { .head = s ? views-1 : PC_TRAIL_RING-1 };
            for (unsigned i = 0; i < PC_TRAIL_SAMPLES; ++i) {
                const unsigned at = 1-s + (i + views - copies) / views;
                memcpy(history.xyz[i], path[at < 5 ? at : 4], sizeof path[0]);
            }
            if (s && trial == RESET) ++history.head;
            if (s && trial == WRONG_PAST) history.xyz[3][1] += 5;
            for (unsigned i = 0; i <= PC_BALL_TRAILS; ++i) {
                if (s && i == 4 && trial == LOST) continue;
                const unsigned group = i ? PC_BALL_TRAIL + i - 1 : PC_BALL_VISIBLE;
                current.pass = i ? PC_TAG_PASS_BALL_TRAIL + i - 1 : PC_TAG_PASS_BALL;
                const unsigned fifth = i && s ? 11-i : i;
                /* The title stores a single-precision running age. */
                float age = 0;
                for (unsigned k = 0; k < fifth; ++k) age += 0.2f;
                const unsigned j = (unsigned)age;
                const float f = age - j;
                float x = (1-f)*history.xyz[j][0] + f*history.xyz[j+1][0];
                const float y = (1-f)*history.xyz[j][1] + f*history.xyz[j+1][1];
                if (s && i == 4 && trial == WRONG_COPY) x += 1;
                PcReplayBall pose = { .world = {{1},{0,1},{0,0,1},{x,y,0,1}},
                    .camera = {{1},{0,1},{0,0,1,1},{0,0,990,1000}},
                    .clip = {{1},{0,1},{0,0,1,1},{x,y,990,1000}}, .path = history };
                CHECK(replay_ball_publish(&balls, &current, group, &pose), "trail publication %u/%u", trial, i);
                if (s && i == 5 && trial == UNVERIFIED) current.pass = PC_TAG_PASS_BALL_TRAIL_HELD;
                memcpy(bank[96], pose.clip, sizeof pose.clip);
                memcpy(bank[100], pose.world, sizeof pose.world);
                if (s && i == 4 && trial == WRONG_SHADER) bank[99][1] += 1;
                ++bank_revision;
                mesh = i != 0;
                s_gpu.format = 0x0113u;
                s_gpu.color_offset = 1;
                const uint16_t tri[3] = {0,1,2};
                const float pts[12] = {0,1,0,1, 1,0,0,1, 0,0,1,1};
                between_draw(pts, 3, 1, 5, tri, 3);
            }
        }
        for (unsigned i = 0; i < 4; ++i) mid.half[0][i][i] = 1;
        CHECK(between_pair(a,b,NULL) && between_settle(a,b,NULL), "trail search %u", trial);
        const float *rows = NULL;
        if (trial >= LOST) {
            for (unsigned i = 0; i < b->n; ++i)
                CHECK(!between_bank(i+1,0,&rows), "partly moved a rejected trail %u/%u", trial, i);
            continue;
        }
        static const float expected[][3][2] = {
            {{30,15}, {-56,42}, {-110,90}}, {{30,15}, {-40,30}, {-40,30}},
            {{50,25}, {30,15}, {-40,30}}, {{50,25}, {50,25}, {50,25}}
        };
        const unsigned draws_in_order[] = { 11, 6, 2 };
        for (unsigned n = 0; n < 3; ++n) {
            const unsigned draw = draws_in_order[n];
            CHECK(between_bank(draw,0,&rows) && rows &&
                  fabs(mid.out[99][0]-expected[trial][n][0]) < 1e-4 &&
                  fabs(mid.out[99][1]-expected[trial][n][1]) < 1e-4 &&
                  mid.out[99][0] == mid.out[103][0] && mid.out[99][1] == mid.out[103][1],
                  "trail %u at draw %u got %g,%g", trial, draw, mid.out[99][0], mid.out[99][1]);
        }
    }
    probe.program[1] = saved;
}

/* X zoom 1 -> 1.2, grip 0 -> 100 cm. Projecting the halfway grip places
 * it at 55, while averaging the composed endpoints puts it at 60. */
static void check_grip(void)
{
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    for (unsigned s = 0; s < 2; ++s) {
        BetweenStep *step = s ? b : a;
        step->n = 3;
        step->banks = 2;
        memset(step->bank, 0, 2 * sizeof step->bank[0]);
        const float x = s ? 100 : 0, zoom = s ? 1.2f : 1;
        const float p[4][4] = { {zoom}, {0,1}, {0,0,1,990}, {0,0,1,1000} };
        memcpy(step->bank[0][97], p, sizeof p);
        step->bank[0][0][3] = x;
        for (unsigned i = 0; i < 4; ++i) {
            step->bank[1][101+i][i] = 1;
            for (unsigned j = 0; j < 4; ++j) step->bank[1][97+i][j] = p[j][i];
        }
        step->bank[1][100][0] = zoom * x;
        step->bank[1][104][0] = x;
        step->draw[0] = (BetweenDraw){ .key = 1, .kind = IP_SKINNED, .actor = 129, .base = 97, .dots = 1,
                                       .point = {x,0,0,1}, .pair = 0 };
        step->draw[1] = (BetweenDraw){ .key = 2, .kind = IP_RIGID, .actor = 129, .base = 97, .bank = 1,
                                       .point = {0,0,0,1}, .pair = 1 };
        step->draw[2] = step->draw[1];
        step->draw[2].key = 3;
        step->draw[2].actor = 130;
        step->draw[2].pair = 2;
    }
    for (unsigned i = 0; i < 4; ++i) mid.half[0][i][i] = i ? 1 : 0.5 * (1 + 1 / 1.2);
    CHECK(between_settle(a, b, NULL) && !mid.stiff, "lost the moving player");
    const float *rows = NULL;
    CHECK(between_bank(1, 0, &rows) == 1, "missing hand");
    const float grip = mid.out[97][0] * mid.out[0][3];
    CHECK(fabs(grip - 55) < 1e-4 && between_bank(2, 0, &rows) == 1 &&
          fabs(mid.out[100][0] - grip) < 1e-4 && mid.out[104][0] == 50, "racket missed the grip");
    CHECK(between_bank(2, 0, &rows) == 2, "carried bank not reused");
    CHECK(between_bank(3, 0, &rows) == 1 && fabs(mid.out[100][0] - 60) < 1e-4,
          "reused another player's projection");
    b->bank[1][104][0] = 110;
    CHECK(between_bank(2, 0, &rows) == 1 && fabs(mid.out[100][0] - 60) < 1e-4,
          "used an unconfirmed world transform");
}

/* A racket turns 90 degrees about the grip as the camera zooms. The
 * visible mesh, its world normals, its depth shadow and a projected
 * shadow all need the same length at the midpoint. */
static void check_racket_turn(void)
{
    BEGIN();
    BetweenStep *old = mid.step[0], *now = mid.step[1];
    for (unsigned s = 0; s < 2; ++s) {
        BetweenStep *p = s ? now : old;
        p->n = p->banks = 6;
        memset(p->bank, 0, 6 * sizeof p->bank[0]);
        const double z = s ? 1.2 : 1, tx = s ? 90 : 10;
        const double model[4][4] = {{!s,-(double)s,0,tx},{s,!s},{0,0,1},{0,0,0,1}};
        const double view[3][4][4] = {
            {{z},{0,1},{0,0,1,990},{0,0,1,1000}},
            {{1,0,0,s ? 13 : 3},{0,1},{0,0,1},{0,0,0,1}},
            {{z,0,0,-3},{0,0,1},{0,0,1,990},{0,0,1,1000}}
        };
        for (unsigned v = 0; v < 3; ++v) {
            const unsigned b = 2*v;
            double clip[4][4];
            between_multiply(view[v], model, clip);
            p->draw[b] = (BetweenDraw){.kind=IP_SKINNED,.base=97,.bank=b,.pair=b,.actor=129,
                                      .dots=1,.shadow=v==1,.projected=v==2};
            p->draw[b+1] = (BetweenDraw){.kind=IP_RIGID,.base=97,.bank=b+1,.pair=b+1,.actor=129,
                                        .dots=v!=0,.shadow=v==1,.projected=v==2};
            for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
                p->bank[b][97+r][c] = (float)view[v][r][c];
                p->bank[b+1][97+(v ? r : c)][v ? c : r] = (float)clip[r][c];
                if (!v) p->bank[b+1][101+c][r] = (float)model[r][c];
            }
        }
    }
    for (unsigned i = 0; i < 4; ++i) mid.half[0][i][i] = i ? 1 : 0.5 * (1 + 1 / 1.2);
    const float *rows = NULL;
    const double h = sqrt(0.5);
    CHECK(between_subjects(old, now, NULL) && !mid.stiff, "lost turning player");
    CHECK(between_bank(2, 0, &rows) == 1 && fabs(mid.out[97][0] - 1.1*h) < 1e-5 &&
          fabs(mid.out[97][1] - h) < 1e-5 && fabs(mid.out[100][0] - 55) < 1e-5 &&
          fabs(mid.out[101][0] - h) < 1e-5 && fabs(mid.out[102][0] + h) < 1e-5 &&
          mid.out[104][0] == 50, "shortened racket, axis %.5f %.5f", mid.out[101][0], mid.out[101][1]);
    CHECK(between_bank(2, 0, &rows) == 2, "unnecessary second upload for same turn");
    CHECK(between_bank(4, 1, &rows) == 1 && fabs(mid.out[97][0] - h) < 1e-5 &&
          fabs(mid.out[97][1] + h) < 1e-5 && mid.out[97][3] == 63, "shortened depth shadow");
    CHECK(between_bank(6, 0, &rows) == 1 && fabs(mid.out[97][0] - 1.1*h) < 1e-5 &&
          fabs(mid.out[97][3] - 52) < 1e-5, "shortened projected shadow");
    now->bank[3][97][3] += 5;       /* The shadow cannot belong to this world. */
    mid.last_how = 0;
    CHECK(between_subjects(old, now, NULL) && between_bank(2, 0, &rows) == 1 &&
          mid.out[101][0] == 0.5f, "corrected only the visible racket");
    now->bank[3][97][3] -= 5;
    old->draw[5].projected = now->draw[5].projected = 2;
    mid.last_how = 0;
    CHECK(between_subjects(old, now, NULL) && between_bank(2, 0, &rows) == 1 &&
          mid.out[101][0] == 0.5f, "borrowed the other light");

    /* A 120 degree turn around (1,1,1) with uniform scale 2. */
    const double start[4][4] = {{2},{0,2},{0,0,2},{0,0,0,1}};
    double turn[4][4] = {{0,0,2},{2},{0,2},{0,0,0,1}}, out[4][4];
    CHECK(between_rigid_midpoint(start, turn, out) && fabs(out[0][0] - 4.0/3) < 1e-9 &&
          fabs(out[0][1] + 2.0/3) < 1e-9 && fabs(out[0][2] - 4.0/3) < 1e-9, "scaled oblique turn");
    turn[0][2] = -2;
    CHECK(!between_rigid_midpoint(start, turn, out), "accepted a reflection");
    turn[0][2] = 1;
    CHECK(!between_rigid_midpoint(start, turn, out), "lost a scale change");
    turn[0][2] = 2;
    turn[1][0] = NAN;
    CHECK(!between_rigid_midpoint(start, turn, out), "nonfinite axis");
    const double opposite[4][4] = {{-2},{0,-2},{0,0,2},{0,0,0,1}};
    CHECK(!between_rigid_midpoint(start, opposite, out), "ambiguous turn");
}

/* Two materials share each of three references. Only a validated
 * reference can stand in for a later mesh, and only at both endpoints. */
static void check_shared_materials(void)
{
    for (unsigned end = 0; end < 2; ++end) for (unsigned fault = 0; fault < 5; ++fault) {
        BEGIN();
        for (unsigned s = 0; s < 2; ++s) {
            BetweenStep *step = mid.step[s];
            step->n = step->banks = 6;
            for (unsigned i = 0; i < 6; ++i) {
                step->draw[i] = (BetweenDraw){ .kind = IP_SKINNED, .actor = 129, .base = 96, .dots = 1,
                    .shadow = i / 2 == 1, .projected = i / 2 == 2, .bank = (uint16_t)i, .pair = (uint16_t)i };
                float (*m)[4] = step->bank[i] + 96;
                memset(m, 0, 4 * sizeof *m);
                for (unsigned j = 0; j < 4; ++j) m[j][j] = 1;
                m[0][3] = (float)(s + i / 2);
                m[1][0] = i % 2 ? -0.0f : 0.0f;
                if (i / 2 != 1) m[3][2] = 1;
            }
        }
        BetweenStep *a = mid.step[0], *b = mid.step[1], *changed = mid.step[end];
        if (fault == 1) changed->bank[1][96][3] += 1;
        if (fault == 2) changed->bank[3][96][3] = NAN;
        if (fault == 3) changed->bank[5][99][2] = 0;
        if (fault == 4) changed->bank[1][99][2] = 0; /* flat color supplies no camera */
        CHECK(between_subjects(a, b, NULL), "interrupted material test");
        const BetweenSubject *s = &mid.subject[b->draw[0].subject];
        const int frozen = fault == 2 || fault == 3;
        CHECK(mid.stiff == (unsigned)frozen, "material veto %u/%u", end, fault);
        for (unsigned i = 0; i < b->n; ++i)
            CHECK(b->draw[i].pair == (frozen ? BT_NONE : i), "partial veto %u/%u/%u", end, fault, i);
        if (!frozen) CHECK(s->body == (fault == 1 ? BT_NONE : 1) && s->light == 3 && s->projected[0] == 5,
                           "wrong material reference %u/%u", end, fault);
    }
}

/* The first flat skinned draw is color. Only the second is the player's
 * light. The rigid shadow must use that light or stay with the body. */
static void check_actor_light(void)
{
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    for (unsigned s = 0; s < 2; ++s) {
        BetweenStep *step = s ? b : a;
        step->n = step->banks = 4;
        memset(step->bank, 0, 4 * sizeof step->bank[0]);
        for (unsigned i = 0; i < 4; ++i) {
            step->draw[i] = (BetweenDraw){ .actor = 129, .base = 96, .dots = 1, .bank = (uint16_t)i,
                .kind = i == 2 ? IP_RIGID : IP_SKINNED, .shadow = i == 1 || i == 2, .pair = (uint16_t)i };
            for (unsigned j = 0; j < 4; ++j) step->bank[i][96+j][j] = 1;
        }
        step->bank[0][96][3] = s ? 400 : 0;
        step->bank[1][96][3] = s ? 10 : 0;
        step->bank[2][96][3] = s ? 22 : 2;
        step->bank[3][99][2] = 1;
        step->bank[3][0][3] = s ? 12 : 2;
    }
    const float *rows = NULL;
    CHECK(between_subjects(a, b, NULL) && !mid.stiff, "valid shadow");
    CHECK(!between_bank(1, 1, &rows), "used a flat color draw as a shadow");
    CHECK(between_bank(3, 1, &rows) == 1 && mid.out[96][3] == 17, "wrong halfway shadow");
    CHECK(between_bank(4, 0, &rows) == 1 && mid.out[0][3] == 7, "wrong halfway body");
    for (unsigned fault = 0; fault < 4; ++fault) {
        for (unsigned i = 0; i < 4; ++i) b->draw[i].pair = (uint16_t)i;
        a->draw[0].shadow = b->draw[0].shadow = fault == 2;      /* conflicting lights */
        a->draw[1].shadow = b->draw[1].shadow = fault != 0;      /* no light */
        a->bank[1][96][0] = fault == 1 ? 0 : 1;                  /* singular */
        b->bank[1][96][0] = fault == 3 ? NAN : 1;                /* unusable */
        CHECK(between_subjects(a, b, NULL) && mid.stiff == fault + 1, "light fault %u", fault);
        for (unsigned i = 0; i < 4; ++i) CHECK(b->draw[i].pair == BT_NONE, "moved only part %u", i);
        CHECK(!between_bank(3, 1, &rows), "moved an unconfirmed shadow");
    }
}

/* A pose-only step may still reference the last three rows while it
 * is being captured. It must never supply the renderer's current bank. */
static void check_pose_bank(void)
{
    BEGIN();
    const ProbeProgram saved = probe.program[1];
    probe.program[1] = (ProbeProgram){ .kind=IP_SKINNED, .base=97, .n_index=1, .input={1} };
    BetweenStep *s = mid.step[1];
    current = (PcFrameTag){ .valid=PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE,
                            .phase=PC_TAG_PHASE_REPLAY, .sequence=41, .update=1 };
    const float point[24] = { 2,3,5,1, 93 };
    const uint16_t tri[3] = { 0,1,2 };
    memset(bank,0,sizeof bank);
    memset(s->bank[0],0,sizeof bank);
    bank[99][3] = 1;
    bank[104][0] = 42;
    bank[105][0] = 123;
    for (unsigned i=0; i<3; ++i) bank[NV2A_VSH_CONSTANTS-3+i][i] = 1;
    s_gpu.color_offset = 1;
    ++bank_revision;
    mid.recording = 0;
    between_draw(point,3,3,5,tri,3);
    CHECK(s->n == 1 && s->banks == 1 && !memcmp(s->draw[0].point,point,4*sizeof(float)), "lost high bone");
    CHECK(!memcmp(s->bank[0],bank,105*sizeof bank[0]) && !s->bank[0][105][0] &&
          !s->bank[0][NV2A_VSH_CONSTANTS-1][2], "copied unused pose rows");
    const float *rows = NULL;
    mid.recording = 1;
    CHECK(!between_bank(1,0,&rows), "uploaded an incomplete history bank");
    mid.recording = 0;
    probe.program[1].base = 106;
    between_draw(point,3,3,5,tri,3);
    CHECK(s->n == 2 && s->banks == 1 && !memcmp(s->bank[0],bank,sizeof bank),
          "lost other program rows on a shared revision");
    probe.program[1].base = 97;
    mid.recording = 1;
    between_reset_step(s);
    between_draw(point,3,3,5,tri,3);
    CHECK(s->n == 1 && !memcmp(s->bank[0],bank,sizeof bank) && between_bank(1,0,&rows) == 1,
          "recording did not restore the full bank");
    probe.program[1] = saved;
}

/* Compare all 192 rows against the original two-pass arithmetic,
 * including the viewport, the matrix, and untouched shader parameters. */
static void check_bone_banks(void)
{
    for (unsigned mode=0; mode<8; ++mode) {
        BEGIN();
        const unsigned base=96+(mode&1), dots=(mode>>1)&1, shadow=mode>>2;
        BetweenStep *a=mid.step[0], *b=mid.step[1];
        a->n=b->n=a->banks=b->banks=1;
        a->draw[0]=b->draw[0]=(BetweenDraw){ .actor=129,.subject=1,.kind=IP_SKINNED,
            .base=(uint8_t)base,.dots=(uint8_t)dots,.shadow=(uint8_t)shadow,.pair=0 };
        float (*x)[4]=a->bank[0], (*y)[4]=b->bank[0], expected[NV2A_VSH_CONSTANTS][4];
        for (unsigned i=0; i<NV2A_VSH_CONSTANTS; ++i) for (unsigned c=0; c<4; ++c) {
            x[i][c]=0.125f*(float)(4*i+c+1);
            y[i][c]=0.375f*(float)(3*i+c+1);
        }
        if (shadow) for (unsigned r=0; r<3; ++r) {
            if (dots) x[base+3][r]=y[base+3][r]=0;
            else x[base+r][3]=y[base+r][3]=0;
        }
        y[59][3]=-0.0f;
        memcpy(expected,y,sizeof expected);
        for (unsigned r=0; r<base; ++r) if (r != 58 && r != 59)
            for (unsigned c=0; c<4; ++c) expected[r][c]=0.5f*(y[r][c]+x[r][c]);
        if (!shadow) for (unsigned r=base; r<base+4; ++r)
            for (unsigned c=0; c<4; ++c) expected[r][c]=(float)(0.5*((double)y[r][c]+x[r][c]));
        memset(mid.out,0x5a,sizeof mid.out);
        const float *rows = NULL;
        CHECK(between_bank(1,shadow,&rows) == 1 && rows && !memcmp(rows,expected,sizeof expected),
              "bone bank mismatch %u",mode);
        if (!shadow) CHECK(between_bank(1,0,&rows) == 2, "bone cache miss %u",mode);
        b->draw[0].base = 59;
        CHECK(!between_bank(1,shadow,&rows), "bone palette overlaps viewport");
    }
}

/* Bone addresses and reuse of constants across draws, without a renderer. */
static void check_between_banks(void)
{
    BEGIN();
    BetweenStep *a = mid.step[0], *b = mid.step[1];
    /* A doubles replay can change constants for every mesh. */
    mid.recording = 1;
    current = (PcFrameTag){ .valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE,
                            .phase = PC_TAG_PHASE_REPLAY, .sequence = 1, .update = 1 };
    const float position[4] = { 1, 1, 1, 1 };
    const uint16_t indices[12] = {0};
    for (unsigned i = 0; i < BT_DRAWS; ++i) {
        ++bank_revision;
        between_draw(position, 100, 1, 5, indices, 12);
    }
    CHECK(!b->full && b->n == BT_DRAWS && b->banks == b->n, "only %u of %u banks", b->banks, BT_DRAWS);
    between_draw(position, 100, 1, 5, indices, 12);
    CHECK(b->full && b->banks == BT_DRAWS, "overflowed draw history");
    float (*from)[4] = a->bank[0], (*to)[4] = b->bank[0];
    memset(from, 0, sizeof a->bank[0]);
    memset(to, 0, sizeof b->bank[0]);
    const ProbeProgram p = { .n_index = 1, .input = {1} };
    float vertex[8] = {2, 3, 5, 1, 93}, point[4];
    for (unsigned i = 0; i < 3; ++i) from[NV2A_VSH_CONSTANTS - 3 + i][i] = 1;
    between_bone(&p, from, vertex, 3, point);
    CHECK(point[3] == 1 && point[0] == 2 && point[1] == 3 && point[2] == 5, "last complete bone");
    vertex[4] = 93.9995f;
    between_bone(&p, from, vertex, 3, point);
    CHECK(point[3] == 0, "biased address would run into the next bank");

    /* A rigid mesh and a racket have the same two banks. Only the racket
     * averages the world transform behind its projection. */
    a->n = b->n = 2;
    a->banks = b->banks = 1;
    for (unsigned i = 0; i < 4; ++i) {
        from[96 + i][i] = to[96 + i][i] = from[100 + i][i] = to[100 + i][i] = 1;
        mid.half[0][i][i] = 1;
    }
    from[98][3] = to[98][3] = 1;
    from[99][0] = 2;
    to[99][0] = 10;
    from[103][0] = 4;
    to[103][0] = 12;
    a->draw[0] = b->draw[0] = (BetweenDraw){ .kind = IP_RIGID, .base = 96, .pair = 0 };
    a->draw[1] = b->draw[1] = (BetweenDraw){ .kind = IP_RIGID, .base = 96, .pair = 1, .actor = 129 };
    const float *rows = NULL;
    CHECK(between_bank(1, 0, &rows) == 1 && rows == mid.out[0] && mid.out[99][0] == 6 &&
          mid.out[103][0] == 12, "rigid world");
    CHECK(between_bank(2, 0, &rows) == 1 && mid.out[103][0] == 8, "carried world");
    CHECK(between_bank(2, 0, &rows) == 2, "same carried world");
    CHECK(between_bank(1, 0, &rows) == 1 && mid.out[103][0] == 12, "rigid world after racket");
    a->draw[0].base = 100;
    CHECK(between_bank(1, 0, &rows) == 1 && mid.out[99][0] == 7, "different old base");
    a->draw[0].dots = 1;
    CHECK(between_bank(1, 0, &rows) == 1 && mid.out[99][0] == 5, "different old layout");
    b->draw[0].pair = BT_NONE;
    mid.half[0][0][3] = -2;
    CHECK(between_bank(1, 0, &rows) == 1 && mid.out[99][0] == 8, "camera without a pair");
}

int main(void)
{
#ifdef _WIN32
    _putenv("TOPSPIN_INTERP=1");
#else
    setenv("TOPSPIN_INTERP", "1", 1);
#endif
    now = 1000 * MS;
    check_options();
    between_mode();
    check_submission_budget();
    check_constant();
    check_ends();
    check_never_back();
    check_original_receipt();
    check_delays();
    check_backlog();
    check_deadlines();
    check_estimates();
    check_endpoints();
    check_training();
    check_refused_turn();
    check_change_display();
    check_display_recovery();
    check_clock();
    check_display();
    check_room();
    check_opening_recovery();
    check_untold();
    check_heavy();
    check_switches();
    check_prepare();
    check_live();
    check_return();
    check_views();
    check_view_sources();
    check_matching();
    check_camera_motion();
    check_camera_search();
    check_actor_geometry();
    check_grip();
    check_racket_turn();
    check_ball();
    check_ball_cast();
    check_ball_trail();
    check_actor_light();
    check_shared_materials();
    check_between_banks();
    check_pose_bank();
    check_bone_banks();
    printf("%s, %u errors\n", errors ? "FAILED" : "ok", errors);
    return errors != 0;
}

/* The match keeps the pace of the title. Its update is observed here and never
 * split, skipped or repeated. Verified USA Game worker. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern _Thread_local uint32_t g_eax, g_ecx, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;
extern uint64_t SDL_GetTicksNS(void);
extern void __real_sub_000EC950(void);
extern void __real_sub_000ED720(void);
extern void __real_sub_000EB620(void);
extern void __real_sub_001006C0(void);
extern void __real_sub_000F5C60(void);
extern void __real_sub_00143DE0(void);
extern void __real_sub_00143C30(void);
extern void __real_sub_00162830(void);
extern void __real_sub_000853C0(void);
extern void __real_sub_001462C0(void);
extern void __real_sub_00079C40(void);
extern void __real_sub_001B4CD0(void);
extern void sub_000EFF40_gen(void);
extern void __real_sub_0015AA70(void);
extern void __real_sub_000ED020(void);
extern void __real_sub_00016437(void);
extern void __real_sub_0001563A(void);
extern void __real_sub_00143EB0(void);
extern void __real_sub_0014C6D0(void);
extern void __real_sub_0013E4F0(void);

#define INTERVAL 0x1b939cu
#define DIRTY    0x1bbd36u
#define EVERY_VBLANK 0x80000001u
static int ready, requested, allow_intro;
static double refresh = 60;             /* vertical blanks in a second */

/* What an update did. A step advanced the replay or the clock of the scene, as
 * the title itself counts them. Without a clock to watch it is unseen. */
enum { STEP, PAUSED, HELD, UNSEEN, KINDS };

/* The end of a match and the speedometer can hold their final shot while
 * the group clock continues. Other groups keep their existing clocks. */
static int scene_can_freeze(uint32_t id)
{
    return id == 0x16 || id == 0x17 || id == 0x19;
}

typedef struct {
    uint32_t engine, group, elapsed, camera, shot, step, duration;
} ResultShot;

/* Only the guest update thread owns these objects. The loader thread must
 * never inherit its caller's match or intro scope. */
static _Thread_local struct {
    PcFramePhase phase;
    uint32_t app, sequence;
    uint32_t updates, count[KINDS];
    uint32_t closed;                    /* steps with another update after them */
    uint32_t late, director, seeks, stops, indices;
    int64_t first, last, lost;          /* starts of updates, ns of this process */
    int64_t rest[KINDS];                /* time in which nothing was due */
    int kind;                           /* of the last update */
    int stepped, clock, seen;
    uint32_t result_id, result_calls;
    ResultShot result;
    float from, to, step;               /* replay cursor */
} match;
static _Thread_local struct {
    uint32_t app;
    int fast, half, started;
} intro;

void topspin_scene_rate_init(int verified, TopspinCinematicFps preference)
{
    ready = verified;
    if (!ready) return;
    const char *trace = getenv("TOPSPIN_REPLAY_TRACE");
    topspin_motion_connect(trace && !strcmp(trace,"1"));
    const char *rate = getenv("TOPSPIN_SCENE_RATE");
    const char *loading = getenv("TOPSPIN_SCENE_RATE_INTRO");
    requested = preference == TOPSPIN_CINEMATIC_60;
    if (rate && *rate) requested = !strcmp(rate,"60") || !strcmp(rate,"force60");
    /* Same limits as the clock that paces the display. */
    const char *vblank = getenv("RECOMP_VBLANK_HZ");
    const double hz = vblank ? strtod(vblank,NULL) : 0;
    if (hz >= 1 && hz <= 1000) refresh = hz;
    allow_intro = requested && loading && !strcmp(loading,"1");
}

static int ram(uint32_t p, uint32_t n)
{
    uint64_t end = (uint64_t)p + n;
    return p >= 0x10000 && !(p & 3) && end <= g_xbox_total_ram && end <= xbox_GetMappedSize();
}

static uint8_t *address(uint32_t p)
{
    return (uint8_t *)((uintptr_t)g_xbox_mem_offset + p);
}

static uint32_t word(uint32_t p)
{
    uint32_t v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static void put(uint32_t p, uint32_t v)
{
    memcpy(address(p), &v, sizeof v);
}

static float scalar(uint32_t p)
{
    float v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static int object(uint32_t p, uint32_t n, uint32_t table)
{
    return ram(p,n) && word(p) == table;
}

static int caller(uint32_t pc, unsigned bytes)
{
    return ram(g_esp,bytes) && word(g_esp) == pc;
}

static int application(uint32_t app)
{
    return ready && object(app,0x647c,0x2366fc) && word(app+0x110) == 0x2366f8 &&
           ram(0x413530,4) && word(0x413530) == app;
}

/* 161FD0 selects the group. Its B0007 event is queued, so the event alone
 * cannot identify a shot. Check the active group and its own shot array.
 * The first tick may publish the shot inside 162830 (161BF0). */
static int result_shot(uint32_t engine, int before_update, ResultShot *out)
{
    const uint32_t app = match.app, id = match.result_id;
    if (!scene_can_freeze(id) || !application(app)) return 0;
    const uint32_t manager = word(app+0x6414);
    if (!object(manager,0x10b4,0x236c48) || word(manager+4) != 0x236c44 ||
        word(manager+0x10b0) != app+0x120 || engine != manager+0x10 ||
        word(engine) != 0x2476c8 || word(engine+0xbc) != app ||
        word(engine+0x74) != id || word(engine+0x90) != 0x1b || word(engine+0x1c4) != 0x2fdb30) return 0;
    const uint32_t groups = word(engine+0x8c), group = word(engine+0x70);
    const uint32_t camera = word(engine+0xb8), shot = word(engine+0x78);
    if (!ram(groups,4*(id+1)) || word(groups+4*id) != group ||
        !object(group,0x11,0x247440) || !*address(group+4) || !*address(group+0x10) ||
        word(group+12) > INT32_MAX || !object(camera,0x21,0x247428) ||
        word(camera+8) != engine+0x2f0 || word(camera+0x14) != engine || *address(camera+0x20)) return 0;
    *out = (ResultShot){engine,group,word(group+12),camera,shot,0,0};
    if (!shot) return 1;
    const uint32_t first = word(engine+0x7c), count = word(engine+0x80);
    if (!count || count > UINT32_MAX/0x164 || !ram(first,count*0x164) ||
        shot < first || (shot-first)%0x164 || (shot-first)/0x164 >= count ||
        word(shot) != 0x2473b4 || word(shot+0x14) != engine ||
        !*address(shot+4) || !*address(shot+0x10) || *address(shot+0x130)) return 0;
    out->step = word(shot+12);
    out->duration = word(shot+8);
    if (out->duration <= 1 || out->duration > INT32_MAX) return 0;
    /* 164AB0 can leave a non-looping shot at its duration. 165B80
     * retires it on the next call. It is never a drawable endpoint. */
    return out->step < out->duration ||
           (before_update && out->step == out->duration && !*address(shot+0x160));
}

/* 1646F0 at the freeze rewinds the shot by one before 164AB0 increments
 * it. Require the actual step, not the flag that describes its ending. */
static int result_advanced(const ResultShot *before, ResultShot *after)
{
    if (!result_shot(before->engine,0,after) || !after->shot || before->group != after->group ||
        before->elapsed+1 != after->elapsed || before->camera != after->camera) return 0;
    if (before->shot != after->shot) {
        if (after->step != 1) return 0;
        topspin_motion_discontinuity();
    } else {
        if (before->step == before->duration || before->duration != after->duration ||
            before->step+1 != after->step) return 0;
        if (memcmp(before,&match.result,sizeof *before)) topspin_motion_discontinuity();
    }
    return 1;
}

static int intro_active(void)
{
    return intro.fast && application(intro.app) && word(INTERVAL) == EVERY_VBLANK;
}

/* Only the opt-in loading path below writes to the title. */
static void set_interval(uint32_t value)
{
    put(INTERVAL,value);
    *address(DIRTY) = 1;
}

/* ---- The pace of a replay or scene -------------------------------------- */

/* The title asks for two blanks for each of these steps. */
static double step_ns(void) { return 2e9/refresh; }

static const char *name(void) { return match.phase == PC_FRAME_REPLAY ? "replay" : "scene"; }

static void begin_phase(PcFramePhase phase, uint32_t app)
{
    const uint32_t sequence = topspin_motion_begin(phase == PC_FRAME_REPLAY ? PC_TAG_PHASE_REPLAY :
                                                   PC_TAG_PHASE_REACTION,app);
    if (!sequence) return;
    match.phase = phase;
    match.app = app;
    match.sequence = sequence;
    pc_frame_stats_set_phase(phase);
    if (!topspin_motion_line()) return;
    /* hold: 60 was asked for and each image stays on screen for two blanks. */
    fprintf(stderr,"[SCENE-RATE] %s 30 reason=%s seq=%u interval=%u\n",
            name(),requested ? "hold" : "original",match.sequence,word(INTERVAL) & 7u);
}

/* All of it is measured between starts of updates on the clock of this process.
 * It tells how the match was asked to move and not what reached the display. */
static void end_phase(void)
{
    if (!match.phase) return;
    topspin_motion_end();
    const double due = match.closed*step_ns(), elapsed = (double)(match.last-match.first);
    const double played = elapsed-(double)(match.rest[PAUSED]+match.rest[HELD]+match.rest[UNSEEN]);
    char speed[24] = "unknown", cursor[64] = "none";
    if (match.count[STEP] > 1 && due > 0 && played > 0) snprintf(speed,sizeof speed,"%.3f",due/played);
    if (match.seen)
        snprintf(cursor,sizeof cursor,"%.3f..%.3f/%.3f",match.from,match.to,match.step);
    if (topspin_motion_line())
        fprintf(stderr,"[MOTION] end %s seq=%u basis=update-start updates=%u steps=%u due_ms=%.0f"
                " elapsed_ms=%.0f paused_ms=%.0f held_ms=%.0f unseen_ms=%.0f speed=%s late=%u"
                " lost_ms=%.1f held=%u paused=%u unseen=%u director=%u indices=%u seeks=%u"
                " stops=%u cursor=%s\n",
                name(),match.sequence,match.updates,match.count[STEP],due/1e6,elapsed/1e6,
                match.rest[PAUSED]/1e6,match.rest[HELD]/1e6,match.rest[UNSEEN]/1e6,speed,
                match.late,match.lost/1e6,match.count[HELD],match.count[PAUSED],
                match.count[UNSEEN],match.director,match.indices,match.seeks,match.stops,cursor);
    memset(&match,0,sizeof match);
    pc_frame_stats_set_phase(PC_FRAME_LIVE);
}

/* Both tracing paths enter here. The title commits its own interval and update
 * flag first. They stay as it leaves them. */
void topspin_scene_event(void)
{
    uint32_t ctx = g_ecx, sp = g_esp;
    if (!ready || ctx < 0x110 || !ram(sp,16) || !application(ctx-0x110)) {
        __real_sub_000EC950();
        return;
    }
    uint32_t app = ctx-0x110, event = word(sp+4);
    const uint32_t group = event == 0xb0007 ? word(sp+8) : 0;
    __real_sub_000EC950();
    if (g_esp != sp+16 || !application(app)) return;
    if (event == 0xb0000 || event == 0xb0007) {
        if (word(INTERVAL) != 2 || *address(app+0x11c) != 1) return;
        PcFramePhase phase = event == 0xb0000 ? PC_FRAME_REPLAY : PC_FRAME_SCENE;
        if (phase != match.phase || app != match.app) {
            end_phase();
            begin_phase(phase,app);
        }
        if (phase == PC_FRAME_SCENE && match.phase == phase && match.app == app) {
            /* ECCA4 tests the low word. Keep the complete index for
             * verification against the active table in result_shot. */
            const uint32_t id = group & 0xffffu;
            if (match.result_id || scene_can_freeze(id)) {
                match.result_id = scene_can_freeze(id) ? group : 0;
                match.result.engine = match.result_calls = 0;
                topspin_motion_discontinuity();
            }
        }
    } else if ((event == 0xb0001 || event == 0xb0008 || event == 0x80001) &&
               match.app == app && word(INTERVAL) == EVERY_VBLANK && !*address(app+0x11c)) {
        end_phase();
    }
}

/* The condition the title itself tests before it advances a replay. */
static int paused(uint32_t app)
{
    uint32_t menu = word(app+0x6424);
    return ram(0x413550,4) && !*address(0x413550) && ram(menu,16) &&
           (*address(menu+4) || word(menu+0xc));
}

static uint32_t current_phase(uint32_t app)
{
    const uint32_t wipe = word(app+0x6400);
    if (paused(app)) return PC_TAG_PHASE_PAUSED;
    if (object(wipe,0x244,0x244f18) && *address(wipe+0x240)) return PC_TAG_PHASE_WIPE;
    return match.phase == PC_FRAME_REPLAY ? PC_TAG_PHASE_REPLAY :
           match.phase == PC_FRAME_SCENE ? PC_TAG_PHASE_REACTION : PC_TAG_PHASE_LIVE;
}

static int replay_object(uint32_t app, uint32_t r)
{
    return word(app+0x6418) == r && object(r,0xb10,0x237c1c) && word(r+0xa80) <= 4;
}

static int director(uint32_t app, uint32_t d)
{
    return word(app+0x499c) == d && object(d,0xb0,0x236774) && word(d+4) == app;
}

/* After an update. now is the time at which it started. The time up to here is
 * what the one before it stayed on. A pause or a hold is excused for a single
 * period and no more, so a stall counts wherever it falls. */
static void account(int64_t now, int kind)
{
    if (match.updates) {
        const int64_t whole = (int64_t)step_ns();
        const int64_t gap = now > match.last ? now-match.last : 0;
        if (gap > whole+whole/4) {
            ++match.late;
            match.lost += gap-whole;
        }
        if (match.kind == STEP) ++match.closed;
        else match.rest[match.kind] += gap < whole ? gap : whole;
    } else match.first = now;
    match.last = now;
    match.kind = kind;
    ++match.count[kind];
    ++match.updates;
}

void topspin_scene_frame(void)
{
    const uint32_t app = g_ecx;
    if (!ready || !application(app)) {
        __real_sub_000ED720();
        return;
    }
    const int64_t now = (int64_t)SDL_GetTicksNS();
    const int rest = paused(app);
    const uint32_t sequence = match.sequence;
    match.stepped = match.clock = 0;
    match.result_calls = 0;
    topspin_motion_update(app);
    __real_sub_000ED720();
    topspin_motion_updated();
    /* A start or an end may have been dispatched inside this very update. */
    if (!match.phase || !application(app) || app != match.app) return;
    if (match.sequence != sequence && !match.stepped) return;
    account(now,match.stepped ? STEP : rest ? PAUSED :
            match.phase == PC_FRAME_SCENE && !match.clock ? UNSEEN : HELD);
}

/* The engine of a scene moves its timeline here, and the timeline counts each
 * step it really takes. Observed, never changed. */
void __wrap_sub_00162830(void)
{
    const uint32_t engine = g_ecx, sequence = match.sequence;
    uint32_t timeline = 0, before = 0, after = 0, same = 0;
    const int known = match.phase == PC_FRAME_SCENE && engine < UINT32_MAX-0x70 &&
                      topspin_motion_read(engine+0x70,&timeline) && timeline &&
                      timeline < UINT32_MAX-0xc && topspin_motion_read(timeline+0xc,&before);
    const uint32_t result = match.result_id, sp = g_esp;
    ResultShot shot;
    const int observed = result && known && (caller(0xf58cc,8) || caller(0xf5a96,8)) &&
                         word(sp+4) == match.app+0x120 && result_shot(engine,1,&shot);
    if (result) ++match.result_calls;
    __real_sub_00162830();
    if (!known || match.sequence != sequence || !topspin_motion_read(engine+0x70,&same) ||
        same != timeline || !topspin_motion_read(timeline+0xc,&after)) return;
    match.clock = 1;
    if (after == before+1) match.stepped = 1;
    if (result && result == match.result_id) {
        ResultShot now;
        if (observed && match.result_calls == 1 && g_esp == sp+8 && after == before+1 &&
            result_advanced(&shot,&now)) match.result = now;
        else match.result.engine = 0;
    }
}

/* The scene is drawn first and the rules draw the first overlay. */
void topspin_scene_render(void)
{
    const uint32_t app = g_ecx;
    const int known = application(app) && caller(0x86f24,4);
    if (known) {
        const uint32_t phase = current_phase(app);
        int whole = match.phase && app == match.app && match.stepped;
        if (match.result_id) {
            ResultShot now;
            if (!whole || phase != PC_TAG_PHASE_REACTION || match.result_calls != 1 ||
                !match.result.engine || !result_shot(match.result.engine,0,&now) ||
                memcmp(&now,&match.result,sizeof now)) {
                match.result.engine = 0;
                whole = 0;
            }
        }
        topspin_motion_render_begin(app,phase,whole ? PC_TAG_WHOLE : 0);
    }
    __real_sub_000EB620();
    if (known) topspin_motion_render_end();
}

void __wrap_sub_000F5C60(void)
{
    if (ready && caller(0xea9ea,4)) topspin_motion_overlay();
    __real_sub_000F5C60();
}

/* 162830 moves the camera of a scene along its path and hands it over here. The
 * update does the same in 143EB0, which this link cannot see. */
void __wrap_sub_00143C30(void)
{
    const uint32_t app = g_ecx;
    const int known = application(app) && caller(0x162870,4);
    __real_sub_00143C30();
    if (known) topspin_motion_camera(app);
}

/* The tail of every scene traversal, with the return address of its caller. */
void __wrap_sub_00143DE0(void)
{
    const uint32_t pc = ready && ram(g_esp,4) ? word(g_esp) : 0;
    __real_sub_00143DE0();
    if (pc) topspin_motion_leave(pc);
}

/* One original step of playback. Observed, never changed. */
void __wrap_sub_001006C0(void)
{
    const uint32_t r = g_ecx, app = match.app;
    if (match.phase != PC_FRAME_REPLAY || !application(app) || !caller(0xed578,4) ||
        !replay_object(app,r) || word(r+0xaa0) != 2) {
        __real_sub_001006C0();
        return;
    }
    const float before = scalar(r+0xa94);
    const uint32_t index = word(r+0xa9c), sequence = match.sequence;
    if (!match.seen) match.from = before;
    else if (before != match.to) {
        ++match.seeks;
        topspin_motion_discontinuity();
    }
    __real_sub_001006C0();
    if (match.sequence != sequence || !replay_object(app,r)) return;
    match.seen = 1;
    match.to = scalar(r+0xa94);
    match.step = scalar(r+0xa98);
    match.stepped = match.to != before;
    if (match.stepped) topspin_motion_step(before,match.to);
    match.indices += word(r+0xa9c) != index;
    match.stops += word(r+0xaa0) != 2;
}

/* Shots, cuts and cues of a replay. Counted against its steps. */
void sub_000EFF40(void)
{
    if (match.phase == PC_FRAME_REPLAY && application(match.app) && caller(0xed64f,4) &&
        director(match.app,g_ecx)) {
        ++match.director;
        topspin_motion_director();
    }
    sub_000EFF40_gen();
}

/* The visibility test of a body. The routine that asks is one frame above:
 * its argument, two saved registers and its own return address. */
void __wrap_sub_000853C0(void)
{
    const uint32_t sp = g_esp;
    uint32_t pc = 0;
    if (ready && ram(sp,0x14) && (word(sp) == 0x7911f || word(sp) == 0x79133)) pc = word(sp+0x10);
    __real_sub_000853C0();
    if (pc) topspin_motion_visible(pc,(g_eax & 0xff) == 1);
}

/* The drawing of one body in every traversal, with all that it carries. */
void __wrap_sub_001462C0(void)
{
    const int token = topspin_motion_body(g_ecx,g_esp);
    __real_sub_001462C0();
    topspin_motion_body_end(token);
}

/* An extra pass over a body, only while a scene asks for it. Its manager draws
 * here and not in 79AE0. */
void __wrap_sub_00079C40(void)
{
    const uint32_t manager = g_ecx;
    const int token = topspin_motion_direct(manager,g_esp);
    topspin_motion_draw(TOPSPIN_DRAW_MODEL,manager,0);
    __real_sub_00079C40();
    topspin_motion_draw(TOPSPIN_DRAW_MODEL_END,0,0);
    topspin_motion_body_end(token);
}

/* Nothing can stop these triangles once the title is here. The routine reuses
 * its arguments, so the number of indices is read first. */
void __wrap_sub_001B4CD0(void)
{
    uint32_t indices = 0;
    const int known = topspin_motion_read(g_esp+8,&indices);
    __real_sub_001B4CD0();
    topspin_motion_geometry(known,indices);
}

void __wrap_sub_0015AA70(void)
{
    if (intro.half && intro_active() && (caller(0xed21c,8) || caller(0xed341,8)) &&
        g_ecx == intro.app+0x6348 && word(g_ecx) == 0x2467c4 &&
        *address(g_ecx+0x35) && word(g_esp+4) == 1) {
        g_eax = 0;
        g_esp += 8;
        return;
    }
    __real_sub_0015AA70();
}

/* The optional loading loop has its own lifetime. It has a second pass
 * site while waiting for input, after the loader has already finished. */
void __wrap_sub_000ED020(void)
{
    if (!allow_intro || intro.app || match.phase || !application(g_ecx) || !ram(g_esp,4)) {
        __real_sub_000ED020();
        return;
    }
    intro.app = g_ecx;
    __real_sub_000ED020();
    if (intro.fast) pc_frame_stats_set_phase(match.phase);
    memset(&intro,0,sizeof intro);
}

void __wrap_sub_00016437(void)
{
    if (intro.app && !intro.fast && application(intro.app) && caller(0xed1c9,28) &&
        !word(g_esp+4) && !word(g_esp+8) && word(g_esp+12) == 0xecde0 &&
        word(g_esp+16) == intro.app && !word(g_esp+20) && word(g_esp+24) == intro.app+0x644c &&
        word(intro.app+0x4988) == 0x245400 && word(intro.app+0x6348) == 0x2467c4 &&
        word(INTERVAL) == 0x80000002u && *address(DIRTY) == 1) {
        intro.fast = 1;
        set_interval(EVERY_VBLANK);
        pc_frame_stats_set_phase(PC_FRAME_INTRO);
    }
    __real_sub_00016437();
}

void __wrap_sub_00143EB0(void)
{
    if (intro_active() && g_ecx == intro.app && (caller(0xed1ea,4) || caller(0xed30f,4))) {
        if (intro.started) intro.half ^= 1;
        intro.started = 1;
    }
    const uint32_t app = g_ecx;
    const int known = application(app);
    __real_sub_00143EB0();
    if (known && *address(app+0xfc)) topspin_motion_camera(app);
}

void __wrap_sub_0001563A(void)
{
    if (intro.started && intro_active() && caller(0xed269,8) && word(g_esp+4) == 16) {
        g_esp += 8;
        return;
    }
    __real_sub_0001563A();
}

void __wrap_sub_0014C6D0(void)
{
    if (intro.half && intro_active() && (caller(0xed208,4) || caller(0xed32d,4)) &&
        g_ecx == intro.app+0x4988 && word(g_ecx) == 0x245400) {
        g_esp += 4;
        return;
    }
    __real_sub_0014C6D0();
}

void __wrap_sub_0013E4F0(void)
{
    /* Keep all reads of the same path in one pass together. This preserves
     * the original key count even when the camera is queried twice. */
    if (intro.half && intro_active() && caller(0x147b1c,4) && g_ecx >= 4 &&
        object(g_ecx-4,0x68,0x245100)) {
        uint32_t owner = word(intro.app+0x6410);
        if ((object(owner,0xe4,0x236964) && g_ecx == owner+0x80) ||
            word(intro.app+0x10) == g_ecx-4) {
            g_esp += 4;
            return;
        }
    }
    __real_sub_0013E4F0();
}

/* Match timing for the verified USA Game worker. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "scene_visual_pose.h"
#include "pc_frame_queue.h"
#include "hair_pass_trace.h"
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
extern void __real_sub_001006C0(void);
extern void __real_sub_000632F0(void);
extern void sub_000EFF40_gen(void);
extern void __real_sub_00145FA0(void);
extern void __real_sub_0015AA70(void);
extern void __real_sub_000F6E60(void);
extern void __real_sub_00162830(void);
extern void __real_sub_000ED020(void);
extern void __real_sub_00016437(void);
extern void __real_sub_0001563A(void);
extern void __real_sub_00143EB0(void);
extern void __real_sub_0014C6D0(void);
extern void __real_sub_0013E4F0(void);
extern void __real_sub_00101180(void);
extern void __real_sub_001311F0(void);
extern void __real_sub_000EB620(void);
extern void __real_sub_000F5C60(void);
extern void __real_sub_000F0330(void);

#define INTERVAL 0x1b939cu
#define DIRTY    0x1bbd36u
#define EVERY_VBLANK 0x80000001u
enum { ORIGINAL, ADAPTIVE, FORCED };
static int ready, policy, allow_intro, hold_replay;
static int64_t tick = 16666667;          /* one vertical blank, ns */

typedef struct {
    PcFramePhase phase;
    uint32_t app, sequence;
    int fast, half, settling;
    /* Schedule of the content, one tick for each image at 60. */
    int entered, rest;
    int64_t began, last, due, shown;    /* shown: content of the last image */
    uint32_t frames, whole, between, omitted, stalls;
    int64_t content, rest_ns, stall_ns, lost_ns, late_max;
    /* Production of the images since the last discontinuity. */
    struct { int64_t debt; unsigned images, misses; } brief, longer;
    int brief_over, overload;
    int64_t longer_debt;                /* of the previous half, 0 if it was sound */
    uint32_t misses;
} MatchPhase;

/* Only the guest update thread owns these objects. The loader thread must
 * never inherit its caller's animation or intro scope. */
static _Thread_local MatchPhase match;
static _Thread_local uint32_t animating;

enum { MAX_ACTORS = 64, MAX_CHILDREN = 32, MAX_DEPTH = 8 };
typedef struct {
    unsigned count;
    uint32_t actor[MAX_ACTORS];
    float rate[MAX_ACTORS];
} ActorRates;
static _Thread_local ActorRates scaled;
static void restore_rates(void);

/* What the last original step left for the image halfway to the next one. */
enum { MAX_ROOTS = 4 };
static _Thread_local struct {
    uint32_t replay, index;             /* record that ends the pair */
    float next, alpha;                  /* the title's cursor, and the sample */
    int pose, broken;
    unsigned roots;                     /* bodies with half an advance to go */
    uint32_t root[MAX_ROOTS];
    ActorRates rates[MAX_ROOTS];
} split;

/* One sequence, for its closing line. */
enum { HELD_STEP, HELD_MOVED, HELD_CALL, HELD_REASONS };
static _Thread_local struct {
    uint32_t steps, keys, events, stops, director, held_director;
    uint32_t poses, kept, held[HELD_REASONS], trees, scene_held, cameras;
    float first, last;
    int seen;
} motion;
static _Thread_local struct {
    uint32_t app;
    int fast, half, started;
} intro;

void topspin_scene_rate_init(int verified, TopspinCinematicFps preference)
{
    ready = verified;
    if (!ready) return;
    topspin_draw_tier_observer = topspin_motion_tier;
    topspin_draw_part_observer = topspin_motion_part;
    const char *rate = getenv("TOPSPIN_SCENE_RATE");
    const char *loading = getenv("TOPSPIN_SCENE_RATE_INTRO");
    policy = preference == TOPSPIN_CINEMATIC_60 ? ADAPTIVE : ORIGINAL;
    if (rate && *rate)
        policy = !strcmp(rate,"60") ? ADAPTIVE : !strcmp(rate,"force60") ? FORCED : ORIGINAL;
    /* Same limits as the clock that paces the display. */
    const char *vblank = getenv("RECOMP_VBLANK_HZ");
    const double hz = vblank ? strtod(vblank,NULL) : 0;
    tick = (int64_t)(1e9/(hz >= 1 && hz <= 1000 ? hz : 60));
    /* Diagnostic: images between two steps repeat the bodies of the first. */
    const char *between = getenv("TOPSPIN_REPLAY_BETWEEN");
    hold_replay = between && !strcmp(between,"hold");
    allow_intro = policy != ORIGINAL && loading && !strcmp(loading,"1");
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

static void put_float(uint32_t p, float v)
{
    memcpy(address(p), &v, sizeof v);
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

static int active(void)
{
    return match.fast && application(match.app) && word(INTERVAL) == EVERY_VBLANK &&
           !*address(match.app+0x11c);
}

static int intro_active(void)
{
    return intro.fast && application(intro.app) && word(INTERVAL) == EVERY_VBLANK;
}

static void set_interval(uint32_t value)
{
    put(INTERVAL,value);
    *address(DIRTY) = 1;
}

static void set_match_rate(int fast)
{
    set_interval(fast ? EVERY_VBLANK : 2);
    *address(match.app+0x11c) = !fast;
    match.fast = fast;
}

static void decision(const char *reason)
{
    fprintf(stderr,"[SCENE-RATE] %s %d reason=%s seq=%u interval=%d\n",
            match.phase == PC_FRAME_REPLAY ? "replay" : "scene",
            match.fast ? 60 : 30,reason,match.sequence,match.fast ? 1 : 2);
}

static void report_motion(void)
{
    fprintf(stderr,"[MOTION] end %s seq=%u rate=%d steps=%u keys=%u events=%u stops=%u"
            " director=%u/%u poses=%u kept=%u held=%u/%u/%u trees=%u scene_held=%u cameras=%u"
            " cursor=%.3f..%.3f\n",
            match.phase == PC_FRAME_REPLAY ? "replay" : "scene",match.sequence,
            match.fast ? 60 : 30,motion.steps,motion.keys,motion.events,motion.stops,
            motion.director,motion.held_director,motion.poses,motion.kept,
            motion.held[HELD_STEP],motion.held[HELD_MOVED],motion.held[HELD_CALL],
            motion.trees,motion.scene_held,motion.cameras,motion.first,motion.last);
    if (!match.entered) return;
    /* Content shown for the time it took: 1.000 is the speed of the title. */
    const int64_t elapsed = match.last-match.began, played = elapsed-match.rest_ns;
    fprintf(stderr,"[MOTION] time %s seq=%u whole=%u between=%u omitted=%u elapsed_ms=%.0f"
            " paused_ms=%.0f stalls=%u/%.0fms lost_ms=%.1f late_max_ms=%.1f misses=%u"
            " speed=%.3f\n",
            match.phase == PC_FRAME_REPLAY ? "replay" : "scene",match.sequence,
            match.whole,match.between,match.omitted,elapsed/1e6,match.rest_ns/1e6,
            match.stalls,match.stall_ns/1e6,match.lost_ns/1e6,match.late_max/1e6,match.misses,
            played > 0 ? (double)match.content/played : 1.0);
}

static void end_phase(void)
{
    if (!match.phase) return;
    topspin_motion_end();
    report_motion();
    memset(&split,0,sizeof split);
    match = (MatchPhase){0};
    pc_frame_stats_set_phase(PC_FRAME_LIVE);
}

static void begin_phase(PcFramePhase phase, uint32_t app, int supported)
{
    if (phase == match.phase && app == match.app) {
        /* A repeated start can reassert the original interval. Keep the latch. */
        if (match.fast && !supported) {
            /* The title already restored two vblanks. Leave it there. */
            match.fast = match.half = 0;
            decision("guard");
        } else if (match.fast) set_match_rate(1);
        return;
    }
    end_phase();
    match = (MatchPhase){.phase=phase, .app=app};
    memset(&motion,0,sizeof motion);
    match.sequence = topspin_motion_begin(phase == PC_FRAME_REPLAY ? PC_TAG_PHASE_REPLAY : PC_TAG_PHASE_REACTION,app);
    pc_frame_stats_set_phase(phase);
    /* Every sequence starts at 60, whatever the previous ones cost. */
    const char *reason = !supported ? "guard" : policy == ORIGINAL ? "original" :
                         policy == FORCED ? "force60" : "start";
    if (supported && policy != ORIGINAL) set_match_rate(1);
    decision(reason);
}

/* The two speeds of the title. Its slow motion leaves cursors at one half. */
static int valid_cursor(uint32_t r)
{
    float c = scalar(r+0xa94), step = scalar(r+0xa98);
    if (!(c >= 0 && c < 0x200000) || (step != 1.0f && step != 0.5f)) return 0;
    return c*2 == (float)(uint32_t)(c*2);
}

static int replay_object(uint32_t app, uint32_t r)
{
    return word(app+0x6418) == r && object(r,0xb10,0x237c1c) && word(r+0xa80) <= 4;
}

static int director(uint32_t app, uint32_t d)
{
    return word(app+0x499c) == d && object(d,0xb0,0x236774) && word(d+4) == app;
}

static int replay_actors(uint32_t r);

static int phase_objects(uint32_t app, PcFramePhase phase)
{
    if (word(app+0x6348) != 0x2467c4 ||
        !object(word(app+0x6400),0x244,0x244f18)) return 0;
    if (phase == PC_FRAME_REPLAY) {
        uint32_t r = word(app+0x6418);
        return replay_object(app,r) && director(app,word(app+0x499c)) &&
               word(r+0xaa0) <= 2 && (word(r+0xaa0) != 2 || valid_cursor(r)) &&
               replay_actors(r);
    }
    uint32_t rules = word(app+0x6414);
    return object(rules,0x10b4,0x236c48) && word(rules+0x10) == 0x2476c8;
}

/* Both tracing paths enter here. The title must first commit the expected
 * event, interval and update flag on the principal application's interface. */
void topspin_scene_event(void)
{
    uint32_t ctx = g_ecx, sp = g_esp;
    if (!ready || ctx < 0x110 || !ram(sp,16) || !application(ctx-0x110)) {
        __real_sub_000EC950();
        return;
    }
    uint32_t app = ctx-0x110, event = word(sp+4);
    /* A nested transition must not carry a borrowed rate into the next phase. */
    if (scaled.count && match.app == app && (event == 0xb0000 || event == 0xb0007 ||
        event == 0xb0001 || event == 0xb0008 || event == 0x80001)) restore_rates();
    __real_sub_000EC950();
    if (g_esp != sp+16 || !application(app)) return;
    if (event == 0xb0000 || event == 0xb0007) {
        if (word(INTERVAL) != 2 || *address(app+0x11c) != 1) return;
        PcFramePhase phase = event == 0xb0000 ? PC_FRAME_REPLAY : PC_FRAME_SCENE;
        begin_phase(phase,app,policy == ORIGINAL ||
                    (*address(DIRTY) == 1 && phase_objects(app,phase)));
    } else if ((event == 0xb0001 || event == 0xb0008 || event == 0x80001) &&
               match.app == app && word(INTERVAL) == EVERY_VBLANK && !*address(app+0x11c)) {
        end_phase();
    }
}

static int playback(uint32_t r)
{
    return match.phase == PC_FRAME_REPLAY && active() && replay_object(match.app,r) &&
           word(r+0xaa0) == 2 && valid_cursor(r);
}

/* The condition the title itself tests before it advances a replay. */
static int paused(uint32_t app)
{
    uint32_t menu = word(app+0x6424);
    return ram(0x413550,4) && !*address(0x413550) && ram(menu,16) &&
           (*address(menu+4) || word(menu+0xc));
}

static void identify(uint32_t app, uint32_t flags)
{
    if (!application(app)) return;
    uint32_t phase = PC_TAG_PHASE_LIVE, wipe = word(app+0x6400);
    if (paused(app)) phase = PC_TAG_PHASE_PAUSED;
    else if (object(wipe,0x244,0x244f18) && *address(wipe+0x240)) phase = PC_TAG_PHASE_WIPE;
    else if (match.phase) phase = match.phase == PC_FRAME_REPLAY ? PC_TAG_PHASE_REPLAY :
                                  PC_TAG_PHASE_REACTION;
    topspin_motion_update(app,phase,flags);
}

static void judge_again(void)
{
    memset(&match.brief,0,sizeof match.brief);
    memset(&match.longer,0,sizeof match.longer);
    match.brief_over = match.overload = 0;
    match.longer_debt = 0;
}

/* Sustained overload: two windows of 15 images in a row that each lost a whole
 * tick with repeated misses, or a drift that grows through 120 images. */
static void judge(int64_t gap)
{
    const int64_t debt = (gap < 2*tick ? gap : 2*tick)-tick;
    const int miss = gap > tick+tick/16;
    match.misses += miss;
    match.brief.debt += debt;
    match.brief.misses += miss;
    match.longer.debt += debt;
    match.longer.misses += miss;
    if (++match.brief.images == 15) {
        const int over = match.brief.debt >= tick && match.brief.misses >= 5;
        if (over && match.brief_over) match.overload = 1;
        match.brief_over = over;
        memset(&match.brief,0,sizeof match.brief);
    }
    if (++match.longer.images == 60) {
        const int over = match.longer.debt > 0 && match.longer.misses >= 5;
        if (over && match.longer_debt && match.longer_debt+match.longer.debt >= 2*tick)
            match.overload = 1;
        match.longer_debt = over ? match.longer.debt : 0;
        memset(&match.longer,0,sizeof match.longer);
    }
}

/* Before each update. Original steps are due every two ticks and are never
 * left out. When time runs short the image between two steps is, so playback
 * keeps its speed. Lost time is only accepted where the title would lose it. */
static void schedule(uint32_t app)
{
    const int64_t now = (int64_t)SDL_GetTicksNS();
    const int rest = paused(app);
    if (match.settling) {
        match.settling = 0;
        if (word(INTERVAL) == EVERY_VBLANK && *address(app+0x11c) == 1) set_interval(2);
    }
    if (!match.entered) {
        match.entered = 1;
        match.began = match.last = match.due = now;
    }
    const int64_t gap = now-match.last, period = match.fast ? tick : 2*tick;
    match.last = now;
    if (match.rest) match.rest_ns += gap;
    else match.content += match.shown;

    int64_t late = now-match.due, limit = 2*period;
    if (rest || match.rest) {
        /* A pause has no content. Go on from here, on time. */
        match.due = now;
        late = 0;
        judge_again();
    } else {
        if (gap > 3*period) {
            /* A load or a hitch. The title would not hurry after it either. */
            ++match.stalls;
            match.stall_ns += gap-period;
            limit = period;
        }
        if (match.fast && match.frames) judge(gap);
        if (late < 0 && match.frames < 6 && !match.omitted) {
            /* The first images set the cadence, and the first one was slow. */
            match.due = now;
            late = 0;
        }
        /* The display clock may also differ slightly from this one. */
        int64_t lost = late > limit ? late-limit : late > gap/1024 ? gap/1024 : late > 0 ? late : 0;
        match.lost_ns += lost;
        match.due += lost;
        late -= lost;
        if (late > match.late_max) match.late_max = late;
    }
    match.rest = rest;

    if (match.fast && active() && !rest) {
        if (match.half && late >= tick-tick/4) {
            topspin_motion_omitted();
            ++match.omitted;
            match.half = 0;
            match.due += tick;
            match.content += tick;
        }
        if (!match.half && match.overload && policy == ADAPTIVE && !scaled.count) {
            /* This step still follows the last image by one tick. The strict
             * original interval is written before the next one. */
            *address(app+0x11c) = 1;
            match.fast = 0;
            match.settling = 1;
            decision("overload");
        }
    }
    if (!rest) {
        if (match.half) ++match.between;
        else ++match.whole;
        ++match.frames;
    }
    match.shown = match.fast ? tick : 2*tick;
    match.due += match.shown;
}

/* The scene is drawn first and the rules draw the first overlay. */
void topspin_scene_render(void)
{
    uint32_t app = g_ecx;
    int known = application(app);
    if (known) topspin_motion_render(app,1);
    __real_sub_000EB620();
    if (known) topspin_motion_render(app,0);
}

void __wrap_sub_000F5C60(void)
{
    if (ready) topspin_motion_overlay();
    __real_sub_000F5C60();
}

void topspin_scene_frame(void)
{
    uint32_t app = g_ecx, sp = g_esp;
    if (ready && match.phase && app == match.app && ram(sp,4) && application(app)) schedule(app);
    if (ready) identify(app,!match.fast || app != match.app ? 0 :
                        match.half ? PC_TAG_INTERMEDIATE : PC_TAG_WHOLE);
    if (!ready || policy == ORIGINAL) {
        __real_sub_000ED720();
        return;
    }
    __real_sub_000ED720();
    /* A start may have been dispatched inside this very update. */
    if (match.fast && app == match.app && g_esp == sp+4 && ram(sp,4) && active())
        match.half ^= 1;
}

/* Validate the entire attachment tree before changing any rate. Remember
 * original values rather than walking a potentially changed list on exit. */
static int collect_rates(ActorRates *rates, uint32_t actor, unsigned depth, int children)
{
    if (depth > MAX_DEPTH || rates->count == MAX_ACTORS ||
        !object(actor,0x230,0x2278e0)) return 0;
    for (unsigned i=0; i<rates->count; ++i)
        if (rates->actor[i] == actor) return 0;
    float rate = scalar(actor+0x1d8);
    if (!(rate >= -32 && rate <= 32)) return 0;
    rates->actor[rates->count] = actor;
    rates->rate[rates->count++] = rate;
    if (!children) return 1;
    uint32_t list = word(actor+0x228), count = word(actor+0x22c);
    if (count > MAX_CHILDREN || (count && !ram(list,count*0x1c))) return 0;
    for (unsigned i=0; i<count; ++i) {
        uint32_t entry = list+i*0x1c;
        if (word(entry+0x14) == UINT32_MAX) continue;
        if (!collect_rates(rates,word(entry),depth+1,1)) return 0;
    }
    return 1;
}

static int replay_actors(uint32_t r)
{
    /* Reject an unknown attachment layout before changing the interval.
     * The replay object contains exactly four embedded actor slots. */
    uint32_t count = word(r+0xa80);
    if (count > 4) return 0;
    for (unsigned i=0; i<count; ++i) {
        ActorRates rates = {0};
        if (!collect_rates(&rates,r+0x110+i*0x260,0,1)) return 0;
    }
    return 1;
}

static void restore_rates(void)
{
    unsigned count = scaled.count;
    scaled.count = 0;
    /* Every saved rate must be undone even if the phase is already closing.
     * The checks on each actor below are sufficient guards. */
    if (!count) return;
    for (unsigned i=0; i<count; ++i) {
        uint32_t a = scaled.actor[i];
        if (object(a,0x230,0x2278e0) && scalar(a+0x1d8) == scaled.rate[i]*0.5f)
            put_float(a+0x1d8,scaled.rate[i]);
    }
}

/* The title poses a body and then advances its clip. A whole step advances
 * half of it, and the intermediate poses that point and advances the rest. */
void __wrap_sub_000632F0(void)
{
    uint32_t root = g_ecx;
    if (!animating || scaled.count || !playback(animating) || !ram(g_esp,4)) {
        __real_sub_000632F0();
        return;
    }
    uint32_t offset = root-(animating+0x110);
    if (root < animating+0x110 || offset%0x260 || offset/0x260 >= word(animating+0xa80) ||
        split.roots >= MAX_ROOTS || !collect_rates(&scaled,root,0,1)) {
        scaled.count = 0;
        ++motion.trees;
        __real_sub_000632F0();
        return;
    }
    split.root[split.roots] = root;
    split.rates[split.roots++] = scaled;
    for (unsigned i=0; i<scaled.count; ++i)
        put_float(scaled.actor[i]+0x1d8,scaled.rate[i]*0.5f);
    __real_sub_000632F0();
    restore_rates();
}

/* The other half of the advance, at the rates of the step it belongs to. */
static void complete_animation(uint32_t r)
{
    const unsigned roots = split.roots;
    split.roots = 0;
    if (split.replay != r || split.broken || scaled.count || scalar(r+0xa94) != split.next) return;
    for (unsigned k=0; k<roots; ++k) {
        const ActorRates *was = &split.rates[k];
        ActorRates now = {0};
        if (!collect_rates(&now,split.root[k],0,1) || now.count != was->count ||
            memcmp(now.actor,was->actor,was->count*sizeof was->actor[0])) {
            ++motion.trees;
            continue;
        }
        for (unsigned i=0; i<now.count; ++i) put_float(now.actor[i]+0x1d8,was->rate[i]*0.5f);
        const int clean = topspin_pose_animate(split.root[k]);
        for (unsigned i=0; i<now.count; ++i) {
            uint32_t a = now.actor[i];
            if (object(a,0x230,0x2278e0) && scalar(a+0x1d8) == was->rate[i]*0.5f)
                put_float(a+0x1d8,now.rate[i]);
        }
        if (!clean) {
            split.broken = 1;
            return;
        }
    }
}

/* Between two steps nothing advances. Only the image moves: recorded bodies,
 * their clips and the points that follow them. */
static void pose_between(uint32_t r)
{
    const int pose = split.pose;
    split.pose = 0;
    if (!pose || word(r+0xaa0) != 2) {
        ++motion.held[HELD_STEP];
        return;
    }
    if (split.replay != r || scalar(r+0xa94) != split.next || word(r+0xa9c) != split.index ||
        split.index >= word(r+0xf4)) {
        split.roots = 0;
        ++motion.held[HELD_MOVED];
        return;
    }
    if (split.broken || !topspin_pose_sample(r,split.index,split.alpha,&motion.kept)) {
        split.broken = 1;
        ++motion.held[HELD_CALL];
        return;
    }
    complete_animation(r);
    if (split.broken || !topspin_pose_attach(r)) {
        split.broken = 1;
        ++motion.held[HELD_CALL];
        return;
    }
    ++motion.poses;
}

/* The title has just posed c and moved its cursor to the next step. */
static void prepare_between(uint32_t r, float c, float step, uint32_t before)
{
    const uint32_t spacing = word(r+0xa88)+1, index = word(r+0xa9c), records = word(r+0xf4);
    if (!spacing || spacing > 64) return;
    const uint32_t whole = (uint32_t)c, base = whole-whole%spacing;
    const float alpha = (c+step*0.5f-(float)base)/(float)spacing;
    /* A record applied as it is moves the index on, an interpolation does not. */
    if (index != before+(c == (float)base) || !index || index >= records ||
        !(alpha > 0 && alpha < 1)) return;
    split.index = index;
    split.alpha = alpha;
    split.pose = 1;
}

void __wrap_sub_001006C0(void)
{
    const uint32_t r = g_ecx, sp = g_esp;
    if (animating || !match.phase || !application(match.app) || !caller(0xed578,4) ||
        !replay_object(match.app,r) || paused(match.app)) {
        __real_sub_001006C0();
        return;
    }
    if (match.half && active()) {
        /* Neither playback nor the recorder of live play has a step here. */
        pose_between(r);
        g_esp += 4;
        return;
    }
    /* The intermediate may have been left out. Its clips still advance. */
    if (split.roots) complete_animation(r);
    split.pose = 0;
    split.roots = 0;
    if (word(r+0xaa0) != 2) {
        __real_sub_001006C0();
        return;
    }
    const float c = scalar(r+0xa94), step = scalar(r+0xa98);
    const uint32_t index = word(r+0xa9c);
    const uint8_t event = *address(r+0xab0);
    const int between = playback(r) && !split.broken && !hold_replay;
    if (!motion.seen) motion.first = c;
    motion.seen = 1;
    split.replay = r;
    split.next = c+step;
    animating = between ? r : 0;
    __real_sub_001006C0();
    animating = 0;
    if (g_esp != sp+4 || !replay_object(match.app,r)) {
        split.roots = 0;
        return;
    }
    motion.last = scalar(r+0xa94);
    if (word(r+0xaa0) != 2 || scalar(r+0xa98) != step || motion.last != c+step) {
        /* Stopped or repositioned by the game. */
        split.roots = 0;
        ++motion.stops;
        return;
    }
    ++motion.steps;
    if (word(r+0xa9c) != index) ++motion.keys;
    if (*address(r+0xab0) != event) ++motion.events;
    else if (between && word(r+0xf4)) prepare_between(r,c,step,index);
}

/* Shots, cuts and cues belong to original steps, with the cursor they left. */
void sub_000EFF40(void)
{
    if (match.phase == PC_FRAME_REPLAY && ram(g_esp,4) && caller(0xed64f,4) &&
        director(match.app,g_ecx)) {
        if (match.half && active()) {
            ++motion.held_director;
            g_esp += 4;
            return;
        }
        ++motion.director;
    }
    sub_000EFF40_gen();
}

/* The views of the director. cameras= counts draws whose camera could not be
 * kept on original steps and so moved at the rate of the images. */
void __wrap_sub_000F0330(void)
{
    if (match.phase == PC_FRAME_REPLAY && active() && director(match.app,g_ecx)) {
        if (!topspin_pose_cameras(g_ecx,match.half,__real_sub_000F0330)) ++motion.cameras;
        return;
    }
    __real_sub_000F0330();
}

void __wrap_sub_00145FA0(void)
{
    if (match.half && active() && caller(0xed5e9,4) &&
        g_ecx == word(match.app+0x6400) && object(g_ecx,0x244,0x244f18) &&
        *address(g_ecx+0x240) == 1 && *address(g_ecx+0x242) == 1) {
        g_esp += 4;
        return;
    }
    __real_sub_00145FA0();
}

/* Arena animation, particles and footstep effects advance one step per
 * call. Neither function takes stack arguments and both end in a plain ret. */
static int skip_half(uint32_t pc)
{
    if (!match.half || !active() || !caller(pc,4)) return 0;
    g_esp += 4;
    return 1;
}

void __wrap_sub_00101180(void) { if (!skip_half(0xed5de)) __real_sub_00101180(); }
void __wrap_sub_001311F0(void) { if (!skip_half(0xed66f)) __real_sub_001311F0(); }

void __wrap_sub_0015AA70(void)
{
    uint32_t app = 0;
    if (match.half && active() && caller(0xed5fa,8)) app = match.app;
    else if (intro.half && intro_active() && (caller(0xed21c,8) || caller(0xed341,8)))
        app = intro.app;
    if (app && g_ecx == app+0x6348 && word(g_ecx) == 0x2467c4 &&
        *address(g_ecx+0x35) && word(g_esp+4) == 1) {
        g_eax = 0;
        g_esp += 8;
        return;
    }
    __real_sub_0015AA70();
}

void __wrap_sub_000F6E60(void)
{
    if (match.half && active() && g_ecx == match.app && caller(0xed601,4)) {
        uint32_t n = word(g_ecx+0x6478);
        if (n && n <= 30) put(g_ecx+0x6478,n+1);
    }
    __real_sub_000F6E60();
}

void __wrap_sub_00162830(void)
{
    if (match.phase == PC_FRAME_SCENE && match.half && active() &&
        (caller(0xf58cc,8) || caller(0xf5a96,8))) {
        uint32_t rules = word(match.app+0x6414);
        /* Keep timeline, camera cuts and the actors' event dispatch together.
         * A second actor pass can fire callbacks even without a timeline step. */
        if (object(rules,0x10b4,0x236c48) && g_ecx == rules+0x10 &&
            word(g_ecx) == 0x2476c8 && word(g_esp+4) == word(rules+0x10b0)) {
            ++motion.scene_held;
            g_esp += 8;
            return;
        }
    }
    __real_sub_00162830();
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
    __real_sub_00143EB0();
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

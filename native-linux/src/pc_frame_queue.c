/* Direct completion of the two outstanding display requests. The game owns
 * the queue and the vertical clock. Only the render owner touches Vulkan.
 * Own work: djultra64. */
#include "pc_frame_queue.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#ifdef TOPSPIN_PC_COMMANDS
#include "kernel/pc_frame_tag.h"
#include "d3d/pc_vulkan.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
#endif

/* Durations are between accepted host presents, including any gap due to
 * skipped frames. Split by request as well as phase so a 60 Hz replay can
 * never hide behind the 30 Hz budget. Unclassified interval-two frames
 * (including loading) must not train the between-point governor. */
enum { OVERFLOW = 400 };
typedef struct {
    uint64_t bins[OVERFLOW+1], n, maximum;
} FrameHistogram;
#ifndef TOPSPIN_PC_COMMANDS
typedef struct {
    FrameHistogram frame, exec, fence;
    uint64_t maximum, late, over50, shaders, pipelines;
} FrameSummary;

static FrameSummary summary[PC_FRAME_PHASES][8];
/* Serializes reports and owns the copy they print. Taken before summary_lock. */
static pthread_mutex_t report_lock = PTHREAD_MUTEX_INITIALIZER;
static FrameSummary reported_summary[PC_FRAME_PHASES][8];
#endif
static pthread_mutex_t summary_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int current_phase;
static PcExecHistory history[PC_FRAME_SCENE+1];

void pc_frame_stats_set_phase(PcFramePhase phase)
{
    atomic_store_explicit(&current_phase, phase, memory_order_relaxed);
}

/* Copy at most two short spans' worth of samples. Sorting and phase decisions
 * stay outside the executor's critical section. */
void pc_frame_stats_history(PcFramePhase phase, unsigned limit, PcExecHistory *out)
{
    out->count = 0;
    out->total = 0;
    if ((unsigned)phase > PC_FRAME_SCENE) return;
    pthread_mutex_lock(&summary_lock);
    const PcExecHistory *h = &history[phase];
    out->total = h->total;
    out->count = h->count < limit ? h->count : limit;
    for (unsigned i=0; i<out->count; ++i)
        out->ns[i] = h->ns[(h->total-1-i) % PC_EXEC_HISTORY];
    pthread_mutex_unlock(&summary_lock);
}

static void observe_duration(FrameHistogram *h, uint64_t ns)
{
    /* Upper edges 0.25 .. 100 ms, then one open-ended bucket. */
    uint64_t index = ns ? (ns-1)/250000 : 0;
    ++h->bins[index < OVERFLOW ? index : OVERFLOW];
    ++h->n;
    if (ns > h->maximum) h->maximum = ns;
}

static double percentile(const FrameHistogram *h, unsigned pct)
{
    if (!h->n) return 0;
    uint64_t rank = (h->n * pct + 99)/100;
    for (unsigned i=0; i<OVERFLOW; ++i) {
        if (rank <= h->bins[i]) return (i+1)*0.25;
        rank -= h->bins[i];
    }
    return 100.25; /* overflow sentinel, max remains exact */
}

#ifndef TOPSPIN_PC_COMMANDS
static void print_summary(const char *image)
{
    static const char *const phase[] = {
        "live", "replay", "scene", "intro", "startup", "scene30"
    };
    for (unsigned i=0; i<PC_FRAME_PHASES; ++i) for (unsigned j=1; j<=7; ++j) {
        const FrameSummary *s = &reported_summary[i][j];
        if (!s->frame.n && !s->shaders && !s->pipelines) continue;
        fprintf(stderr, "[FRAME-SUMMARY] mode=%s phase=%s requested_ms=%.2f n=%llu "
                "p50=%.2f p95=%.2f p99=%.2f max=%.2f late=%llu over50ms=%llu "
                "exec_p95=%.2f fence_p95=%.2f shaders=%llu pipelines=%llu\n",
                image, phase[i], j*1000.0/60, (unsigned long long)s->frame.n,
                percentile(&s->frame,50), percentile(&s->frame,95),
                percentile(&s->frame,99), s->maximum/1e6,
                (unsigned long long)s->late, (unsigned long long)s->over50,
                percentile(&s->exec,95), percentile(&s->fence,95),
                (unsigned long long)s->shaders, (unsigned long long)s->pipelines);
    }
    fflush(stderr);
}

void pc_frame_stats_report(const char *image)
{
    /* The guest may need the history while the log is being written. */
    pthread_mutex_lock(&report_lock);
    pthread_mutex_lock(&summary_lock);
    memcpy(reported_summary, summary, sizeof summary);
    pthread_mutex_unlock(&summary_lock);
    print_summary(image);
    pthread_mutex_unlock(&report_lock);
}
#endif

/* The old governor and standalone summaries share this classification.
 * It never supplies the phase of an SDK presentation. */
void pc_frame_stats_present(const char *image, uint64_t now, uint32_t interval,
                            uint64_t exec_ns, uint64_t fence_ns, uint32_t shaders,
                            uint32_t pipelines, int accepted)
{
    static uint64_t start, last;
    if (!start) start = now;
    if (!interval || interval > 7) interval = 1;
    /* The guest runs up to two frames ahead. Keep the old label until the
     * frames queued before a change are out. Render owner only. */
    static unsigned shown, seen, lag;
    unsigned raw = atomic_load_explicit(&current_phase, memory_order_relaxed);
    if (raw != seen) { seen = raw; lag = 2; }
    if (lag) --lag; else shown = raw;
    unsigned phase = shown;
    if (phase == PC_FRAME_LIVE || phase > PC_FRAME_INTRO)
        phase = now-start < UINT64_C(3000000000) ? PC_FRAME_STARTUP :
                interval == 2 ? PC_FRAME_SCENE30 : PC_FRAME_LIVE;
#ifdef TOPSPIN_PC_COMMANDS
    (void)image; (void)fence_ns; (void)shaders; (void)pipelines;
#else
    static uint64_t reported;
    if (!reported) reported = now;
#endif
    pthread_mutex_lock(&summary_lock);
#ifndef TOPSPIN_PC_COMMANDS
    FrameSummary *s = &summary[phase][interval];
    s->shaders += shaders;
    s->pipelines += pipelines;
#endif
    if (accepted) {
        if (last && now > last) {
            if (exec_ns && exec_ns != UINT64_MAX && phase <= PC_FRAME_SCENE) {
                PcExecHistory *h = &history[phase];
                h->ns[h->total++ % PC_EXEC_HISTORY] = exec_ns;
                if (h->count < PC_EXEC_HISTORY) ++h->count;
            }
#ifndef TOPSPIN_PC_COMMANDS
            uint64_t dt = now-last;
            observe_duration(&s->frame, dt);
            observe_duration(&s->exec, exec_ns);
            observe_duration(&s->fence, fence_ns);
            if (dt > s->maximum) s->maximum = dt;
            s->late += dt > interval * UINT64_C(1000000000)/60 + 1500000;
            s->over50 += dt > 50000000;
#endif
        }
        last = now;
    }
    pthread_mutex_unlock(&summary_lock);
#ifndef TOPSPIN_PC_COMMANDS
    if (now-reported >= UINT64_C(60000000000)) {
        reported = now;
        pc_frame_stats_report(image);
    }
#endif
}

#ifdef TOPSPIN_PC_COMMANDS
uint64_t pc_frame_clock_ns(void)
{
#ifdef _WIN32
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 ||
        !QueryPerformanceCounter(&counter)) return PC_FRAME_NS_UNKNOWN;
    uint64_t ticks = counter.QuadPart, hz = frequency.QuadPart;
    return ticks/hz*UINT64_C(1000000000) + ticks%hz*UINT64_C(1000000000)/hz;
#else
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return PC_FRAME_NS_UNKNOWN;
    return (uint64_t)t.tv_sec*1000000000 + t.tv_nsec;
#endif
}

enum { SEQUENCES = 16, IN_FLIGHT = 64, SPAN_BUCKETS = 16 };
typedef struct {
    uint32_t id, first, last, retired, omitted[PC_EXEC_HISTORY];
    unsigned closed, complete, truncated, reported, head, count;
    uint64_t total, deadline_omits, held_omits;
    PcFrameSample samples[PC_EXEC_HISTORY];
} Sequence;
static Sequence sequences[SEQUENCES];
static unsigned next_sequence;
static pthread_mutex_t sequence_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t refused, untracked, omission_loss;
static atomic_int closed_pending;
static uint64_t omitted_totals[3];

static Sequence *find_sequence(uint32_t id)
{
    if (id) for (unsigned i=0; i<SEQUENCES; ++i)
        if (sequences[i].id == id) return sequences+i;
    return NULL;
}

static uint32_t next_update(uint32_t update)
{
    return update == UINT32_MAX ? 1 : update+1;
}

/* B numbers updates and sequences in order. Compare within half a serial
 * range so wrapping counters do not make old omissions look new. */
static int serial_after(uint32_t a, uint32_t b)
{
    return a!=b && a-b<UINT32_C(0x80000000);
}

static void finish_sequence(Sequence *s, unsigned truncated)
{
    s->complete=1;
    s->truncated=truncated;
    atomic_store(&closed_pending,1);
}

static void check_end(Sequence *s)
{
    while (s->count) {
        uint32_t u=s->omitted[s->head];
        if (u==(s->retired ? next_update(s->retired) : s->first)) s->retired=u;
        else if (!s->retired || serial_after(u,s->retired)) break;
        /* Discard stale entries overtaken by a later retired update. */
        s->head = (s->head+1)%PC_EXEC_HISTORY;
        --s->count;
    }
    if (s->closed && s->last && s->retired && !serial_after(s->last,s->retired))
        finish_sequence(s,s->retired!=s->last);
}

int pc_frame_sequence_begin(const PcFrameTag *tag)
{
    if (!tag || tag->version != PC_FRAME_TAG_VERSION ||
        !(tag->valid & PC_TAG_HAS_SEQUENCE) || !tag->sequence) return 0;
    pthread_mutex_lock(&sequence_lock);
    if (!find_sequence(tag->sequence)) {
        for (unsigned i=0; i<SEQUENCES; ++i) {
            Sequence *s = &sequences[next_sequence++ % SEQUENCES];
            if (s->id && !s->reported) continue;
            *s = (Sequence){.id=tag->sequence,
                            .first=(tag->valid & PC_TAG_HAS_UPDATE) ? tag->update : 0};
            pthread_mutex_unlock(&sequence_lock);
            return 1;
        }
    }
    ++refused;
    pthread_mutex_unlock(&sequence_lock);
    return 0;
}

void pc_frame_sequence_end(uint32_t sequence, uint32_t last_update)
{
    pthread_mutex_lock(&sequence_lock);
    Sequence *s = find_sequence(sequence);
    if (s && !s->closed) {
        s->closed = 1;
        s->last = last_update;
        check_end(s);
    } else ++untracked;
    pthread_mutex_unlock(&sequence_lock);
}

unsigned pc_frame_sequence_samples(uint32_t sequence, uint64_t after,
                                   PcFrameSample *out, unsigned limit)
{
    unsigned copied = 0;
    if (!out || !limit) return 0;
    pthread_mutex_lock(&sequence_lock);
    const Sequence *s = find_sequence(sequence);
    if (s && after < s->total) {
        if (s->total-after > PC_EXEC_HISTORY) after = s->total-PC_EXEC_HISTORY;
        while (after < s->total && copied < limit)
            out[copied++] = s->samples[after++ % PC_EXEC_HISTORY];
    }
    pthread_mutex_unlock(&sequence_lock);
    return copied;
}

void pc_frame_omitted(const PcFrameTag *tag, PcFrameOmission reason)
{
    unsigned required = PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    pthread_mutex_lock(&sequence_lock);
    Sequence *s = tag && tag->version == PC_FRAME_TAG_VERSION &&
        (tag->valid & required) == required && tag->update ? find_sequence(tag->sequence) : NULL;
    if (!s || s->closed || (reason != PC_FRAME_OMIT_DEADLINE && reason != PC_FRAME_OMIT_HELD))
        ++untracked;
    else {
        ++omitted_totals[reason];
        if (reason == PC_FRAME_OMIT_DEADLINE) ++s->deadline_omits;
        else ++s->held_omits;
        if (s->count == PC_EXEC_HISTORY) ++omission_loss;
        else {
            s->omitted[(s->head+s->count++)%PC_EXEC_HISTORY] = tag->update;
            check_end(s);
        }
    }
    pthread_mutex_unlock(&sequence_lock);
}

typedef struct {
    uint64_t id, requested, completed, stalled, released;
    uint64_t opens_ns, reads_ns;
    uint32_t detail;
} Stages;
typedef struct {
    PcFrameTag tag;
    Stages stages;
    PcFrameCost cost;
    uint64_t post, exec;
    uint32_t shaders, pipelines;
    int result;
} HostPresent;
typedef struct {
    HostPresent host;
    PcFrameSample sample;
    PcVkFrameEvent queue, retire;
    uint64_t tick, queue_gap, post_gap;
    int64_t shift;                      /* of the clock at that tick */
    unsigned group;
    int ready;
} JoinedFrame;

/* The executor never waits on a guest mutex in a callback. Present consumes
 * the TLS handoff exactly once. Other producers (e.g. video) have no id. */
static _Thread_local Stages stages[IN_FLIGHT];
static _Thread_local HostPresent incoming;
static HostPresent current;
static HostPresent kept;                /* returned as PC_VK_KEPT, its event is still to come */
static uint64_t returned_at, kept_at;   /* pc_vk_present did, for `current` and for `kept` */
static uint64_t latest_return, checkpoint;
static JoinedFrame pending_frames[IN_FLIGHT];
static unsigned first_frame, frame_count;
static struct { uint64_t id; unsigned phase, interval; int answered; } feedback[PC_EXEC_HISTORY];
static unsigned shown_phase, shown_interval;    /* of the last image of the title */
static uint64_t lost_events, unknown_ids, unmatched, mixed, overflow, missing_queue;
static _Atomic uint64_t stage_loss, span_loss;
static _Atomic int hidden;
void pc_frame_visible(int visible) { atomic_store(&hidden, !visible); }

/* The timer owner dispatches one request while the executor still holds
 * it (pc_frame_dispatch.inc). Publish by id before dispatch. A bypassed
 * request can never match a later reuse of the same buffer address. */
static struct {
    _Atomic uint64_t id, tick;
    _Atomic int64_t shift;
    _Atomic uint32_t detail, cut;
} requests[IN_FLIGHT];
static _Atomic uint64_t recovered_cuts;

/* Only a complete first picture of a known non-interactive sequence.
 * Never shorten an ordinary display interval or predict a new picture. */
static int transition_cut(const PcFrameTag *t)
{
    const unsigned need=PC_TAG_HAS_PHASE|PC_TAG_HAS_UPDATE|PC_TAG_HAS_SEQUENCE|
                        PC_TAG_HAS_INTERVAL|PC_TAG_HAS_VIEW_COUNT;
    const unsigned flags=PC_TAG_WHOLE|PC_TAG_DISCONTINUITY;
    return (t->valid&need)==need && t->sequence && t->sequence!=UINT32_MAX && t->update &&
           t->interval==2 && t->view_count==1 &&
           (t->flags&(flags|PC_TAG_MIXED|PC_TAG_INTERMEDIATE))==flags &&
           (t->phase==PC_TAG_PHASE_REACTION || t->phase==PC_TAG_PHASE_WIPE ||
            t->phase==PC_TAG_PHASE_INTRO || t->phase==PC_TAG_PHASE_REPLAY);
}
static _Atomic uint64_t dispatch_id;
static struct { _Atomic uint64_t count, elapsed, bytes; } spans[SPAN_BUCKETS];

static uint64_t present_id(const PcFrameTag *tag)
{
    return tag && tag->version == PC_FRAME_TAG_VERSION &&
           (tag->valid & PC_TAG_HAS_PRESENT) ? tag->present_id : 0;
}

/* Images the guest asked to replace by the one before, by update serial. An
 * image whose update is unknown to the executor is always shown. */
enum { HOLDS = 8 };
static _Atomic uint32_t holds[HOLDS], holds_asked, holds_done;
static int hold_requested;              /* render owner, from request to completion */

void pc_frame_hold(uint32_t update)
{
    if (!update) return;
    atomic_fetch_add_explicit(&holds_asked,1,memory_order_relaxed);
    atomic_store_explicit(&holds[update%HOLDS],update,memory_order_release);
}

static int hold_matches(const PcFrameTag *tag)
{
    if (!(tag->valid & PC_TAG_HAS_UPDATE) || !tag->update) return 0;
    uint32_t update = tag->update;
    return atomic_compare_exchange_strong(&holds[update%HOLDS],&update,0);
}

int pc_frame_take_hold(void)
{
    const int hold = hold_requested;
    hold_requested = 0;
    return hold;
}

void pc_frame_held(void) { atomic_fetch_add_explicit(&holds_done,1,memory_order_relaxed); }

static void frame_stage(const PcFrameTag *tag, uint32_t stage, uint32_t detail, uint64_t now)
{
    if (stage == PC_FRAME_STAGE_REQUESTED) hold_requested = tag && hold_matches(tag);
    uint64_t id = present_id(tag);
    if (!id) { ++stage_loss; return; }
    Stages *s = &stages[id%IN_FLIGHT];
    if (s->id != id) {
        if (s->id) ++stage_loss;
        *s = (Stages){.id=id};
    }
    switch (stage) {
    case PC_FRAME_STAGE_REQUESTED: {
        /* Completed process-wide operations since the previous request.
         * Overlaps with rendering and other threads are possible. */
        static _Thread_local uint64_t last_opens, last_reads;
        uint64_t opens=atomic_load_explicit(&spans[PC_FRAME_SPAN_FILE_OPEN].elapsed,memory_order_relaxed);
        uint64_t reads=atomic_load_explicit(&spans[PC_FRAME_SPAN_FILE_READ].elapsed,memory_order_relaxed);
        s->opens_ns=opens-last_opens;
        s->reads_ns=reads-last_reads;
        last_opens=opens;
        last_reads=reads;
        s->requested=now;
        s->detail=detail;
        unsigned i=id%IN_FLIGHT;
        atomic_store(&requests[i].tick,0);
        atomic_store(&requests[i].detail,detail);
        atomic_store(&requests[i].cut,!hold_requested && transition_cut(tag));
        atomic_store(&requests[i].id,id);
        atomic_store_explicit(&dispatch_id,id,memory_order_release);
        break;
    }
    case PC_FRAME_STAGE_COMPLETED: s->completed=now; break;
    case PC_FRAME_STAGE_STALLED: s->stalled=now; break;
    case PC_FRAME_STAGE_RELEASED: s->released=now; break;
    default: ++stage_loss;
    }
}

static void frame_present(const PcFrameTag *tag, const PcFrameCost *cost)
{
    uint64_t id = present_id(tag);
    if (incoming.tag.present_id) ++stage_loss;
    incoming = (HostPresent){0};
    if (!id) return;
    incoming.tag = *tag;
    Stages *s = &stages[id%IN_FLIGHT];
    if (s->id == id) {
        incoming.stages = *s;
        s->id = 0;
    }
    if (cost) incoming.cost = *cost;
    else memset(&incoming.cost, 0xff, sizeof incoming.cost);
}

static void frame_span(const PcFrameSpan *span)
{
    if (!span || span->end_ns == PC_FRAME_NS_UNKNOWN || span->end_ns < span->begin_ns ||
        span->kind < PC_FRAME_SPAN_FILE_OPEN || span->kind > PC_FRAME_SPAN_SAVE ||
        span->stage >= SPAN_BUCKETS-PC_FRAME_SPAN_SAVE) { ++span_loss; return; }
    unsigned i = span->kind + (span->kind == PC_FRAME_SPAN_SAVE ? span->stage : 0);
    atomic_fetch_add_explicit(&spans[i].count, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&spans[i].elapsed, span->end_ns-span->begin_ns, memory_order_relaxed);
    atomic_fetch_add_explicit(&spans[i].bytes, span->bytes, memory_order_relaxed);
}

#ifdef TOPSPIN_DISPLAY_HANDLER
#include "kernel/pc_display.h"
/* The timer publishes the queue identity before it wakes the executor.
 * A reader joins it to one clock snapshot, never two separate predictions. */
static struct {
    _Atomic uint64_t version, epoch, tick, time, released_at;
    _Atomic uint32_t context, serial, wait, released_serial;
} flip;

static int frame_next_flip(PcFlipSlot *slot)
{
    if (slot->released && !slot->epoch) {
        /* Also for a request that the title's own handler took. */
        PcDisplayClock clock;
        pc_display_clock(&clock);
        if (!clock.epoch || !clock.last_ns || !clock.due[1]) return 0;
        *slot=(PcFlipSlot){.epoch=clock.epoch, .due=clock.last_ns, .after=clock.due[1], .released=1};
        return 1;
    }
    for (unsigned i=0; i<4; ++i) {
        uint64_t version=flip.version;
        if (version&1) continue;
        PcFlipSlot next={.epoch=flip.epoch, .context=flip.context, .serial=flip.serial};
        uint64_t tick=flip.tick, time=flip.time, released=flip.released_at;
        uint32_t wait=flip.wait, serial=flip.released_serial;
        PcDisplayClock clock;
        pc_display_clock(&clock);
        if (version!=flip.version) continue;
        if (!next.epoch || next.epoch!=clock.epoch || tick!=clock.ticks) return 0;
        if (slot->epoch) {
            if (slot->epoch!=next.epoch || slot->context!=next.context) return 0;
            if (released && slot->serial==serial) {
                slot->released=1;
                slot->due=released;
                slot->after=clock.due[1];
                return 1;
            }
            if (slot->serial!=next.serial) return 0;
        }
        if (!wait || wait>=PC_DISPLAY_LOOKAHEAD) return 0;
        next.before=wait>1 ? clock.due[wait-1] : time;
        next.due=clock.due[wait];
        next.after=clock.due[wait+1];
        if (!next.before || !next.due || !next.after) return 0;
        *slot=next;
        return 1;
    }
    return 0;
}
#else
static int frame_next_flip(PcFlipSlot *slot) { (void)slot; return 0; }
#endif

const PcFrameCallbacks *pc_frame_host_callbacks(void)
{
    static const PcFrameCallbacks callbacks = {
        .version = PC_FRAME_TAG_VERSION, .stage = frame_stage, .present = frame_present,
        .span = frame_span, .next_flip = frame_next_flip
    };
    return &callbacks;
}

uint64_t pc_frame_take_present(void)
{
    current = incoming;
    incoming = (HostPresent){0};
    if (!current.tag.present_id) memset(&current.cost, 0xff, sizeof current.cost);
    return current.tag.present_id;
}

void pc_frame_post_return(uint64_t sdl_ns, uint64_t exec_ns, uint32_t shaders,
                          uint32_t pipelines, int result)
{
    current.post = sdl_ns;
    latest_return = sdl_ns;
    if (!checkpoint) checkpoint = sdl_ns;
    current.exec = exec_ns;
    current.shaders = shaders;
    current.pipelines = pipelines;
    current.result = result;
    returned_at = pc_frame_clock_ns();
}

/* The outcome of a kept picture comes with an event of its own. That of the one
 * before it is among those just drained. */
static void keep_current(void)
{
    if (!current.post || current.result != PC_VK_KEPT) return;
    if (kept.post) ++missing_queue;
    kept = current;
    kept_at = returned_at;
    current = (HostPresent){0};
}

void pc_frame_kept_lost(void)
{
    if (!kept.post) return;
    const PcVkFrameEvent e = { .version = PC_VK_FRAME_EVENT_VERSION, .kind = PC_VK_EVENT_QUEUED,
        .result = PC_VK_SKIPPED, .present_id = kept.tag.present_id, .time_ns = pc_frame_clock_ns(), .later = 1 };
    pc_frame_gpu_event(&e);
}

/* Render-owner statistics. The two last-success timestamps deliberately
 * survive every phase change, omission, skip and interval change. */
typedef struct {
    FrameHistogram h;
    uint64_t late, over20, over50;
} Intervals;
typedef struct {
    Intervals post, queue;
    FrameHistogram exec, fence, service, gpu, wake, retirement, display, delay, waited;
    uint64_t outcomes[5], shaders, pipelines, misses, unknown, gpu_misses;
    uint64_t whole, half, no_tick, retired, displayed, doubtful, unseen, untimed, between, first_id, last_id, count;
    int64_t debt, peak;
    uint64_t debt_samples;
} Pacing;
enum { GROUPS = 64, OUTLIER_RADIUS = 8 };
typedef struct {
    uint32_t sequence, phase, interval, views;
    Pacing stats;
} Group;
static Group groups[GROUPS];
static Pacing totals, phases[PC_TAG_PHASES][8];
static const char *const phase_names[PC_TAG_PHASES] = {
    "unknown", "startup", "load", "input_wait", "intro", "live",
    "reaction", "wipe", "replay", "paused", "transition", "suspended"
};
static const char *worker_image;
static uint32_t generation, leg;
static uint64_t worker_start, first_queue, first_draw, last_queue, last_post;
static uint64_t repeated, unexplained;
static uint64_t no_time, group_loss, anomalies, transitions, sequences_done, truncated_total;
typedef struct {
    JoinedFrame context[2*OUTLIER_RADIUS+1];
    unsigned next, count, following, triggered;
} OutlierRing;
static OutlierRing played_ring, replay_ring;
/* Keep the worst entry independently. A loading gap must not consume
 * the diagnostic slots for the first live or replay transition. */
static JoinedFrame entry_peak;
static int entered_play;
static struct {
    uint64_t origin, ticks;
    int64_t shift;
    uint32_t phase, sequence, interval, update;
} grid;

void pc_frame_worker_start(const char *image, uint32_t number, uint32_t route, uint64_t start)
{
    worker_image=image;
    generation=number;
    leg=route;
    worker_start=start;
}

static uint64_t period(uint64_t ticks)
{
    return ticks/60*UINT64_C(1000000000) + ticks%60*UINT64_C(1000000000)/60;
}

static int valid_time(uint64_t ns) { return ns && ns!=UINT64_MAX; }

static uint64_t difference(uint64_t now, uint64_t prev)
{
    return valid_time(now) && valid_time(prev) && now>=prev ? now-prev : UINT64_MAX;
}

static void duration(FrameHistogram *h, uint64_t ns)
{
    if (ns!=UINT64_MAX) observe_duration(h,ns);
}

static void interval_sample(Intervals *s, uint64_t gap, uint32_t interval)
{
    if (gap==UINT64_MAX) return;
    observe_duration(&s->h,gap);
    s->late += interval && gap>period(interval)+1500000;
    s->over20 += gap>20000000;
    s->over50 += gap>50000000;
}

static void print_pacing(const Pacing *s, const char *phase, unsigned interval,
                         uint32_t sequence, unsigned views, const char *scope)
{
    const Intervals *a=&s->post, *b=&s->queue;
    fprintf(stderr,"[FRAME-SUMMARY] mode=%s phase=%s requested_ms=%.2f n=%"PRIu64
            " p50=%.2f p95=%.2f p99=%.2f max=%.2f late=%"PRIu64" over50ms=%"PRIu64
            " exec_p95=%.2f fence_p95=%.2f shaders=%"PRIu64" pipelines=%"PRIu64
            " over20ms=%"PRIu64" max_ns=%"PRIu64" scope=%s gen=%u leg=%u seq=%u views=%u"
            " first=%"PRIu64" last=%"PRIu64"\n",
            worker_image,phase,interval*1000.0/60,a->h.n,percentile(&a->h,50),
            percentile(&a->h,95),percentile(&a->h,99),a->h.maximum/1e6,a->late,a->over50,
            percentile(&s->exec,95),percentile(&s->fence,95),s->shaders,s->pipelines,
            a->over20,a->h.maximum,scope,generation,leg,sequence,views,s->first_id,s->last_id);
    fprintf(stderr,"[FRAME-PACING] mode=%s phase=%s interval=%u scope=%s gen=%u leg=%u seq=%u views=%u"
            " n=%"PRIu64" p50=%.2f p95=%.2f p99=%.2f max=%.2f max_ns=%"PRIu64
            " late=%"PRIu64" over20ms=%"PRIu64" over50ms=%"PRIu64
            " queued=%"PRIu64" skipped=%"PRIu64" offscreen=%"PRIu64" failed=%"PRIu64" deferred=%"PRIu64
            " whole=%"PRIu64" half=%"PRIu64" misses=%"PRIu64" ready_unknown=%"PRIu64
            " no_tick=%"PRIu64" debt_n=%"PRIu64" debt_ns=%"PRId64" peak_ns=%"PRId64
            " service_n=%"PRIu64" service_p95=%.2f gpu_n=%"PRIu64" gpu_p95=%.2f gpu_misses=%"PRIu64
            " wake_n=%"PRIu64" wake_p95=%.2f wake_max_ns=%"PRIu64" fence_n=%"PRIu64
            " retired=%"PRIu64" retire_p95=%.2f scanout=%s displayed=%"PRIu64" display_n=%"PRIu64
            " display_p95=%.2f display_max_ns=%"PRIu64" display_p50=%.2f doubtful=%"PRIu64
            " unseen=%"PRIu64" untimed=%"PRIu64" between=%"PRIu64
            " delay_p50=%.2f delay_p95=%.2f delay_max_ns=%"PRIu64" waited_p50=%.2f waited_p95=%.2f\n",
            worker_image,phase,interval,scope,generation,leg,sequence,views,
            b->h.n,percentile(&b->h,50),percentile(&b->h,95),percentile(&b->h,99),
            b->h.maximum/1e6,b->h.maximum,b->late,b->over20,b->over50,
            s->outcomes[PC_VK_QUEUED+1],s->outcomes[PC_VK_SKIPPED+1],s->outcomes[PC_VK_OFFSCREEN+1],
            s->outcomes[PC_VK_FAILED+1],s->outcomes[PC_VK_DEFERRED+1],s->whole,s->half,s->misses,
            s->unknown,s->no_tick,s->debt_samples,s->debt,s->peak,
            s->service.n,percentile(&s->service,95),s->gpu.n,percentile(&s->gpu,95),s->gpu_misses,
            s->wake.n,percentile(&s->wake,95),s->wake.maximum,s->fence.n,s->retired,
            percentile(&s->retirement,95),s->displayed?"feedback":"unknown",s->displayed,
            s->display.n,percentile(&s->display,95),s->display.maximum,percentile(&s->display,50),
            s->doubtful,s->unseen,s->untimed,s->between,percentile(&s->delay,50),percentile(&s->delay,95),s->delay.maximum,
            percentile(&s->waited,50),percentile(&s->waited,95));
}

/* The renderer only copies snapshots. The host formats them after input
 * polling, with a single consumer at shutdown even on a firmware exit. */
enum { REPORT_CAPACITY=128 };
typedef struct {
    const char *scope, *phase;
    uint32_t sequence, interval, views, last, truncated;
    uint64_t total, omitted, held;
    Pacing stats;
} PendingReport;
static PendingReport reports[REPORT_CAPACITY];
static atomic_uint report_head, report_tail;
static uint64_t reports_lost;
static pthread_mutex_t consumer_lock=PTHREAD_MUTEX_INITIALIZER;

static PendingReport *reserve_report(void)
{
    unsigned tail=atomic_load_explicit(&report_tail,memory_order_relaxed);
    if (tail-atomic_load_explicit(&report_head,memory_order_acquire)>=REPORT_CAPACITY) {
        ++reports_lost;
        return NULL;
    }
    return &reports[tail%REPORT_CAPACITY];
}

static void queue_pacing(const Pacing *s, const char *phase, unsigned interval,
                         uint32_t sequence, unsigned views, const char *scope)
{
    PendingReport *r=reserve_report();
    if (!r) return;
    r->scope=scope;
    r->phase=phase;
    r->interval=interval;
    r->sequence=sequence;
    r->views=views;
    r->stats=*s;
    atomic_fetch_add_explicit(&report_tail,1,memory_order_release);
}

static void flush_reports(unsigned limit)
{
    pthread_mutex_lock(&consumer_lock);
    unsigned head=atomic_load_explicit(&report_head,memory_order_relaxed);
    while (limit-- && head!=atomic_load_explicit(&report_tail,memory_order_acquire)) {
        const PendingReport *r=&reports[head%REPORT_CAPACITY];
        if (r->scope)
            print_pacing(&r->stats,r->phase,r->interval,r->sequence,r->views,r->scope);
        else
            fprintf(stderr,"[FRAME-PACING] gen=%u leg=%u seq=%u end=%u samples=%"PRIu64
                    " omitted_deadline=%"PRIu64" omitted_held=%"PRIu64" truncated=%u\n",
                    generation,leg,r->sequence,r->last,r->total,r->omitted,r->held,r->truncated);
        atomic_store_explicit(&report_head,++head,memory_order_release);
    }
    pthread_mutex_unlock(&consumer_lock);
}

void pc_frame_poll_report(void)
{
    if (atomic_load(&report_head)!=atomic_load(&report_tail)) flush_reports(1);
}

static unsigned sequence_group(const PcFrameTag *t, const PcFrameSample *p)
{
    if (!(t->valid & PC_TAG_HAS_SEQUENCE) || !t->sequence) return GROUPS;
    pthread_mutex_lock(&sequence_lock);
    const Sequence *s=find_sequence(t->sequence);
    int tracked=s && !s->complete;
    pthread_mutex_unlock(&sequence_lock);
    if (!tracked) return GROUPS;
    unsigned views=(t->valid & PC_TAG_HAS_VIEW_COUNT) ? t->view_count : 0;
    unsigned vacant=GROUPS;
    for (unsigned i=0; i<GROUPS; ++i) {
        Group *g=groups+i;
        if (g->sequence==t->sequence && g->phase==p->phase &&
            g->interval==p->interval && g->views==views) return i;
        if (!g->sequence && vacant==GROUPS) vacant=i;
    }
    if (vacant==GROUPS) ++group_loss;
    else groups[vacant]=(Group){.sequence=t->sequence,.phase=p->phase,.interval=p->interval,.views=views};
    return vacant;
}

/* A truncated record is evidence of a missing end, never a clean finish. */
static void report_closed(void)
{
    if (!atomic_exchange(&closed_pending,0)) return;
    for (unsigned i=0; i<SEQUENCES; ++i) {
        pthread_mutex_lock(&sequence_lock);
        Sequence *s=sequences+i;
        if (!s->complete || s->reported) {
            pthread_mutex_unlock(&sequence_lock);
            continue;
        }
        uint32_t id=s->id, last=s->last;
        unsigned truncated=s->truncated;
        uint64_t total=s->total, omitted=s->deadline_omits, held=s->held_omits;
        s->reported=1;
        pthread_mutex_unlock(&sequence_lock);
        truncated_total+=truncated;
        int emit=++sequences_done<=128;
        PendingReport *r=emit ? reserve_report() : NULL;
        if (r) {
            r->scope=NULL;
            r->sequence=id;
            r->last=last;
            r->total=total;
            r->omitted=omitted;
            r->held=held;
            r->truncated=truncated;
            atomic_fetch_add_explicit(&report_tail,1,memory_order_release);
        }
        for (unsigned j=0; j<GROUPS; ++j) {
            Group *g=groups+j;
            if (g->sequence!=id) continue;
            if (emit) queue_pacing(&g->stats,phase_names[g->phase],g->interval,id,g->views,"sequence");
            g->sequence=0;
        }
    }
}

static void add_queue(Pacing *s, const JoinedFrame *f)
{
    const PcFrameSample *p=&f->sample;
    if (!s->count++) s->first_id=p->present_id;
    s->last_id=p->present_id;
    ++s->outcomes[p->result+1];
    s->whole += !!(p->flags & PC_TAG_WHOLE);
    s->half += !!(p->flags & PC_TAG_INTERMEDIATE);
    s->shaders += f->host.shaders;
    s->pipelines += f->host.pipelines;
    s->misses += !!(p->missed & PC_FRAME_MISS_SERVICE);
    s->unknown += !!(p->missed & PC_FRAME_READY_UNKNOWN);
    s->no_tick += !valid_time(f->tick);
    if (p->deadline_ns!=UINT64_MAX && valid_time(f->queue.time_ns)) {
        s->debt=p->debt_ns;
        if (!s->debt_samples++ || s->debt>s->peak) s->peak=s->debt;
    }
    interval_sample(&s->post,f->post_gap,p->interval);
    interval_sample(&s->queue,f->queue_gap,p->interval);
    duration(&s->exec,f->host.exec);
    duration(&s->service,p->service_ns);
    duration(&s->wake,f->host.cost.wake_late_ns);
}

static void add_retirement(Pacing *s, const JoinedFrame *f)
{
    if (!f->retire.kind) return;
    ++s->retired;
    duration(&s->fence,f->retire.fence_ns);
    duration(&s->retirement,difference(f->retire.time_ns,f->queue.time_ns));
    duration(&s->gpu,f->sample.gpu_ns);
    s->gpu_misses += !!(f->sample.missed & PC_FRAME_MISS_GPU);
}

/* The first observed target tick fixes the grid. Subsequent due requests
 * cannot move that origin. Missing ticks remain invalid even when the
 * requested period is known. Omitted intermediate updates consume one tick. */
static void schedule_frame(JoinedFrame *f)
{
    PcFrameSample *p=&f->sample;
    const PcFrameTag *t=&f->host.tag;
    const PcFrameCost *cost=&f->host.cost;
    uint32_t seq=(t->valid & PC_TAG_HAS_SEQUENCE) ? t->sequence : 0;
    if (cost->busy_ns!=UINT64_MAX && cost->software_ns<UINT64_MAX-cost->busy_ns)
        p->service_ns=cost->busy_ns+cost->software_ns;
    unsigned i=p->present_id%IN_FLIGHT;
    if (p->present_id && atomic_load(&requests[i].id)==p->present_id &&
        ((f->host.stages.detail>>5)&7u)==p->interval) {
        f->tick=atomic_load_explicit(&requests[i].tick,memory_order_acquire);
        f->shift=atomic_load_explicit(&requests[i].shift,memory_order_relaxed);
    }
    /* A cut changes the shot, not the clock. MIXED may describe only a
     * view or actor conflict. Use the fields that survived intersection. */
    if (p->phase!=grid.phase || seq!=grid.sequence) {
        if (grid.phase && ++transitions<=64) {
            const Pacing *s=&phases[grid.phase][grid.interval];
            queue_pacing(s,phase_names[grid.phase],grid.interval,0,0,"transition");
        }
        grid.origin=0;
    }
    grid.phase=p->phase;
    grid.sequence=seq;
    grid.interval=p->interval;
    if (!p->phase || !p->interval || p->phase==PC_TAG_PHASE_SUSPENDED ||
        p->phase==PC_TAG_PHASE_PAUSED) {
        grid.origin=0;
        return;
    }
    if (grid.origin) {
        grid.ticks+=p->interval;
        if (seq && grid.update && p->update && grid.update==p->update) ++repeated;
        else if (seq && grid.update && p->update && next_update(grid.update)!=p->update) {
            unsigned omits=0;
            pthread_mutex_lock(&sequence_lock);
            Sequence *s=find_sequence(seq);
            if (s) for (unsigned n=0; n<PC_EXEC_HISTORY; ++n) {
                uint32_t u=s->omitted[n];
                if (u && (uint32_t)(u-grid.update)<(uint32_t)(p->update-grid.update) && u!=grid.update)
                    ++omits;
            }
            pthread_mutex_unlock(&sequence_lock);
            grid.ticks+=omits;
            uint32_t distance=p->update-grid.update-(p->update<grid.update);
            if (distance!=1+omits) ++unexplained;
        }
    } else if (valid_time(f->tick)) {
        grid.origin=f->tick;
        grid.shift=f->shift;
        grid.ticks=0;
    }
    grid.update=p->update;
    if (!valid_time(f->tick)) return;
    /* The clock follows the display. Its grid moves with it. */
    p->deadline_ns=grid.origin+period(grid.ticks)+(uint64_t)(f->shift-grid.shift);
    /* A queue return follows its target tick even at perfect cadence.
     * Signed debt includes that baseline latency. Judge growth within
     * this grid, not the absolute offset or a change between grids. */
    if (valid_time(f->queue.time_ns))
        p->debt_ns=(int64_t)f->queue.time_ns-(int64_t)p->deadline_ns;
    /* COMPLETED is the executor's readiness boundary before pacing. A
     * late fence observation alone cannot prove work was pending then. */
    if (valid_time(f->host.stages.completed))
        p->missed=f->host.stages.completed>p->deadline_ns ? PC_FRAME_MISS_SERVICE : 0;
}

/* Timing the original pictures alone includes the intervening present
 * when a replay starts interpolation. Track all successful submissions
 * independently. These are queue times, not display scanout timestamps. */
static uint64_t last_output;
static Intervals output_gaps[PC_TAG_PHASES];
static void observe_output(unsigned phase, uint64_t when)
{
    if (!valid_time(when)) return;
    if (last_output && when>=last_output)
        interval_sample(&output_gaps[phase],when-last_output,2);
    last_output=when;
}

static void observe_queue(JoinedFrame *f)
{
    PcFrameSample *p=&f->sample;
    if (atomic_load(&hidden)) p->phase=PC_TAG_PHASE_SUSPENDED;
    f->queue_gap=f->post_gap=UINT64_MAX;
    if (p->result==PC_VK_QUEUED) {
        uint64_t q=f->queue.time_ns;
        f->post_gap=difference(f->host.post,last_post);
        last_post=f->host.post;
        if (valid_time(q)) {
            observe_output(p->phase,q);
            if (!first_queue) first_queue=q;
            if (p->present_id && !first_draw) first_draw=q;
            f->queue_gap=difference(q,last_queue);
            last_queue=q;
        } else ++no_time;
    }
    schedule_frame(f);
    f->group=sequence_group(&f->host.tag,p);
    add_queue(&totals,f);
    add_queue(&phases[p->phase][p->interval],f);
    if (f->group<GROUPS) add_queue(&groups[f->group].stats,f);
}

/* Keep neighbors across phase boundaries, but reserve the trigger itself
 * for the first anomaly in the requested class of play. */
static void remember_frame(OutlierRing *ring, const JoinedFrame *f, int trigger)
{
    if (ring->triggered && !ring->following) return;
    if (ring->triggered) --ring->following;
    else if (trigger) { ring->triggered=1; ring->following=OUTLIER_RADIUS; }
    ring->context[ring->next]=*f;
    ring->next=(ring->next+1)%(2*OUTLIER_RADIUS+1);
    if (ring->count<(ring->triggered ? 2*OUTLIER_RADIUS+1 : OUTLIER_RADIUS)) ++ring->count;
}

static void observe_retirement(JoinedFrame *f)
{
    PcFrameSample *p=&f->sample;
    if (p->interval && p->gpu_ns!=UINT64_MAX && p->gpu_ns>period(p->interval))
        p->missed|=PC_FRAME_MISS_GPU;
    add_retirement(&totals,f);
    add_retirement(&phases[p->phase][p->interval],f);
    if (f->group<GROUPS) add_retirement(&groups[f->group].stats,f);
    uint64_t limit=p->interval ? period(p->interval)+1500000 : 20000000;
    int replay=p->phase==PC_TAG_PHASE_REPLAY;
    int played=p->phase==PC_TAG_PHASE_LIVE || p->phase==PC_TAG_PHASE_REACTION ||
               p->phase==PC_TAG_PHASE_WIPE || p->phase==PC_TAG_PHASE_INTRO;
    int anomaly=p->result!=PC_VK_QUEUED || (p->missed & PC_FRAME_MISS_SERVICE) ||
        (f->queue_gap!=UINT64_MAX && f->queue_gap>limit) ||
        (f->post_gap!=UINT64_MAX && f->post_gap>limit);
    if (played || replay) entered_play=1;
    if (!entered_play && p->interval==2 && p->result==PC_VK_QUEUED &&
        f->queue_gap!=UINT64_MAX && f->queue_gap>limit &&
        f->queue_gap>entry_peak.queue_gap) entry_peak=*f;
    anomalies+=anomaly && (played || replay);
    remember_frame(&played_ring,f,played && anomaly);
    remember_frame(&replay_ring,f,replay && anomaly);
}

static void publish_sample(JoinedFrame *f)
{
    const PcFrameTag *t = &f->host.tag;
    PcFrameSample *p = &f->sample;
    if (!(t->valid & PC_TAG_HAS_SEQUENCE) || !t->sequence) return;
    pthread_mutex_lock(&sequence_lock);
    /* publish_ready drains in queue order. A later sequence has reached
     * retirement even if its own history was refused. Reclaim closed older
     * histories with a lost tail without inventing a sample for that tail. */
    for (unsigned i=0; i<SEQUENCES; ++i) {
        Sequence *older=sequences+i;
        if (older->id && older->closed && !older->complete && serial_after(t->sequence,older->id))
            finish_sequence(older,1);
    }
    Sequence *s = find_sequence(t->sequence);
    if (s && !s->complete) {
        p->ordinal = ++s->total;
        s->samples[(s->total-1)%PC_EXEC_HISTORY] = *p;
        if (p->update) s->retired = p->update;
        check_end(s);
    } else ++untracked;
    pthread_mutex_unlock(&sequence_lock);
}

/* What became of an image, some images after it was queued: one of the title, a
 * picture between two of them, which belongs with the title's picture it was
 * made after, or one without a number (video). Only certain times are measured. */
static void observe_display(const PcVkFrameEvent *e)
{
    if (e->source_id) {
        const unsigned i = e->source_id % PC_EXEC_HISTORY;
        const int title = e->picture == PC_VK_PICTURE_TITLE;
        if (feedback[i].id != e->source_id || (title && feedback[i].answered) ||
            (e->kind == PC_VK_EVENT_DISPLAYED && !valid_time(e->time_ns))) { ++unmatched; return; }
        shown_phase=feedback[i].phase;
        shown_interval=feedback[i].interval;
        feedback[i].answered|=title;
    }
    Pacing *const sums[]={&phases[shown_phase][shown_interval],&totals};
    for (unsigned i=0; i<2; ++i) {
        Pacing *s=sums[i];
        if (e->kind == PC_VK_EVENT_UNSEEN) ++s->unseen;
        else if (e->kind == PC_VK_EVENT_UNTIMED) ++s->untimed;
        else if (!e->certain) ++s->doubtful;
        else {
            ++s->displayed;
            duration(&s->display,e->display_gap_ns);
            duration(&s->delay,difference(e->time_ns,e->queued_ns));
            duration(&s->waited,e->waited_ns);
        }
    }
}

/* A picture between two of the title's was queued. The host keeps no record of
 * it, so its queue and retirement have nothing to join. */
static void observe_between(const PcVkFrameEvent *e)
{
    if (e->kind != PC_VK_EVENT_QUEUED || e->result != PC_VK_QUEUED) return;
    const unsigned i = e->source_id % PC_EXEC_HISTORY;
    unsigned phase=e->source_id && feedback[i].id==e->source_id ? feedback[i].phase : shown_phase;
    observe_output(atomic_load(&hidden) ? PC_TAG_PHASE_SUSPENDED : phase,e->time_ns);
    ++totals.between;
    if (e->source_id && feedback[i].id == e->source_id) ++phases[feedback[i].phase][feedback[i].interval].between;
    else ++phases[shown_phase][shown_interval].between;
}

/* Retire in queue order, even when a no-submission result overtakes an
 * outstanding fence. Never manufacture a retired sample on overflow. */
static void publish_ready(void)
{
    while (frame_count && pending_frames[first_frame].ready) {
        observe_retirement(&pending_frames[first_frame]);
        publish_sample(&pending_frames[first_frame]);
        first_frame = (first_frame+1)%IN_FLIGHT;
        --frame_count;
    }
}

static JoinedFrame *pending_id(uint64_t id)
{
    for (unsigned i=0; i<frame_count; ++i) {
        JoinedFrame *f = &pending_frames[(first_frame+i)%IN_FLIGHT];
        if (f->sample.present_id == id) return f;
    }
    return NULL;
}

void pc_frame_gpu_event(const PcVkFrameEvent *e)
{
    if (!e || e->version != PC_VK_FRAME_EVENT_VERSION ||
        e->result<PC_VK_FAILED || e->result>PC_VK_DEFERRED) { ++unmatched; return; }
    if (e->picture == PC_VK_PICTURE_BETWEEN && e->kind <= PC_VK_EVENT_RETIRED) {
        observe_between(e);
        return;
    }
    if (e->kind == PC_VK_EVENT_QUEUED) {
        if (!e->present_id) ++unknown_ids;
        HostPresent *host = e->later ? &kept : &current;
        if (e->later) {
            /* Everything counts from when the window got it, or did not. */
            if (e->time_ns != PC_VK_NS_UNKNOWN && e->time_ns > kept_at) host->post += e->time_ns - kept_at;
            host->result = e->result;
        }
        if (!host->post || e->present_id != host->tag.present_id ||
            e->result != host->result || (e->present_id && pending_id(e->present_id))) {
            ++unmatched;
            return;
        }
        if (frame_count == IN_FLIGHT) {
            ++overflow;
            first_frame = (first_frame+1)%IN_FLIGHT;
            --frame_count;
            publish_ready();
        }
        JoinedFrame *f = &pending_frames[(first_frame+frame_count++)%IN_FLIGHT];
        *f = (JoinedFrame){.host=*host, .queue=*e};
        *host = (HostPresent){0};
        const PcFrameTag *t = &f->host.tag;
        if (t->flags & PC_TAG_MIXED) ++mixed;
        f->sample = (PcFrameSample){
            .present_id=e->present_id, .deadline_ns=UINT64_MAX, .debt_ns=-1,
            .service_ns=UINT64_MAX, .gpu_ns=UINT64_MAX, .missed=PC_FRAME_READY_UNKNOWN,
            .result=e->result, .flags=t->flags,
            .update=(t->valid & PC_TAG_HAS_UPDATE) ? t->update : 0,
            .phase=(t->valid & PC_TAG_HAS_PHASE) && t->phase < PC_TAG_PHASES ? t->phase : 0,
            .interval=(t->valid & PC_TAG_HAS_INTERVAL) && t->interval <= 7 ? t->interval : 0
        };
        observe_queue(f);
        if (e->present_id && e->result == PC_VK_QUEUED) {
            unsigned i = e->present_id % PC_EXEC_HISTORY;
            feedback[i].id = e->present_id;
            feedback[i].answered = 0;
            feedback[i].phase = f->sample.phase;
            feedback[i].interval = f->sample.interval;
        }
        /* No join is possible for an anonymous submission. */
        f->ready = !e->present_id || (!e->submissions && !e->submission);
    } else if (e->kind == PC_VK_EVENT_RETIRED) {
        JoinedFrame *f = e->present_id ? pending_id(e->present_id) : NULL;
        if (!f || f->ready || f->queue.result != e->result ||
            f->queue.submission != e->submission) { ++unmatched; return; }
        f->retire = *e;
        f->sample.gpu_ns = e->queries_lost ? PC_VK_NS_UNKNOWN : e->gpu_ns;
        f->ready = 1;
    } else if (e->kind >= PC_VK_EVENT_DISPLAYED && e->kind <= PC_VK_EVENT_UNTIMED) {
        observe_display(e);
    } else {
        ++unmatched;
        return;
    }
    publish_ready();
}

void pc_frame_drain_done(uint64_t lost)
{
    lost_events = lost;
    keep_current();
    report_closed();
    if (current.post) {
        ++missing_queue;
        if (!current.tag.present_id) ++unknown_ids;
        /* No renderer event (including the SDK stub). The host result and
         * SDL return still exist, but retirement and queue time do not. */
        JoinedFrame f={.host=current,.queue={.time_ns=PC_VK_NS_UNKNOWN},
            .sample={.deadline_ns=UINT64_MAX,.debt_ns=-1,.service_ns=UINT64_MAX,
                     .gpu_ns=UINT64_MAX,.missed=PC_FRAME_READY_UNKNOWN,.result=current.result}};
        f.host.tag=(PcFrameTag){0};
        observe_queue(&f);
        current = (HostPresent){0};
    }
    /* Preserve evidence even if a later crash prevents the final report.
     * Include skipped presents, and use SDL time on both sides. */
    if (latest_return>=checkpoint && latest_return-checkpoint>=UINT64_C(60000000000)) {
        checkpoint=latest_return;
        queue_pacing(&totals,"all",0,0,0,"progress");
    }
}
static void print_outlier(const JoinedFrame *f, const char *ring)
{
    const PcFrameTag *t=&f->host.tag;
    const PcFrameSample *p=&f->sample;
    const PcFrameCost *c=&f->host.cost;
    fprintf(stderr,"[FRAME-OUTLIER] mode=%s gen=%u leg=%u seq=%u phase=%s views=%u update=%u"
            " id=%"PRIu64" result=%d interval=%u flags=%u queue_gap_ns=%"PRIu64" post_gap_ns=%"PRIu64
            " queue_ns=%"PRIu64" tick_ns=%"PRIu64" deadline_ns=%"PRIu64" debt_ns=%"PRId64" missed=%u"
            " request_ns=%"PRIu64" complete_ns=%"PRIu64" stall_ns=%"PRIu64" release_ns=%"PRIu64
            " exec_ns=%"PRIu64" busy_ns=%"PRIu64" idle_ns=%"PRIu64" wait_ns=%"PRIu64
            " software_ns=%"PRIu64" wake_ns=%"PRIu64" acquire_ns=%"PRIu64" present_ns=%"PRIu64
            " compile_ns=%"PRIu64" fence_ns=%"PRIu64" gpu_ns=%"PRIu64" retire_ns=%"PRIu64
            " opens_ns=%"PRIu64" reads_ns=%"PRIu64
            " recording=%"PRIu64" submission=%"PRIu64" slot=%u ring=%s\n",
            worker_image,generation,leg,t->sequence,phase_names[p->phase],t->view_count,p->update,
            p->present_id,p->result,p->interval,p->flags,f->queue_gap,f->post_gap,
            f->queue.time_ns,f->tick,p->deadline_ns,p->debt_ns,p->missed,
            f->host.stages.requested,f->host.stages.completed,f->host.stages.stalled,f->host.stages.released,
            f->host.exec,c->busy_ns,c->idle_ns,c->stall_ns,c->software_ns,c->wake_late_ns,
            f->queue.acquire_ns,f->queue.queue_ns,f->queue.compile_ns,
            f->retire.kind?f->retire.fence_ns:UINT64_MAX,p->gpu_ns,
            f->retire.kind?f->retire.time_ns:UINT64_MAX,f->host.stages.opens_ns,f->host.stages.reads_ns,
            f->queue.recording,f->queue.submission,f->queue.slot,ring);
}

static void print_context(const OutlierRing *ring, const char *name)
{
    const unsigned capacity=2*OUTLIER_RADIUS+1;
    if (!ring->triggered) return;
    for (unsigned i=0; i<ring->count; ++i)
        print_outlier(&ring->context[(ring->next+capacity-ring->count+i)%capacity],name);
}

void pc_frame_stats_report(const char *image)
{
    (void)image; /* worker_image is immutable after registration. */
    report_closed();
    flush_reports(REPORT_CAPACITY);
    print_pacing(&totals,"all",0,0,0,"worker");
    for (unsigned i=0; i<PC_TAG_PHASES; ++i) for (unsigned j=0; j<8; ++j)
        if (phases[i][j].count) print_pacing(&phases[i][j],phase_names[i],j,0,0,"phase");
    for (unsigned i=0; i<PC_TAG_PHASES; ++i) {
        const Intervals *out=&output_gaps[i];
        if (!out->h.n) continue;
        fprintf(stderr,"[FRAME-OUTPUT] phase=%s n=%"PRIu64" p50=%.2f p95=%.2f max_ns=%"PRIu64
                " over20ms=%"PRIu64" late30hz=%"PRIu64" over50ms=%"PRIu64"\n",
                phase_names[i],out->h.n,percentile(&out->h,50),percentile(&out->h,95),
                out->h.maximum,out->over20,out->late,out->over50);
    }
    fprintf(stderr,"[FRAME-CUT] recovered=%"PRIu64"\n",atomic_load(&recovered_cuts));
    print_context(&played_ring,"played");
    print_context(&replay_ring,"replay");
    if (entry_peak.queue_gap) print_outlier(&entry_peak,"entry");
    for (unsigned i=1; i<SPAN_BUCKETS; ++i) {
        uint64_t n=atomic_load(&spans[i].count);
        if (n) fprintf(stderr,"[FRAME-PACING] gen=%u span=%u stage=%u n=%"PRIu64
                       " elapsed_ns=%"PRIu64" bytes=%"PRIu64"\n",generation,
                       i<PC_FRAME_SPAN_SAVE?i:PC_FRAME_SPAN_SAVE,
                       i<PC_FRAME_SPAN_SAVE?0:i-PC_FRAME_SPAN_SAVE,
                       n,atomic_load(&spans[i].elapsed),atomic_load(&spans[i].bytes));
    }
    const uint32_t asked=atomic_load(&holds_asked), done=atomic_load(&holds_done);
    if (asked) fprintf(stderr,"[SCENE-HOLD] total gen=%u asked=%u repeated=%u\n",generation,asked,done);
    pthread_mutex_lock(&sequence_lock);
    unsigned incomplete=0;
    for (unsigned i=0; i<SEQUENCES; ++i)
        incomplete+=sequences[i].id && !sequences[i].complete;
    uint64_t denied=refused, unknown=untracked, lost=omission_loss;
    uint64_t skipped=omitted_totals[PC_FRAME_OMIT_DEADLINE], held=omitted_totals[PC_FRAME_OMIT_HELD];
    pthread_mutex_unlock(&sequence_lock);
    fprintf(stderr,"[FRAME-PACING] gen=%u outcomes=%"PRIu64" unknown_id=%"PRIu64" mixed=%"PRIu64
            " missing_queue=%"PRIu64" missing_time=%"PRIu64" unmatched=%"PRIu64" pending=%u"
            " overflow=%"PRIu64" events_lost=%"PRIu64" stage_loss=%"PRIu64" span_loss=%"PRIu64
            " seq_refused=%"PRIu64" seq_unknown=%"PRIu64" incomplete=%u omitted_deadline=%"PRIu64
            " omitted_held=%"PRIu64" omission_loss=%"PRIu64" group_loss=%"PRIu64
            " sequences=%"PRIu64" transitions=%"PRIu64" anomalies=%"PRIu64
            " repeated=%"PRIu64" unexplained_gaps=%"PRIu64" truncated=%"PRIu64" reports_lost=%"PRIu64"\n",
            generation,totals.count,unknown_ids,mixed,missing_queue,no_time,unmatched,frame_count,
            overflow,lost_events,atomic_load(&stage_loss),atomic_load(&span_loss),denied,unknown,
            incomplete,skipped,held,lost,group_loss,sequences_done,transitions,anomalies,repeated,unexplained,
            truncated_total,reports_lost);
}

void pc_frame_worker_finish(uint64_t shutdown, uint64_t vk_done, uint64_t endpoints[2])
{
    endpoints[0]=first_queue;
    endpoints[1]=last_queue;
    fprintf(stderr,"[HANDOFF] mode=%s gen=%u leg=%u start_ns=%"PRIu64" first_ns=%"PRIu64
            " first_draw_ns=%"PRIu64" last_ns=%"PRIu64" shutdown_ns=%"PRIu64" finish_ns=%"PRIu64
            " vk_shutdown_ns=%"PRIu64"\n",
            worker_image,generation,leg,worker_start,first_queue,first_draw,last_queue,shutdown,
            pc_frame_clock_ns(),difference(vk_done,shutdown));
}

#else
int pc_frame_sequence_begin(const struct PcFrameTag *tag)
{
    (void)tag;
    return 0;
}

void pc_frame_sequence_end(uint32_t sequence, uint32_t last_update)
{
    (void)sequence;
    (void)last_update;
}

unsigned pc_frame_sequence_samples(uint32_t sequence, uint64_t after,
                                   PcFrameSample *out, unsigned limit)
{
    (void)sequence;
    (void)after;
    (void)out;
    (void)limit;
    return 0;
}

void pc_frame_omitted(const struct PcFrameTag *tag, PcFrameOmission reason)
{
    (void)tag;
    (void)reason;
}

const struct PcFrameCallbacks *pc_frame_host_callbacks(void)
{
    return NULL;
}

void pc_frame_gpu_event(const struct PcVkFrameEvent *event)
{
    (void)event;
}
#endif

extern _Thread_local uint32_t g_eax, g_ecx, g_edx, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern uint32_t xbox_ContiguousAllocatedBytes(void);
extern int nv2a_flip_enabled(void);
extern void nv2a_flip_increment_read(void);
extern void xbox_Nv2aRegWrite(uint32_t, uint32_t);

enum {
    FIRST_SLOT = 0x174/4, SLOT_WORDS = 3, VIDEO_MODE = 0x1b4/4,
    DISABLE_OUTPUT = 0x1b8/4, READ_INDEX = 0x1bc/4, SERIAL = 0x1c0/4,
    FIELD = 0x1d0/4, PALETTE = 0x1dc/4, UPDATE_PALETTE = 0x7dc/4,
    QUEUE_BYTES = 0x7e4, CURVE_BYTES = 768
};
static int direct;
/* Local to the clock owner. An unrelated phase can still be delivered
 * through the compatibility service on another thread. */
static _Thread_local int private_tick;
static pthread_mutex_t curve_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int pending;
static uint8_t curve[CURVE_BYTES];

int topspin_frame_queue_init(int verified)
{
    const char *value = getenv("TOPSPIN_NATIVE_SCANOUT");
    direct = verified && (!value || strcmp(value, "0") != 0);
    return direct;
}

static void publish_curve(const volatile uint32_t *request)
{
    pthread_mutex_lock(&curve_lock);
    /* The slot remains owned by the consumer until its acknowledgement. */
    memcpy(curve, (const void *)request, sizeof curve);
    atomic_store_explicit(&pending, 1, memory_order_release);
    pthread_mutex_unlock(&curve_lock);
}

int topspin_take_display_curve(uint8_t rgb[768])
{
    if (!atomic_load_explicit(&pending, memory_order_acquire)) return 0;
    pthread_mutex_lock(&curve_lock);
    memcpy(rgb, curve, sizeof curve);
    atomic_store_explicit(&pending, 0, memory_order_release);
    pthread_mutex_unlock(&curve_lock);
    return 1;
}

static int mapped(uint32_t va, size_t size)
{
    if ((va & 3) || va < 0x10000u) return 0;
    if (va >= 0x80000000u)
        return (uint64_t)(va - 0x80000000u) + size <= xbox_ContiguousAllocatedBytes();
    return (uint64_t)va + size <= xbox_GetMappedSize();
}

static uint32_t display_start(const volatile uint32_t *queue, uint32_t address)
{
    /* Preserve the old field offset for observers of the display address.
     * Vulkan already owns the resolved, full-height image. */
    if (queue[FIELD]) return address;
    const int interleaved = (queue[2] & 0xc0000000u) == 0x80000000u;
    if (interleaved && (queue[VIDEO_MODE] & 0x00200000u)) return address - queue[1];
    if (!interleaved && (queue[VIDEO_MODE] & 0x01000000u)) return address - (queue[1] >> 1);
    return address;
}

typedef struct {
    uint32_t count, offset, status;
} FrameCompletion;

static FrameCompletion consume(volatile uint32_t *queue, volatile uint32_t *displayed)
{
    uint32_t count = 0, cursor = queue[READ_INDEX];
    for (;;) {
        const uint32_t index = cursor & 1u;
        const uint32_t at = FIRST_SLOT + SLOT_WORDS * index;
        volatile uint32_t *slot = queue + at;
        uint32_t status = slot[0];
        if (!status || (status = slot[1]) != queue[SERIAL])
            return (FrameCompletion){count, 4*at, status};
        slot[0] = 0;
        const uint32_t address = slot[2];
        *displayed = address;
        if (!private_tick && !queue[DISABLE_OUTPUT])
            xbox_Nv2aRegWrite(0xfd600800u, display_start(queue, address));
        if (queue[UPDATE_PALETTE + index] == 1) {
            publish_curve(queue + PALETTE + index * (CURVE_BYTES/4));
            queue[UPDATE_PALETTE + index] = 0;
        }
        /* Direct wakeup of the command owner instead of a trapped read/OR/write. */
        nv2a_flip_increment_read();
        queue[READ_INDEX] = ++cursor;
        ++count;
    }
}

static volatile uint32_t *words(uint32_t address)
{
    return (volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + address);
}

#ifdef TOPSPIN_DISPLAY_HANDLER
#include "kernel/pc_display.h"
extern uint64_t xbox_ReadTimeStampCounter(void);
static uint32_t device_owner;
enum { DPC = 0x84/4, EARLY = 0xa4/4, ENABLE = 0xb4/4, EVENT = 0x194, EXPECTED = 0x1c4/4,
       SWAP_CALLBACK = 0x18c/4, SCHEDULED = 0x1c8/4, WRITER = 0x1cc/4 };
#ifdef TOPSPIN_PC_COMMANDS
/* Only the timer thread touches slot metadata. A due request can use the
 * last observed tick of this same serial, never a synthetic 'now'. */
typedef struct { uint64_t id, epoch; uint32_t target, cursor, context; } ScheduledFrame;
static ScheduledFrame scheduled[2];
static _Thread_local int display_owner;     /* set only by a verified timer service */
static uint32_t tick_context, tick_serial;
static uint64_t tick_time;
/* How far the clock had been moved at this tick, and how far it will be at the
 * next one. */
static int64_t tick_shift, next_shift;

static uint64_t tick_epoch, tick_index;

static void remember_tick(uint32_t context, uint32_t serial, uint64_t now, const PcDisplayClock *clock)
{
    tick_time=now;
    tick_shift=next_shift;
    tick_epoch=clock->epoch;
    tick_index=clock->ticks;
    next_shift=clock->moved_ns;
    tick_context=context;
    tick_serial=serial;
}

static void publish_next_flip(uint32_t context, const volatile uint32_t *q)
{
    ++flip.version;
    if (!q || !tick_time || tick_context!=context || tick_serial!=q[SERIAL]) {
        flip.epoch=flip.released_at=0;
    } else {
        const uint32_t slot=FIRST_SLOT+SLOT_WORDS*(q[READ_INDEX]&1u);
        if (flip.context!=context || flip.epoch!=tick_epoch || flip.tick!=tick_index)
            flip.released_at=0;
        flip.epoch=tick_epoch;
        flip.tick=tick_index;
        flip.context=context;
        flip.time=tick_time;
        flip.serial=q[slot+1];
        flip.wait=q[slot] ? q[slot+1]-tick_serial : 0;
        if (q[slot] && q[slot+1]==tick_serial) {
            flip.released_serial=tick_serial;
            flip.released_at=tick_time;
        }
    }
    ++flip.version;
}

static void schedule_request(uint32_t context, uint32_t cursor, uint32_t target, uint32_t raw)
{
    unsigned slot=cursor&1u;
    uint64_t id=atomic_exchange_explicit(&dispatch_id,0,memory_order_acquire);
    unsigned i=id%IN_FLIGHT;
    if (!id || atomic_load(&requests[i].id)!=id || atomic_load(&requests[i].detail)!=raw) {
        ++stage_loss;
        id=0;
    }
    scheduled[slot]=(ScheduledFrame){id,tick_epoch,target,cursor,context};
}

static void stamp_due(uint32_t context, const volatile uint32_t *q)
{
    if (!tick_time || tick_context!=context || tick_serial!=q[SERIAL]) return;
    uint32_t cursor=q[READ_INDEX];
    for (unsigned n=0; n<2; ++n,++cursor) {
        unsigned slot=cursor&1u, at=FIRST_SLOT+SLOT_WORDS*slot;
        if (!q[at] || q[at+1]!=tick_serial) break;
        uint64_t id=scheduled[slot].id;
        if (id && scheduled[slot].context==context && scheduled[slot].cursor==cursor &&
            scheduled[slot].target==tick_serial && atomic_load(&requests[id%IN_FLIGHT].id)==id) {
            atomic_store_explicit(&requests[id%IN_FLIGHT].shift,tick_shift,memory_order_relaxed);
            atomic_store_explicit(&requests[id%IN_FLIGHT].tick,tick_time,memory_order_release);
        }
        scheduled[slot].id=0;
    }
}

/* An unrelated interrupt can put both the request and the tick through the
 * title's own dispatcher. The same verified consumer runs after the queue
 * write. Attach only the executor request whose buffer and interval match. */
static int observe_request(uint32_t context, const volatile uint32_t *q)
{
    const uint32_t cursor=q[WRITER]-1u, at=FIRST_SLOT+SLOT_WORDS*(cursor&1u);
    if (cursor-q[READ_INDEX]>1u || !q[at] || q[at+1]!=q[SCHEDULED]) return 0;
    uint64_t id=atomic_load_explicit(&dispatch_id,memory_order_acquire);
    if (!id || atomic_load(&requests[id%IN_FLIGHT].id)!=id) return 0;
    const uint32_t raw=atomic_load(&requests[id%IN_FLIGHT].detail);
    if ((raw&31u)!=1 || q[at+2]!=((raw>>5)&~15u) || q[EXPECTED]!=q[at+1]+((raw>>5)&7u) ||
        !atomic_compare_exchange_strong(&dispatch_id,&id,0)) return 0;
    scheduled[cursor&1u]=(ScheduledFrame){id,tick_epoch,q[at+1],cursor,context};
    return 1;
}

/* Both entries can be consumed by one pulse. Do not expose the second one
 * after release of the first unless it too belongs to the observed queue. */
static int observed_queue(uint32_t context, const volatile uint32_t *q)
{
    const uint32_t first=q[READ_INDEX], count=q[WRITER]-first;
    if (count>2) return 0;
    for (unsigned n=0; n<2; ++n) {
        const uint32_t cursor=first+n, i=cursor&1u, at=FIRST_SLOT+SLOT_WORDS*i;
        if (!!q[at] != (n<count)) return 0;
        if (n>=count) continue;
        const ScheduledFrame *f=&scheduled[i];
        const unsigned index=f->id%IN_FLIGHT;
        if (!f->id || f->epoch!=tick_epoch || f->context!=context || f->cursor!=cursor || f->target!=q[at+1] ||
            atomic_load(&requests[index].id)!=f->id ||
            ((atomic_load(&requests[index].detail)>>5)&~15u)!=q[at+2]) return 0;
    }
    return 1;
}

/* The two return sites in config/frame-queues.json are shared by the USA
 * profiles. A combined dispatch writes the request first, while the timer
 * can already be one pulse ahead. Wait for the actual serial increment.
 * These observations never consume an entry, signal the event or run a DPC. */
static int observe_completion(uint32_t context, uint32_t displayed, const volatile uint32_t *q)
{
    if (!display_owner || displayed!=TOPSPIN_DISPLAY_ADDRESS || context!=tick_context ||
        !tick_time || !tick_epoch || !tick_index || !mapped(device_owner,4) || context<0x1c18u ||
        *words(device_owner)!=context-0x1c18u || q[0x14/4]!=TOPSPIN_DISPLAY_HANDLER-0x120u ||
        q[0x18/4]!=context || !q[0xa0/4] || q[ENABLE]!=1 || q[SWAP_CALLBACK] || q[0x190/4] ||
        !mapped(g_esp,4)) return 0;
    const uint32_t site=*words(g_esp);
    PcDisplayClock clock;
    pc_display_clock(&clock);
    if (clock.epoch!=tick_epoch || !clock.last_ns || !clock.due[1]) return 0;
    if (site==TOPSPIN_DISPLAY_HANDLER+0x4d2u) {
        if (q[SERIAL]!=tick_serial || clock.ticks-tick_index>1 || !observe_request(context,q)) return 0;
        if (clock.ticks!=tick_index) return 0; /* the pulse will publish both */
    } else if (site==TOPSPIN_DISPLAY_HANDLER+0x126u) {
        if (clock.ticks!=tick_index+1 || q[SERIAL]!=tick_serial+1u) return 0;
        remember_tick(context,q[SERIAL],pc_frame_clock_ns(),&clock);
    } else return 0;
    if (!observed_queue(context,q)) {
        publish_next_flip(context,NULL);
        return 0;
    }
    stamp_due(context,q);
    publish_next_flip(context,q);
    return 1;
}
#endif

/* PC output is progressive. Keep the field identifier seen by the original
 * observers, including the reversed convention of one display mode. */
static uint32_t output_field(uint32_t mode)
{
    return (mode & 0xc0000000u) != 0x40000000u;
}

static volatile uint32_t *ready_queue(uint32_t object, uint32_t handler, uint32_t context)
{
    enum {
        IRQ = 0x14, READY = 0xa0/4, DISPLAY_CALLBACK = 0x190/4,
        ALARM_LO = 0x820/4, ALARM_HI = 0x824/4
    };
    if (!direct || !nv2a_flip_enabled() || !g_xbox_mem_offset ||
        (!private_tick && (handler != TOPSPIN_DISPLAY_HANDLER - 0x120u || object != context + IRQ)) ||
        !mapped(context, 0x828) ||
        context < 0x1c18u || *words(device_owner) != context - 0x1c18u)
        return 0;
    volatile uint32_t *q = words(context);
    /* Extra callbacks, timer-driven retraces, a DPC already in flight or a
     * device changing state must stay on the full dispatcher. */
    if ((!private_tick && q[0] != 0xfd000000u) || !q[READY] || q[EARLY] || q[ENABLE] != 1 ||
        (q[DPC] & 0x00ff00ffu) != 0x13 || q[DPC+3] != TOPSPIN_DISPLAY_HANDLER + 0x890u ||
        q[DPC+4] != context || q[DISPLAY_CALLBACK] || q[ALARM_LO] || q[ALARM_HI] ||
        (q[EVENT/4] & 0x00ff00ffu) != 0x00040000u)
        return 0;
    return q;
}

#ifdef TOPSPIN_PC_COMMANDS
/* A missed cut can use the most recent REAL pulse, at most 3/4 of a refresh
 * late. The next target remains two pulses from that serial. Require an
 * empty queue and the same clock generation, context, request and buffer.
 * No synthetic pulse, dropped entry or extra simulation step. */
static int recover_cut(const volatile uint32_t *q,uint32_t context,uint32_t request)
{
    if (!display_owner || !tick_time || !tick_epoch || tick_context!=context ||
        tick_serial!=q[SERIAL] || q[WRITER]!=q[READ_INDEX] || q[FIRST_SLOT] ||
        q[FIRST_SLOT+SLOT_WORDS] || q[DISABLE_OUTPUT] || atomic_load(&hidden)) return 0;
    uint64_t id=atomic_load_explicit(&dispatch_id,memory_order_acquire);
    unsigned i=id%IN_FLIGHT;
    if (!id || atomic_load(&requests[i].id)!=id || !atomic_load(&requests[i].cut) ||
        atomic_load(&requests[i].detail)!=request) return 0;
    PcDisplayClock clock;
    pc_display_clock(&clock);
    uint64_t now=pc_frame_clock_ns();
    return clock.epoch==tick_epoch && clock.ticks==tick_index &&
           now!=PC_FRAME_NS_UNKNOWN && now>=tick_time && now-tick_time<=12500000;
}
#endif

/* USA display requests share one consumer with the clock. A callback would
 * also observe the missed interval and the sample time. Keep that case on
 * the full dispatcher, along with all unrelated software notifications. */
static int display_submit(uint32_t object, uint32_t handler,
                          uint32_t context, uint32_t request)
{
    if ((request & 31u) != 1u) return 0;
    volatile uint32_t *q = ready_queue(object, handler, context);
    if (!q || q[SWAP_CALLBACK]) {
#ifdef TOPSPIN_PC_COMMANDS
        publish_next_flip(context,NULL);
#endif
        return 0;
    }

    const uint32_t interval = (request >> 5) & 7u;
    const uint32_t serial = q[SERIAL], cursor = q[WRITER];
    uint32_t target = q[SCHEDULED] + interval;
    /* Compare in the wrapping 32-bit serial domain. A due request can be
     * consumed now only if the producer explicitly allows it. */
    const uint32_t delta = target - serial;
    if (!delta || (delta & 0x80000000u)) {
        target = serial + !(request & 0x100u);
#ifdef TOPSPIN_PC_COMMANDS
        const uint32_t overdue=serial-(q[SCHEDULED]+interval);
        if (interval==2 && target!=serial && overdue>=1 && overdue<=3 &&
            recover_cut(q,context,request)) {
            target=serial;
            ++recovered_cuts;
        }
#endif
    }
    q[DPC+5] = q[DPC+6] = 0;
    q[EXPECTED] = target + interval;
    q[SCHEDULED] = target;
    volatile uint32_t *slot = q + FIRST_SLOT + SLOT_WORDS * (cursor & 1u);
    slot[1] = target;
    slot[2] = (request >> 5) & ~15u;
    slot[0] = 1;
    q[WRITER] = cursor + 1u;
#ifdef TOPSPIN_PC_COMMANDS
    schedule_request(context,cursor,target,request);
    stamp_due(context,q);
#endif
    consume(q, words(TOPSPIN_DISPLAY_ADDRESS));
#ifdef TOPSPIN_PC_COMMANDS
    publish_next_flip(context,q);
#endif
    return 1;
}

static int display_tick(uint32_t object, uint32_t handler, uint32_t context)
{
    enum { PERIOD = 0x1d4/4, LAST_TICK = 0x1d8/4 };
    volatile uint32_t *q = ready_queue(object, handler, context);
    if (!q) {
#ifdef TOPSPIN_PC_COMMANDS
        publish_next_flip(context,NULL);
#endif
        return 0;
    }

    const uint32_t mode = q[VIDEO_MODE], field = output_field(q[2]);
    volatile uint32_t *displayed = words(TOPSPIN_DISPLAY_ADDRESS);
    if ((mode & 0x01000000u) ||
        ((q[2] & 0xc0000000u) == 0x80000000u && (mode & 0x00200000u))) {
        q[FIELD] = field;
        q[EARLY] = 1;
        const uint32_t at = FIRST_SLOT + (q[READ_INDEX] & 1u) * SLOT_WORDS;
        if (q[at] && q[at+1] == q[SERIAL]+1u) *displayed = q[at+2];
        if (!private_tick && !q[DISABLE_OUTPUT])
            xbox_Nv2aRegWrite(0xfd600800u, display_start(q, *displayed));
    }
    /* Mirror the busy interval and the two empty deferred arguments for
     * remaining readers. No guest stack, interrupt or DPC is dispatched. */
    if (!private_tick) xbox_Nv2aRegWrite(0xfd000140u, 0);
    q[DPC+5] = q[DPC+6] = 0;
    const uint32_t now = (uint32_t)xbox_ReadTimeStampCounter();
    if (q[LAST_TICK]) q[PERIOD] = now - q[LAST_TICK];
    q[LAST_TICK] = now;
    ++q[SERIAL];
#ifdef TOPSPIN_PC_COMMANDS
    display_owner=1;
    const uint64_t observed=pc_frame_clock_ns();
    PcDisplayClock clock;
    pc_display_clock(&clock);
    remember_tick(context,q[SERIAL],observed,&clock);
    stamp_due(context,q);
    publish_next_flip(context,q);
#endif
    if (!consume(q, displayed).count && q[SERIAL] == q[EXPECTED]) ++q[EXPECTED];
#ifdef TOPSPIN_PC_COMMANDS
    publish_next_flip(context,q);
#endif
    if (!(mode & 0x01000000u)) q[FIELD] = field;
    pc_display_acknowledge(context + EVENT);
    q[EARLY] = 0;
    if (!private_tick) xbox_Nv2aRegWrite(0xfd000140u, q[ENABLE]);
    return 1;
}

/* Derive the queue directly from the verified owner. No interrupt
 * object lookup, interrupt mask or scanout register is consumed. */
int topspin_frame_pump(uint32_t request)
{
    if (!device_owner || !g_xbox_mem_offset || !mapped(device_owner,4)) return 0;
    uint32_t owner=*words(device_owner);
    if (!owner || owner>UINT32_MAX-0x2440u || !mapped(owner,0x2440)) return 0;
    uint32_t context=owner+0x1c18u;
    private_tick=1;
    int handled;
    if ((request&31u)==5) {
        const uint32_t wake=context+0x1a4u;
        handled=(*words(wake)&0x00ff00ffu)==0x00040000u;
        if (handled) pc_display_acknowledge(wake);
    } else if (request) handled=display_submit(0,0,context,request);
    else handled=display_tick(0,0,context);
    private_tick=0;
    return handled;
}

int topspin_display_init(uint32_t device_pointer)
{
    const char *option = getenv("TOPSPIN_NATIVE_VBLANK");
    if (!direct || (option && !strcmp(option, "0")) || !mapped(device_pointer, 4) ||
        !mapped(TOPSPIN_DISPLAY_ADDRESS, 4)) return 0;
    device_owner = device_pointer;
    pc_display_connect(display_tick);
    const char *requests = getenv("TOPSPIN_NATIVE_FRAME_REQUESTS");
    pc_display_connect_frame(requests && !strcmp(requests,"0") ? NULL : display_submit);
    return 1;
}
#endif

int topspin_complete_frames(uint32_t displayed_address)
{
    const uint32_t va = g_ecx;
    if (!direct || !nv2a_flip_enabled() || !g_xbox_mem_offset ||
        !mapped(va, QUEUE_BYTES) || !mapped(displayed_address, 4)) return 0;
    volatile uint32_t *queue = words(va);
    if (queue[0] != 0xfd000000u) return 0;
#if defined(TOPSPIN_DISPLAY_HANDLER) && defined(TOPSPIN_PC_COMMANDS)
    const int observed=observe_completion(va,displayed_address,queue);
#endif
    FrameCompletion done = consume(queue, words(displayed_address));
#if defined(TOPSPIN_DISPLAY_HANDLER) && defined(TOPSPIN_PC_COMMANDS)
    if (observed && done.count) publish_next_flip(va,queue);
#endif
    g_ecx = va + done.offset;
    g_edx = done.status;
    g_eax = done.count;
    g_esp += 4;
    return 1;
}

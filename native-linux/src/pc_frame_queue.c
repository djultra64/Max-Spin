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
    uint64_t bins[OVERFLOW+1], n;
} FrameHistogram;
typedef struct {
    FrameHistogram frame, exec, fence;
    uint64_t maximum, late, over50, shaders, pipelines;
} FrameSummary;

static FrameSummary summary[PC_FRAME_PHASES][8];
static pthread_mutex_t summary_lock = PTHREAD_MUTEX_INITIALIZER;
/* Serializes reports and owns the copy they print. Taken before summary_lock. */
static pthread_mutex_t report_lock = PTHREAD_MUTEX_INITIALIZER;
static FrameSummary reported_summary[PC_FRAME_PHASES][8];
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

void pc_frame_stats_present(const char *image, uint64_t now, uint32_t interval,
                            uint64_t exec_ns, uint64_t fence_ns, uint32_t shaders,
                            uint32_t pipelines, int accepted)
{
    static uint64_t start, last, reported;
    if (!start) start = reported = now;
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
    pthread_mutex_lock(&summary_lock);
    FrameSummary *s = &summary[phase][interval];
    s->shaders += shaders;
    s->pipelines += pipelines;
    if (accepted) {
        if (last && now > last) {
            uint64_t dt = now-last;
            observe_duration(&s->frame, dt);
            observe_duration(&s->exec, exec_ns);
            if (exec_ns && phase <= PC_FRAME_SCENE) {
                PcExecHistory *h = &history[phase];
                h->ns[h->total++ % PC_EXEC_HISTORY] = exec_ns;
                if (h->count < PC_EXEC_HISTORY) ++h->count;
            }
            observe_duration(&s->fence, fence_ns);
            if (dt > s->maximum) s->maximum = dt;
            s->late += dt > interval * UINT64_C(1000000000)/60 + 1500000;
            s->over50 += dt > 50000000;
        }
        last = now;
    }
    pthread_mutex_unlock(&summary_lock);
    if (now-reported >= UINT64_C(60000000000)) {
        reported = now;
        pc_frame_stats_report(image);
    }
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
    uint32_t id, last, retired, omitted[PC_EXEC_HISTORY];
    unsigned closed, complete, head, count;
    uint64_t total, deadline_omits, held_omits;
    PcFrameSample samples[PC_EXEC_HISTORY];
} Sequence;
static Sequence sequences[SEQUENCES];
static unsigned next_sequence;
static pthread_mutex_t sequence_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t refused, untracked, omission_loss;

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

/* Only retire a trailing omission when its predecessor has retired. The
 * guest can already be several updates into a different sequence. */
static void check_end(Sequence *s)
{
    while (s->count && s->retired && s->omitted[s->head] == next_update(s->retired)) {
        s->retired = s->omitted[s->head];
        s->head = (s->head+1)%PC_EXEC_HISTORY;
        --s->count;
    }
    if (s->closed && s->retired == s->last) s->complete = 1;
}

int pc_frame_sequence_begin(const PcFrameTag *tag)
{
    if (!tag || tag->version != PC_FRAME_TAG_VERSION ||
        !(tag->valid & PC_TAG_HAS_SEQUENCE) || !tag->sequence) return 0;
    pthread_mutex_lock(&sequence_lock);
    if (!find_sequence(tag->sequence)) {
        for (unsigned i=0; i<SEQUENCES; ++i) {
            Sequence *s = &sequences[next_sequence++ % SEQUENCES];
            if (s->id && !s->complete) continue;
            *s = (Sequence){.id=tag->sequence};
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
    int ready;
} JoinedFrame;

/* The executor never waits on a guest mutex in a callback. Present consumes
 * the TLS handoff exactly once. Other producers (e.g. video) have no id. */
static _Thread_local Stages stages[IN_FLIGHT];
static _Thread_local HostPresent incoming;
static HostPresent current;
static JoinedFrame pending_frames[IN_FLIGHT];
static unsigned first_frame, frame_count;
static struct { uint64_t id, time; } feedback[PC_EXEC_HISTORY];
static uint64_t lost_events, unknown_ids, unmatched, mixed, overflow, missing_queue;
static _Atomic uint64_t stage_loss, span_loss;
static struct { _Atomic uint64_t count, elapsed, bytes; } spans[SPAN_BUCKETS];

static uint64_t present_id(const PcFrameTag *tag)
{
    return tag && tag->version == PC_FRAME_TAG_VERSION &&
           (tag->valid & PC_TAG_HAS_PRESENT) ? tag->present_id : 0;
}

static void frame_stage(const PcFrameTag *tag, uint32_t stage, uint32_t detail, uint64_t now)
{
    uint64_t id = present_id(tag);
    if (!id) { ++stage_loss; return; }
    Stages *s = &stages[id%IN_FLIGHT];
    if (s->id != id) {
        if (s->id) ++stage_loss;
        *s = (Stages){.id=id};
    }
    switch (stage) {
    case PC_FRAME_STAGE_REQUESTED: s->requested=now; s->detail=detail; break;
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

const PcFrameCallbacks *pc_frame_host_callbacks(void)
{
    static const PcFrameCallbacks callbacks = {
        PC_FRAME_TAG_VERSION, frame_stage, frame_present, frame_span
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
    current.exec = exec_ns;
    current.shaders = shaders;
    current.pipelines = pipelines;
    current.result = result;
}

static void publish_sample(JoinedFrame *f)
{
    const PcFrameTag *t = &f->host.tag;
    PcFrameSample *p = &f->sample;
    if (!(t->valid & PC_TAG_HAS_SEQUENCE)) return;
    pthread_mutex_lock(&sequence_lock);
    Sequence *s = find_sequence(t->sequence);
    if (s && !s->complete) {
        p->ordinal = ++s->total;
        s->samples[(s->total-1)%PC_EXEC_HISTORY] = *p;
        if (p->update) s->retired = p->update;
        check_end(s);
    } else ++untracked;
    pthread_mutex_unlock(&sequence_lock);
}

/* Retire in queue order, even when a no-submission result overtakes an
 * outstanding fence. Never manufacture a retired sample on overflow. */
static void publish_ready(void)
{
    while (frame_count && pending_frames[first_frame].ready) {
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
    if (!e || e->version != PC_VK_FRAME_EVENT_VERSION) { ++unmatched; return; }
    if (e->kind == PC_VK_EVENT_QUEUED) {
        if (!e->present_id) ++unknown_ids;
        if (!current.post || e->present_id != current.tag.present_id ||
            e->result != current.result || (e->present_id && pending_id(e->present_id))) {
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
        *f = (JoinedFrame){.host=current, .queue=*e};
        current = (HostPresent){0};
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
        if (e->present_id && e->result == PC_VK_QUEUED) {
            unsigned i = e->present_id % PC_EXEC_HISTORY;
            feedback[i].id = e->present_id;
            feedback[i].time = PC_VK_NS_UNKNOWN;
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
    } else if (e->kind == PC_VK_EVENT_DISPLAYED && e->present_id) {
        unsigned i = e->present_id % PC_EXEC_HISTORY;
        if (feedback[i].id != e->present_id || feedback[i].time != PC_VK_NS_UNKNOWN ||
            e->time_ns == PC_VK_NS_UNKNOWN) ++unmatched;
        else feedback[i].time = e->time_ns;
    } else {
        ++unmatched;
        return;
    }
    publish_ready();
}

void pc_frame_drain_done(uint64_t lost)
{
    lost_events = lost;
    if (current.post) {
        ++missing_queue;
        if (!current.tag.present_id) ++unknown_ids;
        current = (HostPresent){0};
    }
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
        if (!queue[DISABLE_OUTPUT])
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

int topspin_complete_frames(uint32_t displayed_address)
{
    const uint32_t va = g_ecx;
    if (!direct || !nv2a_flip_enabled() || !g_xbox_mem_offset ||
        !mapped(va, QUEUE_BYTES) || !mapped(displayed_address, 4)) return 0;
    volatile uint32_t *queue = words(va);
    if (queue[0] != 0xfd000000u) return 0;
    FrameCompletion done = consume(queue, words(displayed_address));
    g_ecx = va + done.offset;
    g_edx = done.status;
    g_eax = done.count;
    g_esp += 4;
    return 1;
}

#ifdef TOPSPIN_DISPLAY_HANDLER
#include "kernel/pc_display.h"
extern uint64_t xbox_ReadTimeStampCounter(void);
static uint32_t device_owner;

/* PC output is progressive. Keep the field identifier seen by the original
 * observers, including the reversed convention of one display mode. */
static uint32_t output_field(uint32_t mode)
{
    return (mode & 0xc0000000u) != 0x40000000u;
}

enum { DPC = 0x84/4, EARLY = 0xa4/4, ENABLE = 0xb4/4, EVENT = 0x194,
       EXPECTED = 0x1c4/4 };

static volatile uint32_t *ready_queue(uint32_t object, uint32_t handler, uint32_t context)
{
    enum {
        IRQ = 0x14, READY = 0xa0/4, DISPLAY_CALLBACK = 0x190/4,
        ALARM_LO = 0x820/4, ALARM_HI = 0x824/4
    };
    if (!direct || !nv2a_flip_enabled() || !g_xbox_mem_offset ||
        handler != TOPSPIN_DISPLAY_HANDLER - 0x120u ||
        !mapped(context, 0x828) || object != context + IRQ ||
        context < 0x1c18u || *words(device_owner) != context - 0x1c18u)
        return 0;
    volatile uint32_t *q = words(context);
    /* Extra callbacks, timer-driven retraces, a DPC already in flight or a
     * device changing state must stay on the full dispatcher. */
    if (q[0] != 0xfd000000u || !q[READY] || q[EARLY] || q[ENABLE] != 1 ||
        (q[DPC] & 0x00ff00ffu) != 0x13 || q[DPC+3] != TOPSPIN_DISPLAY_HANDLER + 0x890u ||
        q[DPC+4] != context || q[DISPLAY_CALLBACK] || q[ALARM_LO] || q[ALARM_HI] ||
        (q[EVENT/4] & 0x00ff00ffu) != 0x00040000u)
        return 0;
    return q;
}

/* USA display requests share one consumer with the clock. A callback would
 * also observe the missed interval and the sample time. Keep that case on
 * the full dispatcher, along with all unrelated software notifications. */
static int display_submit(uint32_t object, uint32_t handler,
                          uint32_t context, uint32_t request)
{
    enum { SWAP_CALLBACK = 0x18c/4, SCHEDULED = 0x1c8/4, WRITER = 0x1cc/4 };
    if ((request & 31u) != 1u) return 0;
    volatile uint32_t *q = ready_queue(object, handler, context);
    if (!q || q[SWAP_CALLBACK]) return 0;

    const uint32_t interval = (request >> 5) & 7u;
    const uint32_t serial = q[SERIAL], cursor = q[WRITER];
    uint32_t target = q[SCHEDULED] + interval;
    /* Compare in the wrapping 32-bit serial domain. A due request can be
     * consumed now only if the producer explicitly allows it. */
    const uint32_t delta = target - serial;
    if (!delta || (delta & 0x80000000u)) target = serial + !(request & 0x100u);
    q[DPC+5] = q[DPC+6] = 0;
    q[EXPECTED] = target + interval;
    q[SCHEDULED] = target;
    volatile uint32_t *slot = q + FIRST_SLOT + SLOT_WORDS * (cursor & 1u);
    slot[1] = target;
    slot[2] = (request >> 5) & ~15u;
    slot[0] = 1;
    q[WRITER] = cursor + 1u;
    consume(q, words(TOPSPIN_DISPLAY_ADDRESS));
    return 1;
}

static int display_tick(uint32_t object, uint32_t handler, uint32_t context)
{
    enum { PERIOD = 0x1d4/4, LAST_TICK = 0x1d8/4 };
    volatile uint32_t *q = ready_queue(object, handler, context);
    if (!q) return 0;

    const uint32_t mode = q[VIDEO_MODE], field = output_field(q[2]);
    volatile uint32_t *displayed = words(TOPSPIN_DISPLAY_ADDRESS);
    if ((mode & 0x01000000u) ||
        ((q[2] & 0xc0000000u) == 0x80000000u && (mode & 0x00200000u))) {
        q[FIELD] = field;
        q[EARLY] = 1;
        const uint32_t at = FIRST_SLOT + (q[READ_INDEX] & 1u) * SLOT_WORDS;
        if (q[at] && q[at+1] == q[SERIAL]+1u) *displayed = q[at+2];
        if (!q[DISABLE_OUTPUT])
            xbox_Nv2aRegWrite(0xfd600800u, display_start(q, *displayed));
    }
    /* Mirror the busy interval and the two empty deferred arguments for
     * remaining readers. No guest stack, interrupt or DPC is dispatched. */
    xbox_Nv2aRegWrite(0xfd000140u, 0);
    q[DPC+5] = q[DPC+6] = 0;
    const uint32_t now = (uint32_t)xbox_ReadTimeStampCounter();
    if (q[LAST_TICK]) q[PERIOD] = now - q[LAST_TICK];
    q[LAST_TICK] = now;
    ++q[SERIAL];
    if (!consume(q, displayed).count && q[SERIAL] == q[EXPECTED]) ++q[EXPECTED];
    if (!(mode & 0x01000000u)) q[FIELD] = field;
    pc_display_acknowledge(context + EVENT);
    q[EARLY] = 0;
    xbox_Nv2aRegWrite(0xfd000140u, q[ENABLE]);
    return 1;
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

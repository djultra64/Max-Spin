/* Host ordering and wakeup for the command stream. djultra64.
 *
 * Each run uses one cursor pair, either private or mapped. Selection
 * must precede creation of both threads and is final for their lifetime.
 */
#include "pc_commands.h"
#include "pc_frame_tag.h"
#include <stdatomic.h>
#include <stdlib.h>
#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__)
#include <errno.h>
#include <linux/futex.h>
#include <sched.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>
#endif

static int private_port;
static volatile uint32_t submitted, port_read;
static _Atomic uint32_t completed_record;

void pc_port_enable(void) { private_port=1; }
int pc_port_active(void) { return private_port; }
volatile uint32_t *pc_port_writer(void) { return &submitted; }
volatile uint32_t *pc_port_reader(void) { return &port_read; }
uint32_t pc_port_consumed(void) { return pc_commands_position(&port_read); }
uint32_t pc_port_record(void) { return atomic_load_explicit(&completed_record,memory_order_acquire); }

/* One writer. The CPU polls the low five bits of the record and the
 * completed reference as a pair. Ignore duplicates and out-of-window
 * references even across uint32_t rollover. */
int pc_port_complete(volatile uint32_t *done, uint32_t issued,
                     uint32_t record, uint32_t value)
{
    uint32_t current=pc_commands_position(done);
    if (value-current-1u>=issued-current || ((record^value)&31u)) return 0;
    atomic_store_explicit(&completed_record,record,memory_order_release);
#if defined(_MSC_VER) && !defined(__clang__)
    InterlockedExchange((volatile LONG *)done,(LONG)value);
#else
    __atomic_store_n(done,value,__ATOMIC_RELEASE);
#endif
    return 1;
}

static _Atomic(PcCommandRead) reader;
static _Atomic int allow_wait, published, sleeping;
static _Atomic uint32_t serial;
static _Atomic uint64_t wait_notice;
_Static_assert(sizeof serial == 4 && _Alignof(_Atomic uint32_t) >= 4,
               "the OS wait address must be a 32-bit aligned word");

int pc_commands_start(PcCommandRead read_register, int fine_timer)
{
    const char *submit = getenv("TOPSPIN_NATIVE_SUBMIT");
    const char *wait = getenv("TOPSPIN_COMMAND_WAIT");
    if (!read_register || (submit && *submit == '0')) return 0;
    atomic_store(&allow_wait, fine_timer && (!wait || *wait != '0'));
    atomic_store_explicit(&reader, read_register, memory_order_release);
    return 1;
}

uint32_t pc_commands_fence(uint32_t base)
{
    if (base != 0xfd000000u) return 0;
    PcCommandRead read_register = atomic_load_explicit(&reader, memory_order_acquire);
    if (!read_register) return 0;
    /* Non-temporal CPU writes also have to precede publication. The title's
     * cache flush has no other persistent effect on the PC register page.
     * A full fence, not only a store fence: Direct3D's wait for a fence calls
     * this between writing a command into the ring and reading the executor's
     * position back, and that read must not go ahead of the write. */
#if defined(__x86_64__) || defined(_M_X64)
    _mm_mfence();
#else
    atomic_thread_fence(memory_order_seq_cst);
#endif
    return private_port ? 0x10000u : read_register(0xfd100410u) | 0x10000u;
}

uint32_t pc_commands_ticket(void)
{
    return atomic_load_explicit(&serial, memory_order_acquire);
}

void pc_commands_notify(void)
{
    /* Pair with the recheck after sleeping=1. Fast producers avoid a system
     * call while the owner is drawing or consuming the previous batch. */
    atomic_fetch_add(&serial, 1);
    if (!atomic_load(&sleeping)) return;
#if defined(_WIN32)
    WakeByAddressSingle((void *)&serial);
#elif defined(__linux__)
    syscall(SYS_futex, &serial, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
#endif
}

static void lock_tags(void);
static void unlock_tags(void);
static void attach_marks(uint32_t previous, uint32_t value);

void pc_commands_publish(volatile uint32_t *word, uint32_t address, uint32_t value)
{
    if (address != 0xfd800040u || !atomic_load_explicit(&reader, memory_order_acquire)) {
        *word = value;  /* dummy channel, unrecognised device or diagnostic fallback */
        return;
    }
    if (private_port) word=&submitted;
    int tagged = pc_commands_tagging();
    if (tagged) {
        lock_tags();
        attach_marks(pc_commands_position(word), value);
    }
#if defined(_MSC_VER) && !defined(__clang__)
    InterlockedExchange((volatile LONG *)word, (LONG)value);
#else
    __atomic_store_n(word, value, __ATOMIC_RELEASE);
#endif
    if (tagged) unlock_tags();
    if (!atomic_load_explicit(&published, memory_order_relaxed))
        atomic_store(&published, 1);
    /* The timer may expire even if there is no work. Only a completed
     * PUT can start a command wake latency measurement. */
    if (atomic_load_explicit(&sleeping, memory_order_relaxed)) {
        uint64_t armed = PC_FRAME_NS_UNKNOWN;
        uint64_t now = pc_commands_now();
        atomic_compare_exchange_strong(&wait_notice, &armed, now);
    }
    pc_commands_notify();
}

uint32_t pc_commands_position(const volatile uint32_t *word)
{
#if defined(_MSC_VER) && !defined(__clang__)
    return (uint32_t)InterlockedCompareExchange((volatile LONG *)word, 0, 0);
#else
    return __atomic_load_n(word, __ATOMIC_ACQUIRE);
#endif
}

int pc_commands_wait(uint32_t ticket)
{
    return pc_commands_wait_timed(ticket, NULL);
}

int pc_commands_wait_timed(uint32_t ticket, uint64_t *published_ns)
{
    if (published_ns) *published_ns = 0;
    /* Other host services still require a periodic tick. If a producer is
     * racing into this window, either serial changes first or it wakes us. */
    if (!atomic_load(&published) || !atomic_load(&allow_wait)) return 0;
    if (pc_commands_ticket() != ticket) return 1;
#if defined(__x86_64__) || defined(_M_X64)
    /* Only the first gap after new work can be a burst. No spinning
     * on periodic idle ticks, even on a system with a broken clock. */
    static _Thread_local uint32_t last_burst;
    if (last_burst != ticket) {
        last_burst = ticket;
        const uint64_t begin = pc_commands_now();
        for (unsigned i = 0; i < 128; ++i) {
            for (unsigned j = 0; j < 8; ++j) {
                _mm_pause();
                if (pc_commands_ticket() != ticket) return 1;
            }
            if (pc_commands_now() - begin >= 24000) break;
        }
    }
#endif
    atomic_store(&wait_notice, PC_FRAME_NS_UNKNOWN);
    atomic_store(&sleeping, 1);
    int okay = 1;
    if (atomic_load(&serial) == ticket) {
#if defined(_WIN32)
        if (!WaitOnAddress((volatile void *)&serial, &ticket, sizeof ticket, 1))
            okay = GetLastError() == ERROR_TIMEOUT;
#elif defined(__linux__)
        const struct timespec bound = {0, 1000000L};
        long r = syscall(SYS_futex, &serial, FUTEX_WAIT_PRIVATE, ticket, &bound, NULL, 0);
        okay = r == 0 || errno == EAGAIN || errno == EINTR || errno == ETIMEDOUT;
#else
        okay = 0;
#endif
    }
    atomic_store(&sleeping, 0);
    uint64_t notice = atomic_exchange(&wait_notice, 0);
    if (published_ns && notice != PC_FRAME_NS_UNKNOWN && pc_commands_ticket() != ticket)
        *published_ns = notice;
    return okay;
}

void pc_commands_stop(void)
{
    atomic_store(&allow_wait, 0);
    atomic_store(&reader, NULL);
    atomic_store(&published, 0);
    pc_commands_notify();
}

/* Frame identity. The registration is final. */
_Static_assert(sizeof(PcFrameTag) == 88, "the frame tag layout is shared with the host");
enum { TAG_EMPTY, TAG_WRITING, TAG_READY };
static _Atomic int tag_state;
static PcFrameCallbacks tag_callbacks;
static PcFrameWorker tag_worker;

int pc_frame_tag_register(const PcFrameCallbacks *callbacks, const PcFrameWorker *worker)
{
    int empty = TAG_EMPTY;
    if (!callbacks || !worker || callbacks->version != PC_FRAME_TAG_VERSION ||
        !atomic_compare_exchange_strong(&tag_state, &empty, TAG_WRITING)) return 0;
    tag_callbacks = *callbacks;
    tag_worker = *worker;
    atomic_store_explicit(&tag_state, TAG_READY, memory_order_release);
    return 1;
}

int pc_commands_tagging(void)
{
    return atomic_load_explicit(&tag_state, memory_order_acquire) == TAG_READY;
}

const PcFrameCallbacks *pc_frame_callbacks(void)
{
    static const PcFrameCallbacks none = {.version = PC_FRAME_TAG_VERSION};
    return pc_commands_tagging() ? &tag_callbacks : &none;
}

void pc_frame_tag_init(PcFrameTag *tag)
{
    *tag = (PcFrameTag){.version = PC_FRAME_TAG_VERSION};
    if (!pc_commands_tagging() || !tag_worker.generation || !tag_worker.image) return;
    tag->generation = tag_worker.generation;
    tag->image = tag_worker.image;
    tag->leg = tag_worker.leg;
    tag->valid = PC_TAG_HAS_WORKER;
}

/* PUT, never the wake ticket, commits this stream. Writers serialize only
 * metadata and the one mapped store. A snapshot fixes the upper bound for
 * this run. Slots below it belong to the reader until it advances tag_consumed.
 * No scan locks, guest pointers or callbacks in the packet hot path. */
enum { MARK_CAP = 2048, RANGE_CAP = 16384 };
typedef struct {
    PcFrameTag tag;
    uint32_t at, reset;
} TagMark;
typedef struct {
    PcFrameTag tag;
    uint64_t allocation;
} TagRange;
static TagMark pending[MARK_CAP];
static TagRange ranges[RANGE_CAP];
static PcFrameTag active;
static PcAllocationQuery allocation_query;
static atomic_flag tag_lock = ATOMIC_FLAG_INIT;
static _Atomic uint64_t marks, overflow, unknown, mixed, ambiguous, tag_consumed;
static _Atomic uint64_t refused_marks, discarded_marks;
static uint64_t written, snapshot_end, incarnation, invalid_before, mark_epoch;
static uint32_t mark_count, publication, wrap, last_put;
static int broken;
static _Thread_local char tag_producer;
static uintptr_t owner;

static void lock_tags(void)
{
    unsigned spins = 0;
    while (atomic_flag_test_and_set_explicit(&tag_lock, memory_order_acquire)) {
        if (spins < 64) {
            ++spins;
            continue;
        }
        /* A preempted holder may be pinned to this CPU. */
#if defined(_WIN32)
        SwitchToThread();
#elif defined(__linux__)
        sched_yield();
#endif
    }
}

static void unlock_tags(void)
{
    atomic_flag_clear_explicit(&tag_lock, memory_order_release);
}

void pc_commands_track(PcAllocationQuery query)
{
    lock_tags();
    allocation_query = query;
    unlock_tags();
}

static int canonical(uint32_t a)
{
    return !(a & 3u) && (a & 0x7fffffffu) < 0x04000000u;
}

static uint64_t allocation(uint32_t at, uint32_t bytes)
{
    uint32_t base, size;
    uint64_t epoch;
    return allocation_query && allocation_query(0x80000000u | at, bytes,
                                                 &base, &size, &epoch) ? epoch : 0;
}

static TagMark *reserve_mark(void)
{
    if (mark_count == MARK_CAP) {
        ++overflow;
        broken = 1;
    }
    if (owner && owner != (uintptr_t)&tag_producer) {
        if (mark_count) broken = 1;
        else pc_frame_tag_init(&active);
    }
    if (broken) return NULL;
    owner = (uintptr_t)&tag_producer;
    return &pending[mark_count++];
}

int pc_frame_tag_mark(uint32_t at, const PcFrameTag *tag)
{
    if (!pc_commands_tagging()) {
        ++refused_marks;
        return 0;
    }
    lock_tags();
    if (!tag || tag->version != PC_FRAME_TAG_VERSION || !canonical(at) ||
        (at && !(at & 0x0fffffffu))) broken = 1;
    if (!broken && at && !mark_epoch && allocation_query) {
        mark_epoch = allocation(at & 0x0fffffffu, 4);
        if (!mark_epoch) broken = 1;
    }
    TagMark *m = reserve_mark();
    if (m) {
        m->at = at & 0x0fffffffu;
        m->reset = 0;
        PcFrameTag *t = &m->tag;
        pc_frame_tag_init(t);
        t->flags = tag->flags & (PC_TAG_WHOLE | PC_TAG_INTERMEDIATE |
                                 PC_TAG_DISCONTINUITY | PC_TAG_VERIFIED_SCENE | PC_TAG_VIEW_CUT);
#define COPY_FIELD(bit, field) if (tag->valid & bit) { t->field = tag->field; t->valid |= bit; }
        COPY_FIELD(PC_TAG_HAS_PHASE, phase)
        COPY_FIELD(PC_TAG_HAS_SEQUENCE, sequence)
        COPY_FIELD(PC_TAG_HAS_UPDATE, update)
        COPY_FIELD(PC_TAG_HAS_SHOT, shot)
        COPY_FIELD(PC_TAG_HAS_VIEW, view)
        COPY_FIELD(PC_TAG_HAS_VIEW_COUNT, view_count)
        COPY_FIELD(PC_TAG_HAS_PASS, pass)
        COPY_FIELD(PC_TAG_HAS_ACTOR, actor)
#undef COPY_FIELD
        ++marks;
    } else ++refused_marks;
    unlock_tags();
    return m != NULL;
}

void pc_frame_tag_wrap(uint32_t at, uint32_t reset)
{
    if (!pc_commands_tagging()) return;
    lock_tags();
    at = canonical(at) ? at & 0x0fffffffu : 0;
    reset = canonical(reset) ? reset & 0x0fffffffu : 0;
    if (!reset || at <= reset) broken = 1;
    if (!broken && !mark_epoch && allocation_query) {
        mark_epoch = allocation(at, 4);
        if (!mark_epoch) broken = 1;
    }
    TagMark *m = reserve_mark();
    if (m) {
        *m = (TagMark){.at = at, .reset = reset};
    }
    unlock_tags();
}

static int append_range(uint32_t begin, uint32_t end)
{
    if (begin > end) return 0;
    if (begin == end) return 1;
    if (written - atomic_load_explicit(&tag_consumed, memory_order_acquire) >= RANGE_CAP) {
        ++overflow;
        return 0;
    }
    TagRange *r = &ranges[written++ % RANGE_CAP];
    r->allocation = incarnation;
    r->tag = active;
    r->tag.valid |= PC_TAG_HAS_RANGE | PC_TAG_HAS_PUBLICATION;
    r->tag.publication = publication;
    r->tag.wrap = wrap;
    r->tag.packet_begin = begin;
    r->tag.packet_end = end;
    return 1;
}

#include "pc_command_batch.inc"

static void attach_marks(uint32_t previous, uint32_t value)
{
    uint32_t at = previous & 0x0fffffffu, put = value & 0x0fffffffu;
    uint64_t start = written;
    uint64_t epoch = canonical(value) && put ? allocation(put, 4) : 0;
    ++publication;
    if (!epoch || !canonical(previous) || !at || at != last_put ||
        epoch != incarnation || owner != (uintptr_t)&tag_producer) {
        pc_frame_tag_init(&active);
        if (incarnation && (at != last_put || epoch != incarnation)) {
            invalid_before = written;
        }
    }
    if (!epoch || !canonical(previous) || !at || allocation(at, 4) != epoch ||
        (mark_epoch && mark_epoch != epoch) ||
        (mark_count && owner != (uintptr_t)&tag_producer)) broken = 1;
    incarnation = epoch;
    const PcFrameTag *deferred = NULL;
    int addressed = 0, wrapped = 0;
    for (unsigned i = 0; i < mark_count && !broken; ++i) {
        TagMark *m = &pending[i];
        /* A leading MARK_NEXT starts at the previous PUT. Once a precise
         * boundary exists, the next safe boundary is the new PUT. A later
         * precise mark supersedes that fallback, even across a wrap. */
        if (!m->at && addressed) {
            deferred = &m->tag;
            continue;
        }
        uint32_t next = m->at ? m->at : at;
        if (m->reset) {
            /* The old interval includes the jump word itself. */
            if (allocation(next, 4) != epoch || allocation(m->reset, 4) != epoch ||
                !append_range(at, next + 4)) broken = 1;
            if (!broken) batch_append(previous & 0x0fffffffu,next+4,epoch,wrapped);
            previous=m->reset;
            wrapped=1;
            ++wrap;
            at = m->reset;
        } else {
            if (!append_range(at, next)) broken = 1;
            if (m->at) {
                addressed = 1;
                deferred = NULL;
            }
            active = m->tag;
            at = next;
        }
    }
    if (broken || !append_range(at, put)) {
        /* The entire publication rolls back, including marks accepted
         * before the failure. Wrap records are not producer marks. */
        unsigned lost = 0;
        for (unsigned i = 0; i < mark_count; ++i)
            if (!pending[i].reset) ++lost;
        if (lost) discarded_marks += lost;
        invalid_before = written = start;
        pc_frame_tag_init(&active);
        owner = 0;
        batch_drop();
    } else {
        batch_append(previous & 0x0fffffffu,put,epoch,wrapped);
        if (deferred) active = *deferred;
    }
    if (private_port && batch.pending)
        atomic_store_explicit(&batch.queued_bytes,batch.pending->used,memory_order_relaxed);
    last_put = put;
    mark_count = broken = 0;
    mark_epoch = 0;
}

/* Reader only. Keep a partial range across software stalls. No jump into
 * another allocation, lap or uncommitted publication may inherit it. */
static uint32_t tag_cursor;
static uint64_t validated;
static uint32_t read_wrap;
static int have_wrap;

void pc_commands_skip(void)
{
    atomic_store_explicit(&tag_consumed, snapshot_end, memory_order_release);
    tag_cursor = 0;
    have_wrap = 0;
    validated = 0;
}

uint32_t pc_commands_snapshot(const volatile uint32_t *put, uint32_t get)
{
    uint32_t p = pc_commands_position(put) & 0x0fffffffu;
    if (p == get || !pc_commands_tagging()) return p;
    lock_tags();
    p = pc_commands_position(put) & 0x0fffffffu;
    p = batch_acquire(get,p);
    if (private_port && batch.pending) {
        atomic_store_explicit(&batch.queued_bytes,batch.pending->used,memory_order_relaxed);
        /* Do not consume the tags of a newer publication on resumption. */
        if (p!=last_put) { unlock_tags(); return p; }
    }
    snapshot_end = written;
    if (!get || p != last_put) pc_commands_skip();
    else if (tag_consumed < invalid_before) {
        atomic_store_explicit(&tag_consumed, invalid_before, memory_order_release);
        tag_cursor = 0;
        have_wrap = 0;
    }
    validated = 0;
    unlock_tags();
    return p;
}

int pc_commands_packet(uint32_t at, uint32_t end, PcFrameTag *out)
{
    if (!pc_commands_tagging()) {
        pc_frame_tag_init(out);
        return 0;
    }
    uint64_t i = atomic_load_explicit(&tag_consumed, memory_order_relaxed);
    int found = 0, lost = 0;
    at &= 0x0fffffffu;
    end &= 0x0fffffffu;
    while (i < snapshot_end && at < end) {
        const TagRange *r = &ranges[i % RANGE_CAP];
        const PcFrameTag *t = &r->tag;
        uint32_t begin = tag_cursor ? tag_cursor : t->packet_begin;
        /* A forward skip may discard earlier ranges in this lap only.
         * Crossing the producer's wrap requires its actual landing point. */
        if (have_wrap && read_wrap != t->wrap && at != begin) {
            lost = 1;
            break;
        }
        read_wrap = t->wrap;
        have_wrap = 1;
        if (at < begin) {
            lost = 1;
            at = begin;
            continue;
        }
        if (at < t->packet_end) {
            if (validated != r->allocation) validated = allocation(at, t->packet_end - at);
            if (!validated || validated != r->allocation) {
                lost = 1;
                validated = 0;
            } else if (!found) {
                *out = *t;
                found = 1;
            } else if (out->wrap != t->wrap || out->packet_end != at ||
                       out->flags != t->flags || out->valid != t->valid ||
                       out->sequence != t->sequence || out->update != t->update ||
                       out->phase != t->phase || out->shot != t->shot ||
                       out->view != t->view || out->view_count != t->view_count ||
                       out->pass != t->pass || out->actor != t->actor) lost = 1;
            if (found) {
                out->publication = t->publication;
                out->packet_end = t->packet_end;
            }
            at = end < t->packet_end ? end : t->packet_end;
            if (at < t->packet_end) {
                tag_cursor = at;
                break;
            }
        }
        tag_cursor = 0;
        atomic_store_explicit(&tag_consumed, ++i, memory_order_release);
    }
    if (!found || lost || at != end) {
        pc_frame_tag_init(out);
        ++ambiguous;
        return 0;
    }
    return 1;
}

void pc_commands_presented(const PcFrameTag *tag)
{
    if (!pc_commands_tagging()) return;
    if (!(tag->valid & (PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_SEQUENCE))) ++unknown;
    if (tag->flags & PC_TAG_MIXED) ++mixed;
}

void pc_commands_mark_losses(uint64_t *refused, uint64_t *discarded)
{
    *refused = atomic_load(&refused_marks);
    *discarded = atomic_load(&discarded_marks);
}

void pc_frame_tag_counts(PcFrameTagCounts *out)
{
    if (out) *out = (PcFrameTagCounts){marks, overflow, unknown, mixed, ambiguous};
}

uint64_t pc_commands_now(void)
{
#if defined(_WIN32)
    LARGE_INTEGER n, f;
    if (QueryPerformanceFrequency(&f) && f.QuadPart > 0 && QueryPerformanceCounter(&n))
        return n.QuadPart / f.QuadPart * UINT64_C(1000000000) +
               n.QuadPart % f.QuadPart * UINT64_C(1000000000) / f.QuadPart;
#else
    struct timespec n;
    if (!clock_gettime(CLOCK_MONOTONIC, &n))
        return n.tv_sec * UINT64_C(1000000000) + n.tv_nsec;
#endif
    return PC_FRAME_NS_UNKNOWN;
}

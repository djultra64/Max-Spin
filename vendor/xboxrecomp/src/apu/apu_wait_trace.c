/* See apu_wait_trace.h. Events go into a ring and are written out only for a
 * long wait; counts are written every fifteen seconds. Own work: djultra64. */
#include "apu_shim.h"
#include "apu_wait_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING 256
#define SHOWN 48                /* events written for one long wait */
#define VOICES 256
#define LONG_WAIT_US 20000
#define LONG_WAITS 12           /* written out in full, then only counted */

typedef struct {
    int64_t us;
    unsigned long thread;
    int kind;
    uint32_t a, b, c;
} Event;

static struct {
    Event ring[RING];
    unsigned next;
    int64_t stopped_us[VOICES]; /* 0 when no report is outstanding */
    unsigned stop_order[VOICES], stops;
    int64_t last_summary_us;
    unsigned on, off, idle, answered, out_of_order, reused, replaced;
    unsigned isr[2], waits, long_waits, wait_ms[4];
    int64_t longest_report_us, longest_wait_us;
} t;

/* The last poll of each thread, and the wait it belongs to. */
static __thread struct {
    uint32_t caller;
    int level, worker, reported;
    unsigned polls;
    int64_t first_us, last_us;
} polling;

static volatile long busy;
static void enter(void) { while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) ; }
static void leave(void) { __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); }

int apu_wait_trace_on(void)
{
    /* Asked by the mixer and by guest threads. Whoever is first, all find the same. */
    static int known = -1;
    int on = __atomic_load_n(&known, __ATOMIC_RELAXED);
    if (on < 0) {
        const char *value = getenv("RECOMP_APU_WAIT_TRACE");
        on = value && *value == '1';
        __atomic_store_n(&known, on, __ATOMIC_RELAXED);
    }
    return on;
}

static void summary(int64_t now)
{
    if (!t.last_summary_us)
        t.last_summary_us = now;
    if (now - t.last_summary_us < 15000000)
        return;
    t.last_summary_us = now;
    fprintf(stderr, "[APU-WAIT] totals: on %u off %u idle %u answered %u out-of-order %u"
            " reused-early %u replaced %u longest-report %.3f ms; isr worker %u nested %u;"
            " waits %u (<2 ms %u, <6 ms %u, <20 ms %u, longer %u) longest %.3f ms\n",
            t.on, t.off, t.idle, t.answered, t.out_of_order, t.reused, t.replaced,
            t.longest_report_us / 1000.0, t.isr[0], t.isr[1], t.waits,
            t.wait_ms[0], t.wait_ms[1], t.wait_ms[2], t.wait_ms[3],
            t.longest_wait_us / 1000.0);
}

void apu_wait_event(int kind, uint32_t a, uint32_t b, uint32_t c)
{
    if (!apu_wait_trace_on())
        return;
    const int64_t now = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
    enter();
    t.ring[t.next++ % RING] = (Event){ now, (unsigned long)GetCurrentThreadId(), kind, a, b, c };
    switch (kind) {
    case APU_WAIT_ON:
        t.on++;
        if (a < VOICES && t.stopped_us[a]) {
            t.reused++;
            t.stopped_us[a] = 0;
        }
        break;
    case APU_WAIT_OFF:
        t.off++;
        if (a < VOICES) {
            t.stopped_us[a] = now;
            t.stop_order[a] = ++t.stops;
        }
        break;
    case APU_WAIT_IDLE:
        t.idle++;
        t.replaced += b != 0xFFFFFFFFu;
        if (a < VOICES && t.stopped_us[a]) {
            const int64_t took = now - t.stopped_us[a];
            t.answered++;
            if (took > t.longest_report_us)
                t.longest_report_us = took;
            t.stopped_us[a] = 0;
            for (int v = 0; v < VOICES; v++)
                if (t.stopped_us[v] && t.stop_order[v] < t.stop_order[a]) {
                    t.out_of_order++;
                    break;
                }
        }
        break;
    case APU_WAIT_ISR_BEGIN:
        t.isr[a != 0]++;
        break;
    default:
        break;
    }
    summary(now);
    leave();
}

static void finish_wait(void)
{
    const int64_t took = polling.last_us - polling.first_us;
    if (polling.polls >= 50) {
        enter();
        t.waits++;
        t.wait_ms[took < 2000 ? 0 : took < 6000 ? 1 : took < 20000 ? 2 : 3]++;
        if (took > t.longest_wait_us)
            t.longest_wait_us = took;
        leave();
    }
    if (polling.reported)
        fprintf(stderr, "[APU-WAIT] end: %.3f ms, %u polls, ended at %lld us\n",
                took / 1000.0, polling.polls, (long long)polling.last_us);
    polling.polls = 0;
    polling.reported = 0;
}

int apu_wait_poll(uint32_t caller, int level, int worker)
{
    const int64_t now = qemu_clock_get_us(QEMU_CLOCK_REALTIME);

    if (polling.polls && (caller != polling.caller || level != polling.level || now - polling.last_us > 1000))
        finish_wait();
    if (!polling.polls++) {
        polling.caller = caller;
        polling.level = level;
        polling.worker = worker;
        polling.first_us = now;
    }
    polling.last_us = now;
    if (polling.reported || now - polling.first_us < LONG_WAIT_US)
        return 0;
    enter();
    const unsigned index = t.long_waits;
    if (index < LONG_WAITS)
        t.long_waits++;
    leave();
    polling.reported = index < LONG_WAITS;
    return polling.reported;
}

void apu_wait_report(const uint32_t *stack, int count)
{
    static const char *const names[] = { "on", "off", "idle", "line", "front", "isr", "isr-end" };
    Event copy[SHOWN];          /* the last ones; two threads can report at once */
    unsigned shown;

    enter();
    shown = t.next < SHOWN ? t.next : SHOWN;
    for (unsigned i = 0; i < shown; i++)
        copy[i] = t.ring[(t.next - shown + i) % RING];
    leave();
    fprintf(stderr, "[APU-WAIT] thread %lu (%s) at level %d polls the time from 0x%08X since %lld us,"
            " %u polls so far; stack", (unsigned long)GetCurrentThreadId(),
            polling.worker ? "interrupt worker" : "title", polling.level, polling.caller,
            (long long)polling.first_us, polling.polls);
    for (int i = 0; i < count; i++)
        fprintf(stderr, " %08X", stack[i]);
    fputc('\n', stderr);
    for (unsigned i = 0; i < shown; i++) {
        const Event *e = &copy[i];
        fprintf(stderr, "[APU-WAIT]   %+10.3f ms thread %lu %s %X %X %X\n",
                (e->us - polling.first_us) / 1000.0, e->thread, names[e->kind], e->a, e->b, e->c);
    }
}

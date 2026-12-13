/* Pause the timer owner at every observable operation, including the
 * interval before the first register write. No real interrupt. djultra64. */
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

typedef int32_t LONG;
typedef void *HANDLE;
#define MemoryBarrier() atomic_thread_fence(memory_order_seq_cst)
#define SetEvent(event) ((void)(event))
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d failed: %s\n", __LINE__, #expr); exit(1); } } while (0)
static uint32_t nv2a_rd(uint32_t);
static void nv2a_wr(uint32_t, uint32_t);
static void nv2a_latch(uint32_t, uint32_t);
static int pc_submit_queued_frame(uint32_t data);
static void xbox_Nv2aProgressNotify(void);
#include "notifications.h"

static _Atomic uint32_t intr;
static uint32_t fifo = 1, submitted, handled, denied, writes, wakeups;
static int allow, threaded;

static void verify_stall(void)
{
    /* The executor and the title scheduler must both see the hand-off. */
    CHECK(kernel_nv2a_swm_busy());
    CHECK(kernel_nv2a_swm_waiting());
}

static uint32_t nv2a_rd(uint32_t reg)
{
    if (reg == NV2A_PGRAPH_INTR) return intr;
    CHECK(reg == 0x00400720);
    return fifo;
}

static void nv2a_wr(uint32_t reg, uint32_t value)
{
    verify_stall();
    if (reg == NV2A_PGRAPH_TRAPPED_ADDR) CHECK(value == 0x100);
    else if (reg == NV2A_PGRAPH_TRAPPED_DATA) CHECK(value == submitted);
    else CHECK(reg == NV2A_PGRAPH_NSOURCE && value == NV2A_PGRAPH_NSOURCE_NOTIFICATION);
    ++writes;
}

static void nv2a_latch(uint32_t reg, uint32_t value)
{
    verify_stall();
    CHECK(reg == NV2A_PGRAPH_INTR && value == NV2A_PGRAPH_INTR_ERROR);
    intr = value;
}

static int pc_submit_queued_frame(uint32_t value)
{
    if (!threaded) verify_stall();
    CHECK(value == (threaded ? ((handled + 1u) << 5 | 1u) : submitted));
    if (allow) ++handled;
    else ++denied;
    return allow;
}

static void xbox_Nv2aProgressNotify(void)
{
    /* The executor may be woken as soon as this function is entered. */
    if (!threaded) CHECK(!kernel_nv2a_swm_busy() && !kernel_nv2a_swm_waiting());
    ++wakeups;
}

static void enqueue(uint32_t value)
{
    submitted = value;
    kernel_nv2a_software_method(0, 0x100, value);
}

static void occupancy(unsigned expected)
{
    int queued, active;
    uint32_t pending, access;
    kernel_nv2a_swm_state(&queued, &pending, &active, &access);
    CHECK(queued == (int)expected && pending == intr && access == fifo && !active);
}

enum { COUNT = 100000 };
static void *clock_owner(void *unused)
{
    (void)unused;
    while (handled < COUNT) kernel_pgraph_present();
    return NULL;
}

int main(void)
{
    enqueue(0x10180121);
    verify_stall();
    CHECK(kernel_pgraph_present());
    CHECK(writes == 3 && intr && !handled);
    verify_stall();
    intr = 0;
    occupancy(0);
    CHECK(!kernel_nv2a_swm_busy());
    /* Repeated wraps and a second message waiting while the first is live. */
    for (uint32_t i = 0; i < 600; ++i) {
        enqueue(9); occupancy(1);
        enqueue(9); occupancy(2);
        CHECK(kernel_pgraph_present());
        occupancy(1);
        CHECK(!kernel_pgraph_present());
        intr = 0;
        CHECK(kernel_pgraph_present());
        intr = 0;
        occupancy(0);
    }
    CHECK(denied == 1 && writes == 3 * 1201);
    allow = 1;
    enqueue(0x10180121);
    CHECK(kernel_pgraph_present());
    CHECK(handled == 1 && !intr && wakeups == 1 && writes == 3 * 1201);
    CHECK(!kernel_pgraph_present());
    /* Producer and consumer exchange real C11 publications, with no external
     * lock or delay. Reuse a slot only once its previous owner lets go. */
    handled = wakeups = 0;
    threaded = 1;
    pthread_t consumer;
    CHECK(!pthread_create(&consumer, NULL, clock_owner, NULL));
    for (uint32_t i = 1; i <= COUNT; ++i) {
        enqueue((i << 5) | 1u);
        while (kernel_nv2a_swm_waiting()) {}
        CHECK(handled == i);
    }
    CHECK(!pthread_join(consumer, NULL));
    CHECK(wakeups == COUNT && handled == COUNT);
    occupancy(0);
    puts("PASS 100000 ordered PC requests, 1201 fallback requests, no premature resume");
    return 0;
}

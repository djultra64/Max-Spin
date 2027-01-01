/* Producer/consumer hand-off over the real frame gate. Own work: djultra64. */
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include "nv2a_flip.h"
#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
static int64_t now_ns(void) {
    LARGE_INTEGER time, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&time);
    return time.QuadPart / frequency.QuadPart * 1000000000LL +
           (time.QuadPart % frequency.QuadPart) * 1000000000LL / frequency.QuadPart;
}
#define THREAD DWORD WINAPI
#define pause_ms(ms) Sleep(ms)
#else
#include "platform/win32_compat.h"
#include <pthread.h>
#include <time.h>
#include <unistd.h>
static int64_t now_ns(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}
#define THREAD void *
#define pause_ms(ms) usleep((ms)*1000)
LONG InterlockedExchange(volatile LONG *p, LONG x) { return __atomic_exchange_n(p,x,__ATOMIC_SEQ_CST); }
LONG InterlockedCompareExchange(volatile LONG *p, LONG x, LONG old) {
    __atomic_compare_exchange_n(p,&old,x,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
    return old;
}
void Sleep(DWORD ms) { pause_ms(ms); }
BOOL QueryPerformanceCounter(LARGE_INTEGER *count) { count->QuadPart = now_ns(); return 1; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *hz) { hz->QuadPart = 1000000000; return 1; }
#endif

enum { ROUNDS = 160 };
static atomic_int start, left, returned;
static int64_t acknowledged[ROUNDS], latency[ROUNDS];
int guest_turn_leave(void) { atomic_fetch_add(&left, 1); return 1; }
void guest_turn_return(int released) { assert(released); atomic_fetch_add(&returned, 1); }

static THREAD consumer(void *unused)
{
    (void)unused;
    for (int i=0; i<ROUNDS; i++) {
        while (atomic_load(&start) != i + 1) pause_ms(1);
        pause_ms(2 + i%3);
        /* Writing an unchanged value must not unstall the producer. */
        nv2a_flip_surface_write(nv2a_flip_surface());
        acknowledged[i] = now_ns();
        nv2a_flip_increment_read();
    }
    while (atomic_load(&start) != ROUNDS + 1) pause_ms(1);
    pause_ms(3);
    nv2a_flip_enable(0);
    return 0;
}

static int compare(const void *a, const void *b)
{
    const int64_t x=*(const int64_t*)a, y=*(const int64_t*)b;
    return (x>y)-(x<y);
}

int main(void)
{
    nv2a_flip_enable(1);
    nv2a_flip_set_modulo(3);
    nv2a_flip_increment_write();
    assert(pc_flip_index(1)==1 && pc_flip_index(0)==0);
    pc_flip_private();
    nv2a_flip_surface_write(0x2f100000u);
    assert(!pc_flip_index(1) && !pc_flip_index(0));
    nv2a_flip_set_modulo(3);
#ifdef _WIN32
    timeBeginPeriod(1);
    HANDLE thread = CreateThread(NULL,0,consumer,NULL,0,NULL);
    assert(thread);
#else
    pthread_t thread;
    assert(!pthread_create(&thread, NULL, consumer, NULL));
#endif
    /* With a deadline: nobody acknowledges yet, so the time decides. */
    const int64_t due = now_ns() + 12000000;
    assert(nv2a_flip_wait_until((uint64_t)due) == 1);
    const int64_t late = now_ns() - due;
    assert(late >= 0 && late < 50000000);
    assert(nv2a_flip_wait_until(0) == 1);
    for (int i=0; i<ROUNDS; i++) {
        assert(nv2a_flip_stalled());
        atomic_store(&start, i+1);
        if (i & 1) nv2a_flip_wait();
        else assert(!nv2a_flip_wait_until((uint64_t)now_ns() + 5000000000ull));
        assert(!nv2a_flip_stalled());
        latency[i] = now_ns() - acknowledged[i];
        assert(acknowledged[i] > 0 && latency[i] >= 0);
        nv2a_flip_increment_write();
    }
    atomic_store(&start, ROUNDS + 1);
    nv2a_flip_wait();
    assert(!nv2a_flip_enabled());
    assert(nv2a_flip_surface()==0x2f100000u && pc_flip_index(0)==ROUNDS%3 &&
           pc_flip_index(1)==ROUNDS%3);
#ifdef _WIN32
    assert(WaitForSingleObject(thread,5000)==WAIT_OBJECT_0);
    CloseHandle(thread);
    timeEndPeriod(1);
#else
    assert(!pthread_join(thread,NULL));
#endif
    if (!atomic_load(&left) || atomic_load(&left)!=atomic_load(&returned)) {
        fputs("FAIL frame wait did not yield and restore the scheduler\n", stderr);
        return 2;
    }
    qsort(latency, ROUNDS, sizeof(*latency), compare);
    printf("PASS %d handoffs, no early return, shutdown woke waiter, paired scheduler releases. "
           "Wake delay in us p50=%lld p95=%lld p99=%lld deadline=%lld\n",ROUNDS,
           (long long)latency[ROUNDS/2]/1000,(long long)latency[ROUNDS*95/100]/1000,
           (long long)latency[ROUNDS*99/100]/1000,(long long)late/1000);
    return 0;
}

/* Real command wakeups, synthetic packets, no window or game. djultra64. */
#include "pc_commands.c" /* observe when the owner has armed the address */
#include "../src/host_timing.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint32_t shadow(uint32_t va) {
    if (va != 0xfd100410u) abort();
    return 0x809055aau;
}
static void option(const char *key, const char *value) {
#ifdef _WIN32
    if (_putenv_s(key, value)) abort();
#else
    if (setenv(key, value, 1)) abort();
#endif
}
static uint64_t micros(void) {
#ifdef _WIN32
    LARGE_INTEGER now, freq;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (uint64_t)now.QuadPart / freq.QuadPart * 1000000 +
        (uint64_t)(now.QuadPart % freq.QuadPart) * 1000000 / freq.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
#endif
}
static uint64_t cpu_us(void) {
#ifdef _WIN32
    FILETIME start, end, kernel, user;
    if (!GetThreadTimes(GetCurrentThread(), &start, &end, &kernel, &user)) abort();
    return ((((uint64_t)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime) +
            (((uint64_t)user.dwHighDateTime << 32) | user.dwLowDateTime)) / 10;
#else
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
#endif
}
static void yield_cpu(void) {
#ifdef _WIN32
    Sleep(0);
#else
    sched_yield();
#endif
}
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr,"FAIL %d %s\n",__LINE__,#c); exit(1); } } while (0)
enum { N = 512, WORDS = 64 };
static _Atomic unsigned consumed;
static volatile uint32_t cursor;
static uint32_t packet[WORDS];
static uint64_t sent, elapsed[N];
static uint64_t deadline;
static void *producer(void *unused) {
    (void)unused;
    for (unsigned i=1; i<=N; ++i) {
        while (atomic_load(&consumed) != i-1 || !atomic_load(&sleeping)) {
            REQUIRE(micros() < deadline);
            yield_cpu();
        }
        /* Alternate the race into the system wait and an actual blocked wait. */
        if (i & 1) {
            uint64_t until = micros()+150;
            while (micros() < until) { }
        }
        for (unsigned j=0; j<WORDS; ++j) packet[j] = i * 0x1921u ^ j;
        sent = micros();
        pc_commands_publish(&cursor, 0xfd800040u, i);
    }
    return NULL;
}
static int compare(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
static void idle(int park) {
    uint64_t start = micros(), cost = cpu_us();
    unsigned passes = 0;
    do {
        if (park) REQUIRE(pc_commands_wait(pc_commands_ticket()));
        else yield_cpu();
        ++passes;
    } while (micros() - start < 1000000);
    printf("%s idle passes %u, owner thread CPU %llu us, elapsed %llu us\n",
           park ? "wait" : "yield", passes, (unsigned long long)(cpu_us()-cost),
           (unsigned long long)(micros()-start));
}
int main(int argc, char **argv) {
    uint32_t ticket = pc_commands_ticket();
    REQUIRE(!pc_commands_start(NULL, 1));
    option("TOPSPIN_NATIVE_SUBMIT", "0");
    REQUIRE(!pc_commands_start(shadow, 1));
    REQUIRE(!pc_commands_fence(0xfd000000u));
    pc_commands_publish(&cursor, 0xfd800040u, 1);
    REQUIRE(cursor == 1 && pc_commands_ticket() == ticket);
    option("TOPSPIN_NATIVE_SUBMIT", "1");
    option("TOPSPIN_COMMAND_WAIT", "1");
    REQUIRE(pc_commands_start(shadow, 0)); /* coarse system timeouts */
    pc_commands_publish(&cursor, 0xfd800040u, 2);
    REQUIRE(!pc_commands_wait(pc_commands_ticket()));
    pc_commands_stop();
    option("TOPSPIN_COMMAND_WAIT", "0");
    REQUIRE(pc_commands_start(shadow, 1));
    REQUIRE(!pc_commands_fence(0xfe000000u));
    REQUIRE(pc_commands_fence(0xfd000000u) == 0x809155aau);
    pc_commands_publish(&cursor, 0xfd800040u, 2);
    REQUIRE(!pc_commands_wait(ticket));
    pc_commands_stop();
    option("TOPSPIN_COMMAND_WAIT", "1");
    REQUIRE(topspin_configure_host_timing());
    REQUIRE(pc_commands_start(shadow, 1));
    ticket = pc_commands_ticket();
    pc_commands_publish(&cursor, 0x00100000u, 17);
    REQUIRE(cursor == 17 && pc_commands_ticket() == ticket && !pc_commands_wait(ticket));
    atomic_store(&serial, UINT32_MAX);
    pc_commands_publish(&cursor, 0xfd800040u, 0);
    REQUIRE(pc_commands_ticket() == 0);
    /* A same-cursor publication or a job still advances the ticket. */
    pc_commands_publish(&cursor, 0xfd800040u, 0);
    REQUIRE(pc_commands_ticket() == 1 && pc_commands_wait(0));
    pc_commands_notify();
    REQUIRE(pc_commands_ticket() == 2 && pc_commands_wait(1));
    pthread_t worker;
    deadline = micros()+15000000u;
    REQUIRE(!pthread_create(&worker,NULL,producer,NULL));
    for (unsigned i=1; i<=N; ++i) {
        for (;;) {
            const uint32_t before = pc_commands_ticket();
            if (pc_commands_position(&cursor) == i) break;
            REQUIRE(micros() < deadline);
            REQUIRE(pc_commands_wait(before));
        }
        elapsed[i-1] = micros()-sent;
        for (unsigned j=0; j<WORDS; ++j) REQUIRE(packet[j] == (i * 0x1921u ^ j));
        atomic_store(&consumed,i);
    }
    REQUIRE(!pthread_join(worker,NULL));
    REQUIRE(pc_commands_ticket() == N+2);
    qsort(elapsed,N,sizeof *elapsed,compare);
    printf("PASS %u packets, p50/p95/p99/max %llu/%llu/%llu/%llu us\n", N,
        (unsigned long long)elapsed[N/2], (unsigned long long)elapsed[N*95/100],
        (unsigned long long)elapsed[N*99/100], (unsigned long long)elapsed[N-1]);
    if (argc == 2 && !strcmp(argv[1],"--bench")) { idle(0); idle(1); }
    pc_commands_stop();
    REQUIRE(!pc_commands_wait(pc_commands_ticket()) && !pc_commands_fence(0xfd000000u));
    return 0;
}

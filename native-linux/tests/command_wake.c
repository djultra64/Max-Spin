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
static uint64_t generation=7;
static uint32_t mapped[0x100000];
static int mapped_window(uint32_t va,uint32_t n,uint32_t *base,uint32_t *size,uint64_t *epoch)
{
    *base=0x80001000u;
    *size=sizeof mapped-0x1000;
    *epoch=generation;
    return va>=*base && n<=*size && va-*base<=*size-n;
}
static void batches(void)
{
    PcFrameWorker worker={0};
    PcFrameCallbacks hooks={.version=PC_FRAME_TAG_VERSION};
    REQUIRE(pc_frame_tag_register(&hooks,&worker));
    pc_commands_track(mapped_window);
    option("MAXSPIN_NATIVE_BATCH","1");
    REQUIRE(pc_commands_enable_batches(mapped));
    REQUIRE(!pc_commands_enable_batches(mapped));
    cursor=0x1000;
    for (uint32_t i=1;i<=4096;++i) {
        uint32_t from=cursor,limit=0x84000000u;
        mapped[from/4]=i;
        pc_commands_publish(&cursor,0xfd800040u,from+4);
        mapped[from/4]=0;
        mapped[from/4+1]=~i;
        pc_commands_publish(&cursor,0xfd800040u,from+8);
        mapped[from/4+1]=0;
        REQUIRE(pc_commands_snapshot(&cursor,from)==from+8);
        const uint32_t *v=pc_commands_view(0x80000000u+from,&limit);
        REQUIRE(v && v[0]==i && v[1]==~i && limit==0x80000000u+from+8);
        REQUIRE(!pc_commands_view(limit,&limit));
        pc_commands_skip();
    }
    uint32_t from=cursor,limit=0x84000000u;
    mapped[from/4]=0x1001;
    mapped[0x400]=0x7788;
    pc_frame_tag_wrap(from,0x1000);
    pc_commands_publish(&cursor,0xfd800040u,0x1004);
    REQUIRE(pc_commands_snapshot(&cursor,from)==0x1004);
    const uint32_t *a=pc_commands_view(0x80000000u+from,&limit);
    REQUIRE(a && a[0]==0x1001 && limit==0x80000000u+from+4);
    const uint32_t *b=pc_commands_view(0x80001000u,&limit);
    REQUIRE(b && b[0]==0x7788 && limit==0x80001004u);
    /* The next producer may fill its bank before the reader retires. */
    pc_commands_publish(&cursor,0xfd800040u,0x1020);
    REQUIRE(*a==0x1001 && *b==0x7788);
    ++generation;
    REQUIRE(pc_commands_snapshot(&cursor,0x1004)==0x1020);
    REQUIRE(!pc_commands_view(0x80001004u,&limit));
    pc_commands_publish(&cursor,0xfd800040u,0x1030);
    REQUIRE(pc_commands_snapshot(&cursor,0x1024)==0x1030);
    REQUIRE(!pc_commands_view(0x80001024u,&limit));
    pc_commands_publish(&cursor,0xfd800040u,0x301030);
    REQUIRE(pc_commands_snapshot(&cursor,0x1030)==0x301030);
    REQUIRE(!pc_commands_view(0x80001030u,&limit));
    REQUIRE(batch.full==1 && batch.committed==4097 && batch.wraps==1);
    from=cursor;
    pc_commands_publish(&cursor,0xfd800040u,from+16);
    REQUIRE(pc_commands_snapshot(&cursor,from)==from+16);
    mapped[from/4+1]=12345;
    pc_commands_publish(&cursor,0xfd800040u,from+20);
    REQUIRE(pc_commands_snapshot(&cursor,from+4)==from+20);
    limit=0x84000000u;
    a=pc_commands_view(0x80000000u+from+4,&limit);
    REQUIRE(a && *a==12345 && limit==0x80000000u+from+20 && batch.resumed==1);
    puts("PASS 4099 batches, source overwrite, wrap, reuse, capacity and modified suffix");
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
    uint64_t stamp = 123;
    REQUIRE(pc_commands_wait_timed(pc_commands_ticket(), &stamp) && !stamp);
    REQUIRE(pc_commands_wait_timed(1, &stamp) && !stamp);
    unsigned notified = 0;
    pthread_t worker;
    deadline = micros()+15000000u;
    REQUIRE(!pthread_create(&worker,NULL,producer,NULL));
    for (unsigned i=1; i<=N; ++i) {
        for (;;) {
            const uint32_t before = pc_commands_ticket();
            if (pc_commands_position(&cursor) == i) break;
            REQUIRE(micros() < deadline);
            uint64_t begin = pc_commands_now();
            REQUIRE(pc_commands_wait_timed(before, &stamp));
            if (stamp) {
                REQUIRE(stamp >= begin && stamp <= pc_commands_now());
                ++notified;
            }
        }
        elapsed[i-1] = micros()-sent;
        for (unsigned j=0; j<WORDS; ++j) REQUIRE(packet[j] == (i * 0x1921u ^ j));
        atomic_store(&consumed,i);
    }
    REQUIRE(!pthread_join(worker,NULL));
    REQUIRE(pc_commands_ticket() == N+2);
    REQUIRE(notified > 0 && notified <= N);
    printf("Timed command wakes %u/%u\n", notified, N);
    qsort(elapsed,N,sizeof *elapsed,compare);
    printf("PASS %u packets, p50/p95/p99/max %llu/%llu/%llu/%llu us\n", N,
        (unsigned long long)elapsed[N/2], (unsigned long long)elapsed[N*95/100],
        (unsigned long long)elapsed[N*99/100], (unsigned long long)elapsed[N-1]);
    if (argc == 2 && !strcmp(argv[1],"--bench")) { idle(0); idle(1); }
    batches();
    volatile uint32_t legacy=0xacedu, done=0xfffffffcu;
    pc_port_enable();
    pc_commands_publish(&legacy,0xfd800040u,0x1234u);
    REQUIRE(legacy==0xacedu && pc_commands_position(pc_port_writer())==0x1234u);
    *pc_port_reader()=0x1224u;
    REQUIRE(pc_port_consumed()==0x1224u && pc_commands_fence(0xfd000000u)==0x10000u);
    REQUIRE(pc_port_complete(&done,2u,0x12345eu,0xfffffffeu));
    REQUIRE(!pc_port_complete(&done,2u,0x12345eu,0xfffffffeu));
    REQUIRE(!pc_port_complete(&done,2u,0x123464u,4u));
    REQUIRE(!pc_port_complete(&done,2u,0x123461u,0u));
    REQUIRE(pc_port_record()==0x12345eu && done==0xfffffffeu);
    REQUIRE(pc_port_complete(&done,2u,0x123460u,0u));
    REQUIRE(done==0 && pc_port_record()==0x123460u);
    puts("PASS isolated port, wrap, delayed and duplicate references");
    volatile uint32_t *head=pc_port_writer();
    uint32_t limit=0x84000000u, packet[4];
    pc_commands_snapshot(head,0);
    mapped[0x1238/4]=11;
    pc_commands_publish(&legacy,0xfd800040u,0x1240u);
    REQUIRE(pc_commands_snapshot(head,0x1234u)==0x1240u);
    mapped[0x1238/4]=22;
    pc_frame_tag_wrap(0x1244u,0x1000u);
    pc_commands_publish(&legacy,0xfd800040u,0x1000u);
    REQUIRE(pc_commands_snapshot(head,0x1238u)==0x1240u);
    const uint32_t *saved=pc_commands_view(0x80001238u,&limit);
    REQUIRE(saved && *saved==11 && limit==0x80001240u);
    REQUIRE(pc_commands_snapshot(head,0x1240u)==0x1000u);
    limit=0x84000000u;
    REQUIRE(pc_commands_view(0x80001240u,&limit) && limit==0x80001248u);
    REQUIRE(pc_commands_copy(0x80001238u,packet,4) && packet[0]==22);
    mapped[0x1238/4]=33;
    REQUIRE(packet[0]==22 && !pc_commands_copy(0x83fffffcu,packet,2));
    REQUIRE(!pc_commands_copy(0x80000001u,packet,1) && !pc_commands_copy(0,packet,1));
    /* A cancelled bank must not cause every later submission to miss.
     * Stop inside its packet copy with another publication waiting. */
    pc_commands_publish(&legacy,0xfd800040u,0x1040u);
    batch_drop();
    REQUIRE(pc_commands_snapshot(head,0x1000u)==0x1040u);
    pc_commands_publish(&legacy,0xfd800040u,0x1080u);
    REQUIRE(pc_commands_pending_bytes()==0x40u);
    REQUIRE(pc_commands_snapshot(head,0x1020u)==0x1040u);
    REQUIRE(pc_commands_snapshot(head,0x1040u)==0x1080u);
    limit=0x84000000u;
    REQUIRE(pc_commands_view(0x80001040u,&limit) && limit==0x80001080u);
    REQUIRE(!pc_commands_pending_bytes());
    puts("PASS retained suffix, wrap at reset, recovery after cancellation and detached packet bounds");
    pc_commands_stop();
    REQUIRE(!pc_commands_wait(pc_commands_ticket()) && !pc_commands_fence(0xfd000000u));
    return 0;
}

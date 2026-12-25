/* Who may run while a device's service routine does, and where a title thread
 * takes the audio interrupt itself. The kernel bridge, interrupt levels, guest
 * CPU and audio registers are the real ones; the title calls ordinal 128 as the
 * game does. Two threads, and each step of one waits for an event or a request
 * of the other, never for a time. Own work: djultra64. */
#include "kernel/kernel_bridge.c"
#include "apu/apu_state.h"

#include <sys/mman.h>
#include <sys/wait.h>

static int failures;
#define CHECK(x) do { if (!(x)) { ++failures; fprintf(stderr, "line %d: %s\n", __LINE__, #x); } } while (0)

int xbox_save_mutation_transaction(void) { return 0; }
int xbox_save_path_transaction(void) { return 0; }
extern MCPXAPUState *g_state;
extern int xbox_IrqlOnInterruptThread(void);

enum { THUNKS = 0x20000, OBJECTS = 0x30000, TIME = 0x40000, BLOCKS = 0x50000, STACKS = 0x100000, AUDIO = 0x11000, VIDEO = 0x12000 };
enum { QUERY_TIME, RAISE, LOWER, INITIALIZE, CONNECT, DISCONNECT, CALLS };
static const uint32_t ordinals[CALLS] = { 128, 160, 161, 109, 98, 100 };
static uint32_t call(unsigned slot, unsigned n, const uint32_t *arguments)
{
    while (n--) { g_esp -= 4; BRIDGE_MEM32(g_esp) = arguments[n]; }
    g_esp -= 4; BRIDGE_MEM32(g_esp) = 0;
    recomp_lookup_kernel(KERNEL_VA_BASE + slot * 4)();
    return g_eax;
}
#define CALL(slot, ...) call(slot, sizeof((uint32_t[]){ __VA_ARGS__ }) / 4, (uint32_t[]){ __VA_ARGS__ })
static void query(void) { CALL(QUERY_TIME, TIME); }
static uint32_t raise_to(uint32_t level) { g_ecx = level; return call(RAISE, 0, NULL); }
static void lower_to(uint32_t level) { g_ecx = level; call(LOWER, 0, NULL); }

/* The audio device's enabled source, and its line. */
static void enable(uint32_t sources) { mcpx_apu_mmio_write(g_state, NV_PAPU_IEN, sources, 4); }
#define SOURCES (NV_PAPU_ISTS_GINTSTS | NV_PAPU_ISTS_FETINTSTS)
static void audio_wants(void)
{
    qatomic_or(&g_state->regs[NV_PAPU_ISTS], NV_PAPU_ISTS_FETINTSTS);
    enable(SOURCES);
}
static void video_wants(void)
{
    nv2a_wr(NV2A_PCRTC_INTR_EN_0, 1);
    nv2a_wr(NV2A_PMC_INTR_EN_0, 1);
    nv2a_wr(NV2A_PCRTC_INTR_0, NV2A_PCRTC_INTR_VBLANK);
}

/* ---- The service routines, in the title's code ---- */
#define GUEST __attribute__((section("guest_code"), noinline))
extern const char __start_guest_code[], __stop_guest_code[];
static volatile int audio_calls, video_calls, inside, other_ran, seen_other, again, wait_for_request, spread;
static HANDLE in_routine, routine_may_end, order, done;

static uint64_t requests(void)
{
    uint64_t handed, asked;
    guest_turn_counts(&handed, &asked);
    return asked;
}

/* Until the other thread has asked for the guest CPU several times. It is then
 * offered at every place where it could change hands. */
GUEST static void routine_body(void)
{
    CHECK(++inside == 1 && xbox_IrqlCurrent() == 16);
    if (wait_for_request) {
        const uint64_t before = requests();
        SetEvent(in_routine);
        if (spread) WaitForSingleObject(routine_may_end, INFINITE);
        else while (!seen_other && requests() < before + 4) {
            for (volatile int i = 0; i < 2000; ++i) seen_other |= other_ran;
            guest_turn_interrupts_enable();     /* the title's own STI changes nothing */
            query();
            SwitchToThread();
            seen_other |= other_ran;
        }
    }
    --inside;
}
GUEST static void audio_routine(void)
{
    ++audio_calls;
    mcpx_apu_mmio_write(g_state, NV_PAPU_ISTS, NV_PAPU_ISTS_FETINTSTS, 4);
    if (again) { again = 0; audio_wants(); }    /* another source, during the routine */
    routine_body();
    g_ebx = g_esi = g_edi = g_ebp = g_ecx = g_edx = 0xDEAD;
    g_esp += 12;
    g_eax = 1;
}
GUEST static void video_routine(void)
{
    ++video_calls;
    const int audio = audio_calls;
    routine_body();
    CHECK(audio_calls == audio);
    g_esp += 12;
    g_eax = 1;
}
recomp_func_t recomp_lookup(uint32_t va) { return va == AUDIO ? audio_routine : va == VIDEO ? video_routine : NULL; }
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

/* ---- The interrupt worker, one look at a time ---- */
enum { WAKE, SERVE_AUDIO, SERVE_VIDEO };
static volatile int what;
static DWORD WINAPI worker(LPVOID unused)
{
    (void)unused;
    xbox_PinToGuestCore();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    xbox_IrqlInterruptThread();
    g_esp = STACKS + 0x20000;
    g_fs_base = BLOCKS + 0x1000;
    for (;;) {
        WaitForSingleObject(order, INFINITE);
        if (what == WAKE) other_ran = 1;
        else if (what == SERVE_AUDIO) kernel_apu_service();
        else kernel_nv2a_deliver();
        SetEvent(done);
    }
    return 0;
}
static void ask(int for_what) { what = for_what; SetEvent(order); }
static void finished(void) { CHECK(WaitForSingleObject(done, 20000) == WAIT_OBJECT_0); }

static void set_up(void)
{
    /* A guest address is the host's: the runtime's own offset is 0 without a title. */
    void *const low = (void *)0x10000;
    if (mmap(low, (UINT64_C(1) << 32) - 0x10000, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0) != low) {
        perror("guest memory");
        exit(2);
    }
    if (!(g_state = calloc(1, sizeof *g_state))) exit(2);
    guest_turn_set_code(__start_guest_code, (size_t)(__stop_guest_code - __start_guest_code));
    g_fs_base = BLOCKS;                         /* where the thread's level is published */
    for (unsigned i = 0; i < CALLS; ++i) BRIDGE_MEM32(THUNKS + i * 4) = 0x80000000u | ordinals[i];
    xbox_kernel_set_thunk_address(THUNKS, CALLS);
    xbox_kernel_bridge_init();
    in_routine = CreateEventA(NULL, FALSE, FALSE, NULL);
    routine_may_end = CreateEventA(NULL, FALSE, FALSE, NULL);
    order = CreateEventA(NULL, FALSE, FALSE, NULL);
    done = CreateEventA(NULL, FALSE, FALSE, NULL);
    xbox_PinToGuestCore();
    g_esp = STACKS + 0x10000;
    CALL(INITIALIZE, OBJECTS, AUDIO, 0, 5, 5, 0, 0);
    CALL(INITIALIZE, OBJECTS + 0x100, VIDEO, 0, NV2A_VECTOR, NV2A_VECTOR, 0, 0);
    CALL(CONNECT, OBJECTS);
    CALL(CONNECT, OBJECTS + 0x100);
    CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
}

/* Where a query takes the interrupt, and what it leaves behind. */
static void check_point(void)
{
    audio_wants();
    query();
    CHECK(audio_calls == 0);                    /* the worker's */
    raise_to(3);
    query();
    lower_to(0);
    CHECK(audio_calls == 0);
    raise_to(2);
    guest_turn_interrupts_disable();
    query();
    guest_turn_interrupts_enable();
    CHECK(audio_calls == 0 && xbox_ApuIrqPending());
    const uint32_t esp = g_esp;
    g_ebx = 1; g_esi = 2; g_edi = 3; g_ebp = 4; g_ecx = 5; g_edx = 6;
    query();
    CHECK(audio_calls == 1 && !xbox_ApuIrqPending());
    CHECK(g_ebx == 1 && g_esi == 2 && g_edi == 3 && g_ebp == 4 && g_ecx == 5 && g_edx == 6 && g_esp == esp);
    query();
    CHECK(audio_calls == 1);
    /* The line comes up again during the routine: once more, one after the other. */
    again = 1;
    audio_wants();
    query();
    CHECK(audio_calls == 3 && !xbox_ApuIrqPending());
    lower_to(0);
}

/* Only what the registers still ask for, and only a connected routine. */
static void check_live(void)
{
    raise_to(2);
    audio_calls = 0;
    audio_wants();
    enable(0);
    CHECK(!xbox_ApuIrqPending());
    query();
    CHECK(audio_calls == 0);
    enable(SOURCES);
    CHECK(xbox_ApuIrqPending());
    /* Answered by another thread after the line was looked at. */
    qatomic_set(&g_state->regs[NV_PAPU_ISTS], 0);
    CHECK(xbox_ApuIrqPending());
    query();
    CHECK(audio_calls == 0);
    audio_wants();
    CALL(DISCONNECT, OBJECTS);
    CHECK(!xbox_GetConnectedInterrupt(5) && xbox_GetConnectedInterrupt(NV2A_VECTOR));
    query();
    CHECK(audio_calls == 0 && xbox_ApuIrqPending());
    CALL(CONNECT, OBJECTS);
    query();
    CHECK(audio_calls == 1 && !xbox_ApuIrqPending());
    lower_to(0);
}

/* The urgent worker wakes in the middle of a routine on a title thread. */
static void check_nested_keeps(void)
{
    audio_calls = other_ran = seen_other = 0;
    wait_for_request = 1;
    raise_to(2);
    audio_wants();
    ask(WAKE);          /* it runs at once, or as soon as this thread is asked: so once before, */
    finished();
    other_ran = 0;
    what = WAKE;
    HANDLE keep = in_routine;
    in_routine = order; /* and once woken by the routine itself */
    query();
    in_routine = keep;
    CHECK(audio_calls == 1 && !seen_other);
    finished();
    CHECK(other_ran);
    wait_for_request = 0;
    lower_to(0);
}

/* A title thread at DISPATCH_LEVEL wakes in the middle of the worker's. */
static void check_worker_keeps(int video)
{
    audio_calls = video_calls = other_ran = seen_other = 0;
    wait_for_request = 1;
    raise_to(2);
    audio_wants();
    if (video) video_wants();
    ask(video ? SERVE_VIDEO : SERVE_AUDIO);
    CHECK(WaitForSingleObject(in_routine, 20000) == WAIT_OBJECT_0);
    other_ran = 1;                              /* the routine must have returned */
    CHECK(!inside && !seen_other && video_calls == video && audio_calls == !video);
    wait_for_request = 0;
    query();
    CHECK(!inside && audio_calls == 1);
    finished();
    lower_to(0);
}

/* A lock that another guest thread owns while it waits for the guest CPU. The
 * routine cannot wait for that with the CPU in its hands. */
static CRITICAL_SECTION both;
static HANDLE has_lock;
static DWORD WINAPI lock_owner(LPVOID unused)
{
    (void)unused;
    xbox_PinToGuestCore();
    EnterCriticalSection(&both);
    SetEvent(has_lock);
    WaitForSingleObject(routine_may_end, INFINITE);
    LeaveCriticalSection(&both);
    return 0;
}
static void check_lock(void)
{
    InitializeCriticalSection(&both);
    has_lock = CreateEventA(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, lock_owner, NULL, 0, NULL));
    CHECK(WaitForSingleObject(has_lock, 20000) == WAIT_OBJECT_0);
    const int kept = guest_turn_keep();
    CHECK(kept && !guest_turn_leave());
    SetEvent(routine_may_end);                  /* now it needs the guest CPU to go on */
    EnterCriticalSection(&both);
    LeaveCriticalSection(&both);
    guest_turn_keep_end(kept);
}

/* With the threads spread over the host's processors nothing keeps others out
 * but the claim, and a title thread takes no interrupt. */
static void check_spread(void)
{
    wait_for_request = 1;
    audio_wants();
    ask(SERVE_AUDIO);
    CHECK(WaitForSingleObject(in_routine, 20000) == WAIT_OBJECT_0 && inside == 1);
    raise_to(2);
    audio_wants();
    video_wants();
    query();
    kernel_apu_service();                       /* a second claimant, twice */
    CHECK(!kernel_nv2a_deliver());
    CHECK(audio_calls == 1 && video_calls == 0 && inside == 1 && xbox_ApuIrqPending());
    CHECK(nv2a_rd(NV2A_PCRTC_INTR_0) == NV2A_PCRTC_INTR_VBLANK);
    wait_for_request = 0;
    SetEvent(routine_may_end);
    finished();
    CHECK(audio_calls == 2 && !inside && !xbox_ApuIrqPending());    /* the worker's next round */
    CHECK(kernel_nv2a_deliver() && video_calls == 1);
    audio_wants();
    query();
    CHECK(audio_calls == 2 && xbox_ApuIrqPending());
    lower_to(0);
}

int main(void)
{
    const pid_t child = fork();
    if (child < 0) return 2;
    spread = !child;
    if (spread) setenv("RECOMP_GUEST_CORES", "all", 1);
    else unsetenv("RECOMP_GUEST_CORES");
    unsetenv("RECOMP_APU_NESTED_IRQ");
    alarm(60);
    set_up();
    if (spread) check_spread();
    else {
        check_point();
        check_live();
        check_nested_keeps();
        check_worker_keeps(0);
        check_worker_keeps(1);
        check_lock();
    }
    int status = 0;
    if (!spread && (waitpid(child, &status, 0) != child || status)) ++failures;
    fprintf(stderr, "interrupt point%s: %d failures\n", spread ? ", threads spread" : "", failures);
    fflush(NULL);
    _Exit(failures != 0);
}

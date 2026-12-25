/* A title that stops a voice and waits for the APU's "voice idle" interrupt.
 * The real voice processor, frame thread and interrupt delivery, with a small
 * model of a DirectSound driver in place of the title. No game, no sound
 * device. RECOMP_APU_NESTED_IRQ=0 shows the fault this guards against: every
 * stop then lasts the driver's own 500 ms limit, and the test fails.
 * Own work: djultra64. */
#include "apu/apu_core.c"

#include <stdlib.h>

/* ---- No sound device ---- */
int xa2_init(void) { return 0; }
void xa2_shutdown(void) { }
int xa2_is_active(void) { return 0; }
int xa2_submit_samples(const int16_t *samples, int count) { (void)samples; (void)count; return 0; }
int xa2_get_buffer_size(void) { return 256; }
Xa2QueueStats xa2_take_queue_stats(void) { return (Xa2QueueStats){0}; }

/* ---- Guest memory: a physical address is an offset into this block ---- */
enum { MEMORY = 0x100000, VOICE_ARRAY = 0x10000, NOTIFIERS = 0x40000, STACK = 0x80000 };
static uint8_t *memory;
uint32_t xbox_PhysicalToVirtual(uint32_t address) { return address; }
uint32_t xbox_PhysMapGeneration(void) { return 1; }
int xbox_PhysicalNamespaceEnabled(void) { return 0; }

/* ---- What pending_interrupt.inc finds in the kernel ---- */
#ifndef DISPATCH_LEVEL
#define DISPATCH_LEVEL 2
#endif
#define BRIDGE_MEM32(address) (*(volatile uint32_t *)(memory + (address)))
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_ebp, g_esp, g_seh_ebp;
RECOMP_TLS uint32_t g_xbox_kernel_caller;
/* One thread here is the title, and always has the processor. */
#ifndef _WIN32
#define guest_turn_keep() 1
#define guest_turn_keep_end(kept) ((void)(kept))
#endif
uint32_t g_xbox_code_lo, g_xbox_code_hi;
static int level, masked, on_worker;
int xbox_IrqlCurrent(void) { return level; }
int xbox_IrqlOnInterruptThread(void) { return on_worker; }
static int interrupts_enabled(void) { return !masked; }
#define guest_turn_interrupts_enabled interrupts_enabled
static int title_routine(void);
static int kernel_raise_interrupt(uint32_t vector)
{
    const int before = level;
    if (vector != 5)
        abort();
    level = 16;
    const int claimed = title_routine();
    level = before;
    /* The routine uses the registers; none of it may reach what it stopped. */
    g_eax = g_ecx = g_edx = g_ebx = g_esi = g_edi = g_ebp = g_seh_ebp = 0xDEAD;
    g_esp -= 64;
    g_xbox_kernel_caller = 0xDEAD;
    return claimed;
}
static int bridge_va_mapped(uint32_t va, uint32_t bytes) { return va >= 0x1000 && va + bytes <= MEMORY; }
#include "kernel/interrupt_service.inc"
#include "kernel/pending_interrupt.inc"

/* ---- The driver ---- */
#define CHECK(x) do { if (!(x)) { ++failures; \
    fprintf(stderr, "line %d: %s\n", __LINE__, #x); } } while (0)
enum { MAX_SOUNDS = 8, LIMIT_US = 500000 };
typedef struct {
    uint16_t handles[2];
    int count, listed, stopping;
    int64_t stopped;
} Sound;
static MCPXAPUState *apu;
static Sound sounds[MAX_SOUNDS];
static int failures, editing, inside, calls, calls_off_level, limits, answers;
static uint16_t answered[256];
static int64_t longest;

static uint32_t reg(uint32_t address) { return (uint32_t)mcpx_apu_mmio_read(apu, address, 4); }
static void set(uint32_t address, uint32_t value) { mcpx_apu_mmio_write(apu, address, value, 4); }
static void method(uint32_t address, uint32_t value) { set(0x20000 + address, value); }
static uint32_t *voice(uint16_t handle, uint32_t offset)
{
    return (uint32_t *)(memory + VOICE_ARRAY + handle * NV_PAVS_SIZE + offset);
}

/* Take the handles out of the hardware's list, as the driver does. */
static void unlist(Sound *s)
{
    for (int i = 0; i < s->count; i++) {
        uint32_t *link = &apu->regs[NV_PAPU_TVL2D];
        while ((*link & 0xFFFF) != s->handles[i]) {
            if ((*link & 0xFFFF) == 0xFFFF)
                return;
            link = voice((uint16_t)*link, NV_PAVS_VOICE_TAR_PITCH_LINK);
        }
        *link = (*link & 0xFFFF0000u) |
                (*voice(s->handles[i], NV_PAVS_VOICE_TAR_PITCH_LINK) & 0xFFFF);
    }
    s->listed = 0;
}

static void idle_report(uint16_t handle)
{
    if (editing)
        return;
    for (int i = 0; i < MAX_SOUNDS; i++) {
        Sound *s = &sounds[i];
        /* A sound of several voices has ended when the last one has. */
        if (!s->listed || s->handles[s->count - 1] != handle)
            continue;
        CHECK(!(*voice(handle, NV_PAVS_VOICE_PAR_STATE) & NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE));
        unlist(s);
        s->stopping = 0;
        answered[answers++ & 255] = handle;
    }
}

static int title_routine(void)
{
    ++calls;
    CHECK(!inside);
    ++inside;
    calls_off_level += level != 16;
    const uint32_t status = reg(NV_PAPU_ISTS);
    if (status & NV_PAPU_ISTS_GINTSTS) {
        set(NV_PAPU_ISTS, status);
        if (status & NV_PAPU_ISTS_FETINTSTS) {
            const uint32_t front = reg(NV_PAPU_FECTL);
            if ((front & NV_PAPU_FECTL_FETRAPREASON) == NV_PAPU_FECTL_FETRAPREASON_REQUESTED &&
                reg(NV_PAPU_FEDECMETH) == SE2FE_IDLE_VOICE)
                idle_report((uint16_t)reg(NV_PAPU_FEDECPARAM));
            set(NV_PAPU_FECTL, (front & ~NV_PAPU_FECTL_FEMETHMODE) | NV_PAPU_FECTL_FEMETHMODE_HALTED);
            set(NV_PAPU_FECTL, front & ~NV_PAPU_FECTL_FEMETHMODE);
        }
        /* A read in the driver's own code, at the device's level. */
        xbox_InterruptPoint();
    }
    --inside;
    return (status & NV_PAPU_ISTS_GINTSTS) != 0;
}

static void start(Sound *s)
{
    ++editing;
    for (int i = s->count - 1; i >= 0; i--) {
        *voice(s->handles[i], NV_PAVS_VOICE_PAR_STATE) = NV_PAVS_VOICE_PAR_STATE_PAUSED;
        method(NV1BA0_PIO_SET_ANTECEDENT_VOICE,
               NV1BA0_PIO_SET_ANTECEDENT_VOICE_LIST_2D_TOP << 16 | 0xFFFF);
        method(NV1BA0_PIO_VOICE_ON, s->handles[i]);
    }
    s->listed = 1;
    --editing;
}

static void stop(Sound *s)
{
    ++editing;
    s->stopping = 1;
    for (int i = 0; i < s->count; i++)
        method(NV1BA0_PIO_VOICE_OFF, s->handles[i]);
    --editing;
    s->stopped = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
}

/* The driver's wait: the system time, over and over, for up to 500 ms. */
static void finish(Sound *s)
{
    while (s->stopping) {
        const int64_t now = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
        xbox_InterruptPoint();
        if (s->stopping && now - s->stopped > LIMIT_US) {
            ++limits;
            unlist(s);
            s->stopping = 0;
        }
    }
    const int64_t took = qemu_clock_get_us(QEMU_CLOCK_REALTIME) - s->stopped;
    if (took > longest)
        longest = took;
}

/* What the interrupt worker does between deferred routines. */
static void worker_look(void)
{
    for (int i = 0; i < APU_INTERRUPT_ROUNDS && xbox_ApuIrqPending(); i++)
        if (kernel_apu_deliver(0) < 0)
            break;
}

/* Until the line is up, without giving it a chance to be served. It may be up
 * for a report that the next register write replaces: the APU finds the voice
 * again once the front end runs, so a test must not count on one interrupt. */
static int line_up(void)
{
    for (int i = 0; i < 1000 && !xbox_ApuIrqPending(); i++)
        Sleep(1);
    return xbox_ApuIrqPending();
}

int main(void)
{
    memory = calloc(1, MEMORY);
    apu = calloc(1, sizeof *apu);
    if (!memory || !apu)
        return 2;
    g_esp = STACK;
    g_state = apu;
    g_apu_ram_ptr = apu->ram_ptr = memory;
    apu->pause_requested = true;
    qemu_mutex_init(&apu->lock);
    qemu_mutex_lock(&apu->lock);
    qemu_cond_init(&apu->cond);
    qemu_cond_init(&apu->idle_cond);
    mcpx_apu_vp_init(apu);
    mcpx_apu_dsp_init(apu);
    mixer_init();
    qemu_thread_create(&apu->apu_thread, "apu", mcpx_apu_frame_thread, apu, QEMU_THREAD_JOINABLE);
    mcpx_apu_wait_for_idle(apu);
    qemu_mutex_unlock(&apu->lock);

    set(NV_PAPU_VPVADDR, VOICE_ARRAY);
    set(NV_PAPU_FENADDR, NOTIFIERS);
    set(NV_PAPU_TVL2D, 0xFFFF);
    set(NV_PAPU_TVL3D, 0xFFFF);
    set(NV_PAPU_TVLMP, 0xFFFF);
    set(NV_PAPU_FETFORCE1, NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE);
    set(NV_PAPU_IEN, NV_PAPU_ISTS_GINTSTS | NV_PAPU_ISTS_FETINTSTS);
    set(NV_PAPU_FECTL, NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING);
    set(NV_PAPU_SECTL, 0x8);
    for (int i = 0; i < MAX_SOUNDS; i++) {
        sounds[i].count = i == 3 ? 2 : 1;
        sounds[i].handles[0] = (uint16_t)(0x40 + i * 2);
        sounds[i].handles[1] = (uint16_t)(0x41 + i * 2);
    }

    /* 1. A deferred routine on the worker stops a voice and waits for it. The
     *    worker is the only thread that looks at the line, and it is here. */
    level = 2;
    on_worker = 1;
    start(&sounds[0]);
    stop(&sounds[0]);
    finish(&sounds[0]);
    CHECK(limits == 0 && answers == 1 && answered[0] == sounds[0].handles[0]);

    /* 2. Voice reuse right after the stop, many times over. Every stop is
     *    answered once, and no answer belongs to the voice started since. */
    for (int i = 0; i < 40 && !limits; i++) {
        start(&sounds[0]);
        CHECK(sounds[0].listed && !sounds[0].stopping);
        stop(&sounds[0]);
        finish(&sounds[0]);
    }
    CHECK(limits == 0 && answers == 41);

    /* 3. Several voices stopped together, one of them made of two. The APU
     *    has one place for a report; none may be lost. */
    answers = 0;
    for (int i = 0; i < 6; i++)
        start(&sounds[i]);
    for (int i = 0; i < 6; i++)
        stop(&sounds[i]);
    for (int i = 0; i < 6 && !limits; i++)
        finish(&sounds[i]);
    CHECK(limits == 0 && answers == 6);
    for (int i = 0; i < 6; i++) {
        int seen = 0;
        for (int k = 0; k < answers; k++)
            seen += answered[k] == sounds[i].handles[sounds[i].count - 1];
        CHECK(seen == 1 && !sounds[i].listed);
    }
    CHECK(reg(NV_PAPU_TVL2D) == 0xFFFF);

    /* 4. A voice that ended by itself before it is stopped is reported too. */
    answers = 0;
    masked = 1;
    start(&sounds[6]);
    *voice(sounds[6].handles[0], NV_PAVS_VOICE_PAR_STATE) &= ~NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE;
    CHECK(line_up());
    stop(&sounds[6]);
    masked = 0;
    finish(&sounds[6]);
    CHECK(limits == 0 && answers == 1);

    /* 5. Nothing is delivered with interrupts disabled, at the device's level
     *    or below DISPATCH_LEVEL, where the worker takes it. The line stays
     *    up and the interrupt comes as soon as it may. */
    worker_look();
    answers = 0;
    masked = 1;
    start(&sounds[0]);
    stop(&sounds[0]);
    CHECK(line_up());
    int before = calls;
    xbox_InterruptPoint();
    masked = 0;
    level = 16;
    xbox_InterruptPoint();
    level = 26;
    xbox_InterruptPoint();
    level = 0;
    on_worker = 0;
    xbox_InterruptPoint();
    CHECK(calls == before && xbox_ApuIrqPending() && sounds[0].stopping);
    level = 2;
    g_eax = 1; g_ecx = 2; g_edx = 3; g_ebx = 4; g_esi = 5; g_edi = 6; g_ebp = 7; g_seh_ebp = 8;
    g_xbox_kernel_caller = 9;
    xbox_InterruptPoint();
    CHECK(calls > before);
    CHECK(g_eax == 1 && g_ecx == 2 && g_edx == 3 && g_ebx == 4 && g_esi == 5 && g_edi == 6 &&
          g_ebp == 7 && g_seh_ebp == 8 && g_esp == STACK && g_xbox_kernel_caller == 9);
    finish(&sounds[0]);
    CHECK(limits == 0 && answers == 1);

    /* 6. The ordinary way is as before: the worker finds the line up. */
    answers = 0;
    level = 0;
    start(&sounds[1]);
    stop(&sounds[1]);
    CHECK(line_up());
    level = 2;
    for (int i = 0; i < 100 && sounds[1].stopping; i++) {
        worker_look();
        Sleep(1);
    }
    CHECK(answers == 1 && !sounds[1].stopping);

    CHECK(calls_off_level == 0 && level == 2);
    CHECK(longest < 200000);
    printf("apu interrupt: %d failures, %d of the title's 500 ms limits reached,"
           " longest wait %.1f ms, %d interrupts\n", failures, limits, longest / 1000.0, calls);
    fflush(stdout);
    _Exit(failures != 0);
}

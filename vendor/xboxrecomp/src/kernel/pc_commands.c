/* Host ordering and wakeup for the command stream. djultra64.
 *
 * The mapped cursor is still visible to existing consumers. It is also the
 * release/acquire handoff for the completed command bytes. Do not introduce
 * a second cursor that could go stale at wrap or on a compatibility write.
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
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>
#endif

static _Atomic(PcCommandRead) reader;
static _Atomic int allow_wait, published, sleeping;
static _Atomic uint32_t serial;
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
     * cache flush has no other persistent effect on the PC register page. */
#if defined(__x86_64__) || defined(_M_X64)
    _mm_sfence();
#else
    atomic_thread_fence(memory_order_seq_cst);
#endif
    return read_register(0xfd100410u) | 0x10000u;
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

void pc_commands_publish(volatile uint32_t *word, uint32_t address, uint32_t value)
{
    if (address != 0xfd800040u || !atomic_load_explicit(&reader, memory_order_acquire)) {
        *word = value;  /* dummy channel, unrecognised device or diagnostic fallback */
        return;
    }
#if defined(_MSC_VER) && !defined(__clang__)
    InterlockedExchange((volatile LONG *)word, (LONG)value);
#else
    __atomic_store_n(word, value, __ATOMIC_RELEASE);
#endif
    if (!atomic_load_explicit(&published, memory_order_relaxed))
        atomic_store(&published, 1);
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
    /* Other host services still require a periodic tick. If a producer is
     * racing into this window, either serial changes first or it wakes us. */
    if (!atomic_load(&published) || !atomic_load(&allow_wait)) return 0;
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
    return okay;
}

void pc_commands_stop(void)
{
    atomic_store(&allow_wait, 0);
    atomic_store(&reader, NULL);
    atomic_store(&published, 0);
    pc_commands_notify();
}

/* Frame identity. The registration is final. Producer tags and their joins
 * are not collected yet, so every mark is refused and all counts are zero. */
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

const PcFrameCallbacks *pc_frame_callbacks(void)
{
    static const PcFrameCallbacks none = {.version = PC_FRAME_TAG_VERSION};
    return atomic_load_explicit(&tag_state, memory_order_acquire) == TAG_READY ?
           &tag_callbacks : &none;
}

void pc_frame_tag_init(PcFrameTag *tag)
{
    *tag = (PcFrameTag){.version = PC_FRAME_TAG_VERSION};
    if (atomic_load_explicit(&tag_state, memory_order_acquire) != TAG_READY ||
        !tag_worker.generation || !tag_worker.image) return;
    tag->generation = tag_worker.generation;
    tag->image = tag_worker.image;
    tag->leg = tag_worker.leg;
    tag->valid = PC_TAG_HAS_WORKER;
}

int pc_frame_tag_mark(uint32_t at, const PcFrameTag *tag)
{
    (void)at;
    (void)tag;
    return 0;
}

void pc_frame_tag_wrap(uint32_t at, uint32_t reset)
{
    (void)at;
    (void)reset;
}

void pc_frame_tag_counts(PcFrameTagCounts *out)
{
    *out = (PcFrameTagCounts){0};
}

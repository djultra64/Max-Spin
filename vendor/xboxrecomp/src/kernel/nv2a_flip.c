/* NV_PGRAPH_SURFACE is shared by the command executor and the guest ISR.
 * Keep one atomic register; a guest INCREMENT_READ_3D acknowledges scanout.
 * Own integration: djultra64. No emulator implementation is copied here. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "kernel.h"
#include "nv2a_flip.h"
#include <stdatomic.h>
#if defined(__linux__)
#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "platform/win32_compat.h"
#endif
static volatile LONG surface, enabled;

/* The match queue belongs to the renderer and display thread. Device
 * register reads or writes cannot acknowledge a queued PC frame. */
static _Atomic uint32_t private_frames, frame_read, frame_write, frame_count;
void pc_flip_private(void)
{
    atomic_store_explicit(&private_frames,1,memory_order_release);
}
uint32_t pc_flip_index(int writing)
{
    if (atomic_load(&private_frames))
        return writing ? atomic_load(&frame_write) : atomic_load(&frame_read);
    return (nv2a_flip_surface()>>(writing?20:24))&7u;
}
/* Wait for a change, including disable/reset. A monotonically increasing
 * sequence also covers an update between testing the predicate and sleeping.
 * Only the executor waits. A spurious or timed wake rechecks the predicate. */
static _Atomic uint32_t frame_sequence;
static void signal_change(void)
{
    atomic_fetch_add_explicit(&frame_sequence, 1, memory_order_release);
#ifdef _WIN32
    WakeByAddressSingle((void *)&frame_sequence);
#elif defined(__linux__)
    syscall(SYS_futex, &frame_sequence, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
#endif
}
uint32_t nv2a_flip_surface(void) {
    return (uint32_t)InterlockedCompareExchange(&surface,0,0);
}
void nv2a_flip_surface_write(uint32_t value) {
    InterlockedExchange(&surface,(LONG)value);
    signal_change();
}
void nv2a_flip_enable(int on) {
    if(on) nv2a_flip_surface_write(0);
    InterlockedExchange(&enabled,on!=0);
    signal_change();
}
int nv2a_flip_enabled(void) {
    return InterlockedCompareExchange(&enabled,0,0)!=0;
}
static void set_field(unsigned shift,uint32_t value) {
    if (atomic_load(&private_frames)) {
        _Atomic uint32_t *at=shift==24 ? &frame_read : shift==20 ? &frame_write : &frame_count;
        atomic_store(at,value&7u);
        signal_change();
        return;
    }
    uint32_t before,after;
    do {
        before=nv2a_flip_surface();
        after=(before&~(7u<<shift))|((value&7u)<<shift);
    } while((uint32_t)InterlockedCompareExchange(&surface,(LONG)after,(LONG)before)!=before);
    signal_change();
}
void nv2a_flip_set_read(uint32_t v) { set_field(24,v); }
void nv2a_flip_set_write(uint32_t v) { set_field(20,v); }
void nv2a_flip_set_modulo(uint32_t v) { set_field(28,v); }
static void advance(unsigned shift) {
    if (atomic_load(&private_frames)) {
        _Atomic uint32_t *at=shift==24 ? &frame_read : &frame_write;
        uint32_t current=atomic_load(at), count=atomic_load(&frame_count);
        while (!atomic_compare_exchange_weak(at,&current,(current+1u)%(count?count:8u))) {}
        signal_change();
        return;
    }
    uint32_t before,after,value,modulo;
    do {
        before=nv2a_flip_surface();
        modulo=(before>>28)&7u;
        value=((before>>shift)&7u)+1u;
        if(modulo) value%=modulo;
        after=(before&~(7u<<shift))|((value&7u)<<shift);
    } while((uint32_t)InterlockedCompareExchange(&surface,(LONG)after,(LONG)before)!=before);
    signal_change();
}
void nv2a_flip_increment_read(void) { advance(24); }
void nv2a_flip_increment_write(void) { advance(20); }
int nv2a_flip_stalled(void) {
    if (atomic_load(&private_frames))
        return nv2a_flip_enabled() && atomic_load(&frame_count) &&
               atomic_load(&frame_read)==atomic_load(&frame_write);
    uint32_t s=nv2a_flip_surface();
    return nv2a_flip_enabled() && ((s>>28)&7u) && (((s>>24)&7u)==((s>>20)&7u));
}
void nv2a_flip_rest(uint64_t ns) {
#ifdef _WIN32
    if (ns < 2000000) SwitchToThread();     /* as above */
    else Sleep((DWORD)(ns / 1000000) - 1);
#elif defined(__linux__)
    nanosleep(&(struct timespec){ .tv_nsec = ns < 8000000 ? (long)ns : 8000000 }, NULL);
#else
    (void)ns;
    Sleep(1);
#endif
}
void nv2a_flip_wait(void) {
    for (;;) {
        uint32_t seen = atomic_load_explicit(&frame_sequence, memory_order_acquire);
        if (!nv2a_flip_stalled()) return;
#if defined(MAXSPIN_GUEST_TURN_WINDOWS_H) || defined(__linux__)
        /* Match the scheduler boundary of the former wrapped Sleep call. */
        int left = guest_turn_leave();
#endif
#ifdef _WIN32
        if (!WaitOnAddress((volatile void *)&frame_sequence, &seen, sizeof seen, 8)
            && GetLastError() != ERROR_TIMEOUT)
            Sleep(1);
#elif defined(__linux__)
        const struct timespec bound = {0, 8000000};
        syscall(SYS_futex, &frame_sequence, FUTEX_WAIT_PRIVATE, seen, &bound, NULL, 0);
#else
        (void)seen;
        Sleep(1);
#endif
#if defined(MAXSPIN_GUEST_TURN_WINDOWS_H) || defined(__linux__)
        guest_turn_return(left);
#endif
    }
}

int nv2a_flip_wait_until(uint64_t deadline_ns) {
    for (;;) {
        uint32_t seen = atomic_load_explicit(&frame_sequence, memory_order_acquire);
        if (!nv2a_flip_stalled()) return 0;
        LARGE_INTEGER count, hz;
        QueryPerformanceCounter(&count);
        QueryPerformanceFrequency(&hz);
        const uint64_t now = (uint64_t)count.QuadPart / (uint64_t)hz.QuadPart * UINT64_C(1000000000) +
            (uint64_t)count.QuadPart % (uint64_t)hz.QuadPart * UINT64_C(1000000000) / (uint64_t)hz.QuadPart;
        if (now >= deadline_ns) return 1;
        uint64_t left = deadline_ns - now;
        if (left > 8000000) left = 8000000;
#ifdef _WIN32
        /* A timed wait ends at a tick of the system's timer, which the host
         * sets to 1 ms, and so up to a tick late. Give up the processor for
         * the last 2 ms instead of sleeping. */
        if (left < 2000000) SwitchToThread();
        else WaitOnAddress((volatile void *)&frame_sequence, &seen, sizeof seen, (DWORD)(left / 1000000) - 1);
#elif defined(__linux__)
        const struct timespec bound = {0, (long)left};
        syscall(SYS_futex, &frame_sequence, FUTEX_WAIT_PRIVATE, seen, &bound, NULL, 0);
#else
        (void)seen;
        Sleep(1);
#endif
    }
}

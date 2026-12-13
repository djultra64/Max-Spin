/* Win32 waits for the timer service thread. Own work: djultra64. */
#ifndef MAXSPIN_PC_DEADLINE_WAIT_H
#define MAXSPIN_PC_DEADLINE_WAIT_H
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "timer_wait_budget.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/* Single timer-service thread, with a wake event for earlier audio/IO work.
 * The QPC target is absolute. A relative timer only covers the remaining
 * slice (at most 1 ms), so earlier wakes never move the next frame. */
typedef struct PcDeadlineWait {
    HANDLE timer;
    LARGE_INTEGER frequency;
    LONGLONG guard;
    int initialized;
} PcDeadlineWait;

static inline DWORD pc_deadline_wait(PcDeadlineWait *state, HANDLE event, LONGLONG deadline)
{
    if (!state->initialized) {
        state->initialized = 1;
        const char *enabled = getenv("RECOMP_TIMER_DEADLINE_WAIT");
        if (enabled && !strcmp(enabled,"1") &&
            QueryPerformanceFrequency(&state->frequency) && state->frequency.QuadPart > 0)
            state->timer = CreateWaitableTimerExW(NULL, NULL,
                CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
        /* A high-resolution timer still woke up to half a millisecond late
         * on Windows. Reserve at most that much for the final wake per
         * 60 Hz deadline. Never spin for general service or high-rate probes. */
        const char *tail = getenv("RECOMP_WIN32_TIMER_TAIL");
        const char *hz = getenv("RECOMP_VBLANK_HZ");
        if (state->timer && (!tail || strcmp(tail,"0")) && (!hz || atof(hz)<=60.0))
            state->guard = state->frequency.QuadPart / 2000;
    }
    LARGE_INTEGER now, due;
    if (!state->timer || deadline <= 0 || !QueryPerformanceCounter(&now) || now.QuadPart < 0)
        return WaitForSingleObject(event, 1);
    if (deadline <= now.QuadPart) return WaitForSingleObject(event, 0);
    if (deadline - now.QuadPart <= state->guard) {
        /* Audio, I/O and timer requests may interrupt this tail too. On an
         * event, return to the service loop immediately. Never advance QPC. */
        do {
            DWORD result = WaitForSingleObject(event, 0);
            if (result != WAIT_TIMEOUT) return result;
            for (int i = 0; i < 16; ++i) YieldProcessor();
        } while (QueryPerformanceCounter(&now) && now.QuadPart < deadline);
        return WAIT_TIMEOUT;
    }
    /* Subtract before clipping the service interval to 1 ms. A more
     * distant deadline must not shorten each service wake. */
    uint64_t budget = topspin_timer_wait_budget((uint64_t)now.QuadPart,
        (uint64_t)(deadline - state->guard), (uint64_t)state->frequency.QuadPart);
    due.QuadPart = -(LONGLONG)((budget + 99) / 100); /* relative 100 ns units */
    if (!SetWaitableTimer(state->timer, &due, 0, NULL, NULL, FALSE))
        return WaitForSingleObject(event, 1);
    HANDLE both[] = { event, state->timer };
    DWORD result = WaitForMultipleObjects(2, both, FALSE, 4);
    if (result == WAIT_FAILED) return WaitForSingleObject(event, 1);
    return result == WAIT_OBJECT_0 + 1 ? WAIT_TIMEOUT : result;
}

static DWORD kernel_timer_wait(HANDLE event)
{
    static PcDeadlineWait wait;
    return pc_deadline_wait(&wait, event, g_vblank_wait_deadline);
}
#endif

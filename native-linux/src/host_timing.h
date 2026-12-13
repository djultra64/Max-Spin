/* Host wait granularity for the pacing threads. Own work: djultra64.
 *
 * The timer service and event loop rely on 1 ms waits. Windows 11 can ignore
 * the process timer request when the window is hidden or minimized, delaying
 * those waits by a 15.6 ms tick. Opt out and request 1 ms here. Both calls are
 * resolved at run time, so linking does not change. Windows 10 rejects the
 * opt-out and does not need it. Linux waits use nanosecond clocks. */
#ifndef TOPSPIN_HOST_TIMING_H
#define TOPSPIN_HOST_TIMING_H
#ifdef _WIN32
#include <windows.h>
/* Returns nonzero when the 1 ms period was granted. Call before pacing threads
 * start; the request ends with the process. */
static inline int topspin_configure_host_timing(void){
    typedef BOOL (WINAPI *InformationFn)(HANDLE,int,void*,DWORD);
    typedef UINT (WINAPI *PeriodFn)(UINT);
    HMODULE kernel=GetModuleHandleA("kernel32.dll"),winmm=LoadLibraryA("winmm.dll");
    InformationFn information=kernel?(InformationFn)(void*)GetProcAddress(kernel,"SetProcessInformation"):NULL;
    PeriodFn begin=winmm?(PeriodFn)(void*)GetProcAddress(winmm,"timeBeginPeriod"):NULL;
    /* PROCESS_POWER_THROTTLING_STATE version 1. Control the ignore-timer-
     * resolution bit and leave it off. ProcessPowerThrottling is class 4. */
    struct {ULONG version,control,state;} throttling={1,0x4,0};
    if(information)(void)information(GetCurrentProcess(),4,&throttling,sizeof throttling);
    return begin&&begin(1)==0;
}
#else
static inline int topspin_configure_host_timing(void){return 1;}
#endif
#endif

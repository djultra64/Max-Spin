/* The pacing threads sleep in1 ms waits. A process whose window is minimized
 * must still get them. Measures only its own test window; no game process.
 * Own work: djultra64. */
#include <stdio.h>
#include <stdlib.h>
#include "host_timing.h"

#ifndef _WIN32
int main(void){
    if(!topspin_configure_host_timing())return 1;
    puts("SKIP host timer resolution: Windows only; Linux waits use nanosecond clocks");
    return 0;
}
#else
#include <windows.h>
static int by_value(const void *a,const void *b){
    double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y;
}
/* Median microseconds of101 one-millisecond waits, as the timer thread
 * (event) and the flip wait (Sleep) issue them. */
static double median_wait(HANDLE event){
    LARGE_INTEGER frequency,from,to;double sample[101];
    QueryPerformanceFrequency(&frequency);
    for(unsigned i=0;i<101;i++){
        QueryPerformanceCounter(&from);
        if(event)WaitForSingleObject(event,1);else Sleep(1);
        QueryPerformanceCounter(&to);
        sample[i]=(double)(to.QuadPart-from.QuadPart)*1e6/(double)frequency.QuadPart;
    }
    qsort(sample,101,sizeof *sample,by_value);
    return sample[50];
}
int main(void){
    HWND window=CreateWindowExA(0,"STATIC","Max Spin timer test",WS_OVERLAPPEDWINDOW,
        0,0,240,80,NULL,NULL,GetModuleHandleA(NULL),NULL);
    HANDLE event=CreateEventA(NULL,FALSE,FALSE,NULL);
    if(!window||!event){fputs("FAIL cannot create the test window\n",stderr);return 1;}
    ShowWindow(window,SW_SHOWMINNOACTIVE);
    for(unsigned i=0;i<20;i++){
        MSG message;
        while(PeekMessageA(&message,NULL,0,0,PM_REMOVE))DispatchMessageA(&message);
        Sleep(10);
    }
    double before=median_wait(event);
    int granted=topspin_configure_host_timing();
    double waited=median_wait(event),slept=median_wait(NULL);
    printf("minimized window, median of1 ms waits: before %.0f us; after WaitForSingleObject %.0f us, Sleep %.0f us\n",
        before,waited,slept);
    DestroyWindow(window);CloseHandle(event);
    if(!granted||waited>3000||slept>3000){
        fputs("FAIL minimized process does not keep its1 ms waits\n",stderr);return 1;
    }
    puts("PASS minimized window keeps1 ms pacing waits");
    return 0;
}
#endif

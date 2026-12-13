/* Exercise real Win32 deadline and service event paths, no title. djultra64. */
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static LONGLONG g_vblank_wait_deadline;
#include "pc_deadline_wait.h"

static LONGLONG stamp(void)
{
    LARGE_INTEGER t;
    assert(QueryPerformanceCounter(&t));
    return t.QuadPart;
}
static int compare(const void *a, const void *b)
{
    const LONGLONG x=*(const LONGLONG*)a,y=*(const LONGLONG*)b;
    return (x>y)-(x<y);
}
int main(void)
{
    LARGE_INTEGER f;
    assert(QueryPerformanceFrequency(&f));
    HANDLE event=CreateEventW(NULL,FALSE,FALSE,NULL);
    assert(event);
    PcDeadlineWait fallback={0};
    assert(!_putenv_s("RECOMP_TIMER_DEADLINE_WAIT","0"));
    assert(SetEvent(event));
    assert(pc_deadline_wait(&fallback,event,stamp()+f.QuadPart)==WAIT_OBJECT_0);
    assert(!fallback.timer);
    assert(!_putenv_s("RECOMP_TIMER_DEADLINE_WAIT","1"));
    assert(!_putenv_s("RECOMP_VBLANK_HZ",""));
    assert(!_putenv_s("RECOMP_WIN32_TIMER_TAIL","0"));
    PcDeadlineWait timer_only={0};
    assert(SetEvent(event));
    assert(pc_deadline_wait(&timer_only,event,stamp()+f.QuadPart)==WAIT_OBJECT_0);
    assert(!timer_only.guard);
    if(timer_only.timer) CloseHandle(timer_only.timer);
    assert(!_putenv_s("RECOMP_WIN32_TIMER_TAIL",""));
    assert(!_putenv_s("RECOMP_VBLANK_HZ","1000"));
    PcDeadlineWait high_rate={0};
    assert(SetEvent(event));
    assert(pc_deadline_wait(&high_rate,event,stamp()+f.QuadPart)==WAIT_OBJECT_0);
    assert(!high_rate.guard);
    if(high_rate.timer) CloseHandle(high_rate.timer);
    assert(!_putenv_s("RECOMP_VBLANK_HZ",""));
    PcDeadlineWait state={0};
    assert(SetEvent(event));
    assert(pc_deadline_wait(&state,event,stamp()+f.QuadPart)==WAIT_OBJECT_0);
    assert(WaitForSingleObject(event,0)==WAIT_TIMEOUT);
    assert(pc_deadline_wait(&state,event,stamp()-1)==WAIT_TIMEOUT);
    if (state.timer) {
        assert(state.guard>0 && state.guard<=f.QuadPart/2000);
        /* The final fraction still accepts and consumes a service event. */
        assert(SetEvent(event));
        assert(pc_deadline_wait(&state,event,stamp()+state.guard)==WAIT_OBJECT_0);
        assert(WaitForSingleObject(event,0)==WAIT_TIMEOUT);
        LONGLONG due=stamp()+state.guard/2;
        assert(pc_deadline_wait(&state,event,due)==WAIT_TIMEOUT);
        assert(stamp()>=due);
    }
    assert(topspin_timer_wait_budget(11,10,10000000)==0);
    assert(topspin_timer_wait_budget(0,1,10000000)==100);
    assert(topspin_timer_wait_budget(1,UINT64_MAX,10000000)==1000000);
    enum {runs=160};
    LONGLONG late[runs];
    for(int i=0;i<runs;i++) {
        g_vblank_wait_deadline=stamp()+f.QuadPart/2000;
        do {
            assert(kernel_timer_wait(event)==WAIT_TIMEOUT);
        } while(stamp()<g_vblank_wait_deadline);
        late[i]=(stamp()-g_vblank_wait_deadline)*1000000/f.QuadPart;
    }
    qsort(late,runs,sizeof(*late),compare);
    printf("PASS Win32 deadline, interrupt and fallback (high resolution %s). "
           "Deadline delay in us p50=%lld p95=%lld\n",
           state.timer?"on":"unavailable",late[runs/2],late[runs*95/100]);
    if (state.timer) CloseHandle(state.timer);
    CloseHandle(event);
    return 0;
}

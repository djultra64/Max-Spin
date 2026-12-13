/* Native clock, IRQ routing and manual reset event under a waiting thread.
 * Only memory, register storage and unrelated devices are stand-ins. djultra64. */
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/xbox_winnt.h"
#include "platform/win32_compat.h"
#endif
#include "pc_frame_queue.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>

enum { CPU = 0x10000, DEVICE = 0x20000, Q = DEVICE+0x1c18, EVENT = Q+0x194 };
static uint32_t ram[0x110000/4], gpu[0x680000/4];
ptrdiff_t g_xbox_mem_offset;
_Thread_local uint32_t g_eax,g_ecx,g_edx,g_esp;
#define BRIDGE_MEM32(va) ram[(va)/4]
#define w32_sched_observer_vblank(...) ((void)0)
static CRITICAL_SECTION g_dpc_lock;
static unsigned g_dpc_head, g_dpc_tail, fallback, flips;
static int level;
static atomic_int initialized, failures;
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"line %d: %s\n",__LINE__,#expr); \
                         atomic_fetch_add(&failures,1); } } while(0)

static HANDLE start, first, complete;
static BOOL observe_frequency(LARGE_INTEGER *frequency)
{
    BOOL ok = QueryPerformanceFrequency(frequency);
    /* Let a second reader arrive between the frequency and origin samples. */
    SetEvent(first);
    WaitForSingleObject(complete, 150);
    return ok;
}
static void observe_init(CRITICAL_SECTION *lock)
{
    /* Delay the initializer after the lock exists. Older versions initialized
     * and zeroed the same table again while the first thread was starting. */
    if (atomic_fetch_add(&initialized,1) == 0) {
        InitializeCriticalSection(lock);
        SetEvent(first);
        WaitForSingleObject(complete, 150);
    }
}
static HANDLE ke_object_resolve(uint32_t va) { (void)va; abort(); }
static uint32_t ke_trace_va(void) { return 0; }
size_t xbox_GetMappedSize(void) { return sizeof ram; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return 0; }
int nv2a_flip_enabled(void) { return 1; }
void nv2a_flip_increment_read(void) { ++flips; }
uint32_t xbox_Nv2aRegRead(uint32_t va) { return gpu[(va-0xfd000000u)/4]; }
void xbox_Nv2aRegWrite(uint32_t va,uint32_t v) { gpu[(va-0xfd000000u)/4] = v; }
static int xbox_Nv2aRegIsHooked(uint32_t va) { (void)va; return 1; }
static void xbox_Nv2aProgressNotify(void) {}
static void kernel_drain_dpcs(void) { g_dpc_head=g_dpc_tail; }
static void dpc_lock(void) { EnterCriticalSection(&g_dpc_lock); }
static uint32_t xbox_GetConnectedInterrupt(uint32_t vector) { CHECK(vector==3); return Q+0x14; }
static int xbox_IrqlEnterInterrupt(int next) { int prior=level; level=next; return prior; }
static void xbox_IrqlLeaveInterrupt(int previous) { level=previous; }
static int kernel_raise_interrupt(uint32_t vector) { CHECK(vector==3); ++fallback; return 1; }

#include "host_clock.h"

static void *read_clock(void *arg)
{
    *(uint64_t *)arg = xbox_ReadTimeStampCounter();
    SetEvent(complete);
    return NULL;
}

static void *first_use(void *arg)
{
    int type;
    CHECK(WaitForSingleObject(start, 2000) == WAIT_OBJECT_0);
    HANDLE event = ke_guest_event(EVENT,&type);
    CHECK(event != NULL && type == 0);
    *(HANDLE *)arg = event;
    SetEvent(complete);
    return NULL;
}

static void *clock_owner(void *arg)
{
    HANDLE ack = *(HANDLE *)arg;
    for (unsigned i=1;i<=24;++i) {
        for (unsigned retry=0;retry<2000;++retry) {
            kernel_vblank_tick();
            if (nv2a_rd(NV2A_PCRTC_INTR_0)) break;
            Sleep(1);
        }
        CHECK(kernel_nv2a_deliver());
        CHECK(!level && !g_gpu_servicing && !fallback);
        CHECK(!nv2a_rd(NV2A_PCRTC_INTR_0) && !nv2a_rd(NV2A_PMC_INTR_0));
        if (WaitForSingleObject(ack,2000) != WAIT_OBJECT_0) {
            CHECK(0 && "waiter did not acknowledge");
            break;
        }
    }
    return NULL;
}

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)ram;
    InitializeCriticalSection(&g_dpc_lock);
    BRIDGE_MEM32(EVENT) = 0x00040000;
    start = CreateEventA(NULL,1,0,NULL);
    first = CreateEventA(NULL,1,0,NULL);
    complete = CreateEventA(NULL,1,0,NULL);
    pthread_t a,b;
    HANDLE h1 = NULL, h2 = NULL;
    CHECK(!pthread_create(&a,NULL,first_use,&h1));
    SetEvent(start);
    CHECK(WaitForSingleObject(first,2000) == WAIT_OBJECT_0);
    CHECK(!pthread_create(&b,NULL,first_use,&h2));
    pthread_join(a,NULL);
    pthread_join(b,NULL);
    CHECK(atomic_load(&initialized) == 1);
    CHECK(h1 && h1 == h2);
    ResetEvent(first);
    ResetEvent(complete);
    uint64_t reading_a = 0, reading_b = 0;
    CHECK(!pthread_create(&a,NULL,read_clock,&reading_a));
    CHECK(WaitForSingleObject(first,2000) == WAIT_OBJECT_0);
    CHECK(!pthread_create(&b,NULL,read_clock,&reading_b));
    pthread_join(a,NULL);
    pthread_join(b,NULL);
    uint64_t after = xbox_ReadTimeStampCounter();
    CHECK(reading_a <= after && reading_b <= after);
    CloseHandle(first);
    CloseHandle(start);
    CloseHandle(complete);
    if (atomic_load(&failures)) return 1;

    BRIDGE_MEM32(CPU) = DEVICE;
    BRIDGE_MEM32(Q) = 0xfd000000;
    BRIDGE_MEM32(Q+0x14) = TOPSPIN_DISPLAY_HANDLER-0x120;
    BRIDGE_MEM32(Q+0x18) = Q;
    BRIDGE_MEM32(Q+0x84) = 0x13;
    BRIDGE_MEM32(Q+0x90) = TOPSPIN_DISPLAY_HANDLER+0x890;
    BRIDGE_MEM32(Q+0x94) = Q;
    BRIDGE_MEM32(Q+0xa0) = BRIDGE_MEM32(Q+0xb4) = 1;
    BRIDGE_MEM32(Q+0x174) = BRIDGE_MEM32(Q+0x178) = 1;
    BRIDGE_MEM32(Q+0x17c) = 0x400000;
    nv2a_wr(NV2A_PCRTC_INTR_EN_0,1);
    nv2a_wr(NV2A_PMC_INTR_EN_0,1);
    CHECK(topspin_frame_queue_init(1));
    CHECK(topspin_display_init(CPU));
    HANDLE ack = CreateEventA(NULL,0,0,NULL);
    CHECK(!pthread_create(&a,NULL,clock_owner,&ack));
    for (unsigned i=1;i<=24;++i) {
        int type;
        HANDLE h = ke_guest_event_prepare(EVENT,&type);
        if (WaitForSingleObject(h,2000) != WAIT_OBJECT_0) {
            CHECK(0 && "display signal timed out");
            break;
        }
        CHECK(BRIDGE_MEM32(EVENT+4)==1 && BRIDGE_MEM32(Q+0x1c0)==i);
        CHECK(BRIDGE_MEM32(TOPSPIN_DISPLAY_ADDRESS)==0x400000 && flips==1);
        CHECK(WaitForSingleObject(h,0)==WAIT_OBJECT_0);
        BRIDGE_MEM32(EVENT+4)=0;
        ResetEvent(h);
        SetEvent(ack);
    }
    pthread_join(a,NULL);
    CHECK(!fallback && BRIDGE_MEM32(Q+0x1d4));
    /* An immediate request, then one that must wait for the next tick.
     * Use the real executor/clock hand-off and verify no error was latched. */
    BRIDGE_MEM32(Q+0x1cc) = BRIDGE_MEM32(Q+0x1bc);
    nv2a_wr(NV2A_PGRAPH_INTR_EN,NV2A_PGRAPH_INTR_ERROR);
    nv2a_wr(0x00400720u,1);
    nv2a_wr(NV2A_PGRAPH_TRAPPED_DATA,0xfeed);
    kernel_nv2a_software_method(0,0x100,0x10180121);
    CHECK(kernel_nv2a_swm_busy() && kernel_pgraph_present());
    CHECK(!kernel_nv2a_swm_busy() && !nv2a_rd(NV2A_PGRAPH_INTR));
    CHECK(flips == 2 && BRIDGE_MEM32(TOPSPIN_DISPLAY_ADDRESS) == 0x80c000);
    kernel_nv2a_software_method(0,0x100,0x20180121);
    CHECK(kernel_nv2a_swm_busy() && kernel_pgraph_present());
    CHECK(!kernel_nv2a_swm_busy() && !nv2a_rd(NV2A_PGRAPH_INTR) && flips == 2);
    CHECK(nv2a_rd(NV2A_PGRAPH_TRAPPED_DATA) == 0xfeed);
    nv2a_wr(NV2A_PCRTC_INTR_0,1);
    CHECK(kernel_nv2a_deliver() && !fallback && flips == 3);
    CHECK(BRIDGE_MEM32(TOPSPIN_DISPLAY_ADDRESS) == 0x100c000);
    /* A swap callback needs its elapsed time arguments on the original path. */
    BRIDGE_MEM32(Q+0x18c) = 0x40000;
    kernel_nv2a_software_method(0,0x100,0x10180121);
    CHECK(kernel_pgraph_present() && kernel_nv2a_swm_busy());
    CHECK(nv2a_rd(NV2A_PGRAPH_TRAPPED_DATA) == 0x10180121);
    CHECK(nv2a_rd(NV2A_PGRAPH_INTR) == NV2A_PGRAPH_INTR_ERROR && flips == 3);
    nv2a_wr(NV2A_PGRAPH_INTR,0);
    BRIDGE_MEM32(Q+0x18c) = 0;
    /* A pending timer alarm retains the full path. */
    nv2a_wr(NV2A_PTIMER_INTR_EN_0,1);
    nv2a_wr(NV2A_PTIMER_INTR_0,1);
    nv2a_wr(NV2A_PCRTC_INTR_0,1);
    CHECK(kernel_nv2a_deliver() && fallback==1);
    CHECK(BRIDGE_MEM32(Q+0x1c0)==25);
    CloseHandle(h1);
    CloseHandle(ack);
    if (atomic_load(&failures)) return 1;
    puts("PASS 24 direct wakes and mixed-source fallback");
    return 0;
}

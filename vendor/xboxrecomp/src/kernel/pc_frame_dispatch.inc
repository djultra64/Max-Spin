/* Runs on the timer owner, with the request still held by the executor.
 * A simultaneous timer, deferred callback or non-display notification must
 * keep the normal combined ordering. Own work by djultra64. */
static int pc_submit_queued_frame(uint32_t data)
{
    PcFrameService submit = atomic_load_explicit(&pc_frame_service, memory_order_acquire);
    if (!submit || !xbox_DispatchLockTry()) return 0;

    dpc_lock();
    const int idle = g_dpc_head == g_dpc_tail;
    LeaveCriticalSection(&g_dpc_lock);
    const uint32_t object = xbox_GetConnectedInterrupt(NV2A_VECTOR);
    int handled = 0;
    if (idle && object && nv2a_rd(NV2A_PMC_INTR_EN_0) == 1 &&
        (nv2a_rd(NV2A_PGRAPH_INTR_EN) & NV2A_PGRAPH_INTR_ERROR) &&
        nv2a_rd(0x00400720u) == 1 && !nv2a_intr_summary()) {
        const int previous = xbox_IrqlEnterInterrupt(2);
        handled = submit(object, BRIDGE_MEM32(object), BRIDGE_MEM32(object+4), data);
        xbox_IrqlLeaveInterrupt(previous);
    }
    xbox_DispatchLockLeave();
    if (handled) {
        static unsigned count;
        if (++count == 1 || count % 3600 == 0)
            fprintf(stderr,"  [DISPLAY] PC frame requests delivered %u directly\n",count);
    }
    return handled;
}

/* Single render owner -> timer owner. The frame slot remains occupied
 * through consumption. Neither a late pulse nor a concurrent timer may
 * make the renderer reuse it early. Own work: djultra64. */
static _Atomic uint64_t display_controls,display_frames,display_ticks,display_wakes;
static _Atomic uint64_t display_inactive,display_fallback;

void pc_display_attach(PcDisplayPump pump)
{
    atomic_store_explicit(&display_pump,pump,memory_order_release);
}

int pc_display_post(uint32_t data)
{
    switch (data&31u) {
    case 8: case 9:
        /* Game's depth-compression and debug register updates have no
         * recipient in Vulkan. command_boundary has already ordered them. */
        ++display_controls;
        return 2;
    case 1: case 5: break;
    default: return 0;
    }
    uint32_t empty=0;
    if (!atomic_compare_exchange_strong(&display_pending,&empty,data)) return 0;
    if (g_timer_wake) SetEvent(g_timer_wake);
    return 1;
}

static void pc_display_dispatch(void)
{
    PcDisplayPump pump=atomic_load_explicit(&display_pump,memory_order_acquire);
    uint32_t request=atomic_load_explicit(&display_pending,memory_order_acquire);
    if (!pump || (!request && !display_due) || !xbox_DispatchLockTry()) return;
    dpc_lock();
    const int idle=g_dpc_head==g_dpc_tail;
    LeaveCriticalSection(&g_dpc_lock);
    int handled=0;
    if (idle) {
        pumping=1;
        if (display_due) {
            if (pump(0)) ++display_ticks;
            else ++display_inactive;
            display_due=0;
        }
        if (request) handled=pump(request);
        pumping=0;
    }
    xbox_DispatchLockLeave();
    if (!idle || !request) return;
    if (!handled) {
        /* Retain the original notification for unrecognised callbacks.
         * Publish it before releasing the stalled render owner. */
        ++display_fallback;
        kernel_nv2a_software_method(0,0x100,request);
    } else if ((request&31u)==5) ++display_wakes;
    else ++display_frames;
    atomic_store_explicit(&display_pending,0,memory_order_release);
    xbox_Nv2aProgressNotify();
}

void pc_display_report(void)
{
    if (!atomic_load(&display_pump)) return;
    fprintf(stderr,"[PC-CLOCK] pulses=%llu frames=%llu controls=%llu wakes=%llu"
                   " inactive=%llu declined=%llu compatibility=%llu\n",
            (unsigned long long)atomic_load(&display_ticks),
            (unsigned long long)atomic_load(&display_frames),
            (unsigned long long)atomic_load(&display_controls),
            (unsigned long long)atomic_load(&display_wakes),
            (unsigned long long)atomic_load(&display_inactive),
            (unsigned long long)atomic_load(&display_fallback),
            (unsigned long long)atomic_load(&compatibility_notifications));
}

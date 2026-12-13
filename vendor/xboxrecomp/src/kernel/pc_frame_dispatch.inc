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

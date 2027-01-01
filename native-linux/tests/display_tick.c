/* A single PC display pulse with the rest of the machine idle. djultra64.
 * The optional reference uses the same memory, time, interrupt and event. */
#include "pc_frame_queue.h"
#include "kernel/nv2a_between_late.h"
#include "kernel/pc_frame_tag.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef REFERENCE_ONLY
#include "kernel/pc_display.h"
#include "d3d/pc_vulkan.h"
static PcDisplayService service;
void pc_display_connect(PcDisplayService fn) { service = fn; }
static PcFrameService submit;
void pc_display_connect_frame(PcFrameService fn) { submit = fn; }
static uint64_t coming[PC_DISPLAY_LOOKAHEAD+1], epoch=1, last_tick, ticks=1;
void pc_display_clock(PcDisplayClock *c)
{
    *c=(PcDisplayClock){.epoch=epoch,.ticks=ticks,.last_ns=last_tick};
    memcpy(c->due,coming,sizeof coming);
}
#endif

_Thread_local uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp,g_seh_ebp;
ptrdiff_t g_xbox_mem_offset;
enum { BASE = 0x00400000u, CONTEXT = BASE+0x1c18, OWNER = BASE-8,
       STACK = 0x00780000, RAM = 0x00800000, STATE = 0x860,
       ISR = TOPSPIN_DISPLAY_HANDLER-0x120, DPC = TOPSPIN_DISPLAY_HANDLER+0x890,
       NOW = TOPSPIN_DISPLAY_ADDRESS };
static uint32_t memory[RAM/4], mask, summary, start, status, io, unused;
static uint32_t *const device = memory+CONTEXT/4;
static unsigned testing_private;
static unsigned trials, errors, imports, touches, flips, posts, events, writes;
static int enabled = 1;
#define Q(offset) device[(offset)/4]
#define CHECK(expr) do { if (!(expr) && errors++ < 8) \
    fprintf(stderr, "case %u line %d: %s\n", trials, __LINE__, #expr); } while(0)

size_t xbox_GetMappedSize(void) { return RAM; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return 0; }
int nv2a_flip_enabled(void) { return enabled; }
void nv2a_flip_increment_read(void) { ++flips; }
uint64_t xbox_ReadTimeStampCounter(void) { return 0x1234567800000007ull; }
uint8_t xbox_IoRead8(uint16_t port) { CHECK(port == 0x80c0); return 0; }

void xbox_Nv2aRegWrite(uint32_t reg,uint32_t v)
{
    if (reg == 0xfd000140u) mask = v;
    else { CHECK(reg == 0xfd600800u); start = v; ++writes; }
}

static void signal_event(uint32_t event)
{
    CHECK(event == CONTEXT+0x194);
    CHECK(!mask && !summary && !status);
    CHECK(Q(0x1d8) == 7 && Q(0x1bc) == (trials & 1 ? 0xffffffffu : 0u) + flips);
    ++events;
    Q(0x198) = 1;
}

void pc_display_acknowledge(uint32_t event)
{
    if (testing_private) {
        CHECK(!status && !summary && !mask);
        if (event==CONTEXT+0x1a4) { ++events; return; }
    } else CHECK(status == 1 && summary == (1u<<24));
    status = summary = 0;
    signal_event(event);
}

#ifdef ORIGINAL_DISPLAY
void original_interrupt(void);
void original_deferred(void);
static uint8_t port;
static unsigned advance;
void *fixture_address(uint32_t va)
{
    if (va < RAM) return (uint8_t *)memory + va;
    ++touches;
    switch (va) {
    case 0xfd000140u: return &mask;
    case 0xfd000100u: return &summary;
    case 0xfd600100u:
        /* Writing one acknowledges the sole pending bit. */
        status = summary = 0;
        return &unused;
    case 0xfd6013d4u: return &io;
    case 0xfd600800u: ++writes; return &start;
    case 0xfd40071cu:
        if (!(++advance & 1u)) ++flips;
        return &unused;
    case 0xfd003240u: return &unused;
    case 0xfd6813c8u: case 0xfd6813c9u: return &port;
    default: fprintf(stderr,"unexpected address %08x\n",va); abort();
    }
}
void fixture_import(uint32_t site)
{
    const uint32_t *stack = memory+g_esp/4;
    if (site == ISR+0x103) {
        CHECK(stack[1] == CONTEXT+0x84 && stack[2] == 0 && stack[3] == 0);
        CHECK(mask == 0);
        ++posts;
    } else {
        CHECK(site == TOPSPIN_DISPLAY_HANDLER+0xe0+0xc8);
        CHECK(stack[2] == 1 && stack[3] == 0);
        signal_event(stack[1]);
    }
    ++imports;
    g_eax = 1;
    g_esp += 16;
}
static void original(void)
{
    g_esp = STACK-12;
    memory[g_esp/4+1] = CONTEXT+0x14;
    memory[g_esp/4+2] = CONTEXT;
    advance = 0;
    original_interrupt();
    CHECK(g_esp == STACK && (g_eax&1) && posts == 1);
    Q(0x98) = Q(0x9c) = 0;
    g_esp = STACK-20;
    memory[g_esp/4+1] = CONTEXT+0x84;
    memory[g_esp/4+2] = CONTEXT;
    memory[g_esp/4+3] = memory[g_esp/4+4] = 0;
    original_deferred();
    CHECK(g_esp == STACK && imports == 2 && advance == 2*flips);
}
#endif

static void prepare(unsigned mode,unsigned slots,unsigned serial,unsigned options)
{
    g_esp = STACK;
    memset(device, 0, STATE);
    memory[OWNER/4] = BASE;
    memory[NOW/4] = 0x00500000;
    Q(0) = 0xfd000000u;
    Q(4) = 2560;
    Q(8) = (mode & 3u) << 30;
    Q(0x14) = ISR;
    Q(0x18) = CONTEXT;
    Q(0x84) = 0x13;
    Q(0x90) = DPC;
    Q(0x94) = CONTEXT;
    Q(0x98) = Q(0x9c) = 0xfeed;
    Q(0xa0) = Q(0xb4) = 1;
    Q(0x194) = 0x00040000;
    Q(0x198) = options & 1;
    Q(0x1b4) = (mode & 4 ? 0x01000000 : 0) | (mode & 8 ? 0x00200000 : 0);
    Q(0x1b8) = (options >> 1) & 1;
    Q(0x1bc) = trials & 1 ? 0xffffffffu : 0;
    Q(0x1c0) = serial;
    Q(0x1c4) = serial + ((options >> 2) & 1);
    Q(0x1d0) = (options >> 3) & 1;
    Q(0x1d4) = 0xbaad;
    Q(0x1d8) = options & 16 ? 0xfffffff0u : 0;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned index = (Q(0x1bc)+i)&1, state = (slots >> (i*2)) & 3;
        uint32_t *slot = &Q(0x174) + index*3;
        slot[0] = state ? 0x1212 : 0;
        slot[1] = serial+state;
        slot[2] = 0x00600000+0x20000*index;
        Q(0x7dc+4*index) = options & 32 ? 1 : 0;
        memset(&Q(0x1dc+768*index), (int)(index+11), 768);
    }
    mask = status = 1;
    summary = 1u << 24;
    io = 0x55;
    start = 0x00700000;
    flips = posts = events = imports = touches = writes = 0;
}

typedef struct Result {
    uint32_t state[STATE/4], current, start, writes, flips;
} Result;

static void finish(Result *out,unsigned slots,unsigned serial,unsigned options)
{
    unsigned count = (slots&3) != 1 ? 0 : (((slots>>2)&3) == 1 ? 2 : 1);
    CHECK(Q(0x1c0) == serial+1u && !Q(0xa4));
    CHECK(Q(0x1d4) == (options & 16 ? 23 : 0xbaad));
    CHECK(mask == 1 && status == 0 && summary == 0 && events == 1 && flips == count);
    memcpy(out->state,device,STATE);
    out->current = memory[NOW/4];
    out->start = start;
    out->writes = writes;
    out->flips = flips;
}

#ifndef REFERENCE_ONLY
static void decline(uint32_t object, uint32_t routine, uint32_t ctx)
{
    uint32_t before[STATE/4];
    memcpy(before,device,STATE);
    CHECK(!service(object,routine,ctx));
    if (submit) CHECK(!submit(object,routine,ctx,0x10180121u));
    CHECK(!memcmp(before,device,STATE));
    CHECK(mask == 1 && status == 1 && !writes && !events && !flips);
}
static void reject_unknown(void)
{
    prepare(0,5,0,0);
    decline(CONTEXT+0x18,ISR,CONTEXT);
    decline(CONTEXT+0x14,ISR+1,CONTEXT);
    decline(CONTEXT+0x14,ISR,0xfffffffeu);
    memory[OWNER/4] = 0;
    decline(CONTEXT+0x14,ISR,CONTEXT);
    memory[OWNER/4] = BASE;
    enabled = 0;
    decline(CONTEXT+0x14,ISR,CONTEXT);
    enabled = 1;
    const int fields[] = {0,0x84,0x90,0x94,0xa0,0xa4,0xb4,0x190,0x194,0x820,0x824};
    for (unsigned i=0;i<sizeof fields/sizeof fields[0];++i) {
        Q(fields[i]) ^= 1;
        decline(CONTEXT+0x14,ISR,CONTEXT);
        Q(fields[i]) ^= 1;
    }
    Q(0x84) |= 0x10000;
    decline(CONTEXT+0x14,ISR,CONTEXT);
}
#endif

#include "display_submit.inc"

#ifndef REFERENCE_ONLY
/* The slot of a waiting picture and the tick before it are what the clock says,
 * also when it has been moved or a tick came late. */
static void check_next_flip(void)
{
#ifdef TOPSPIN_PC_COMMANDS
    const uint64_t ms = 1000000;
    int (*const flip)(PcFlipSlot *) = pc_frame_host_callbacks()->next_flip;
    PcFlipSlot slot={0};
    if (!submit) return;
    prepare(0,0,40,0);
    CHECK(service(CONTEXT+0x14,ISR,CONTEXT) && !flip(&slot));
    coming[1] = 1000*ms;
    coming[2] = 1017*ms;
    Q(0x1c8) = Q(0x1c0);
    CHECK(submit(CONTEXT+0x14,ISR,CONTEXT,0x10180000u|2u<<5|1u));
    CHECK(!flip(&slot));              /* following slot is unknown */
    coming[3] = 1034*ms;
    CHECK(flip(&slot) && slot.due == 1017*ms && slot.before == 1000*ms && slot.after == 1034*ms);
    PcFlipSlot wrong=slot;
    ++wrong.serial;
    CHECK(!flip(&wrong));
    coming[2] -= ms;                  /* changed steering request */
    CHECK(flip(&slot) && slot.due == 1016*ms);
    const uint64_t from = pc_frame_clock_ns();
    coming[1] = 1035*ms;              /* missed a beat during the attempt */
    coming[2] = 10496*ms/10;
    status = 1;
    summary = 1u << 24;
    CHECK(service(CONTEXT+0x14,ISR,CONTEXT) && !flips);
    CHECK(flip(&slot) && slot.due == 1035*ms && slot.before >= from && slot.before <= pc_frame_clock_ns());
    CHECK(slot.after == 10496*ms/10 && !slot.released);
    status = 1;
    summary = 1u << 24;
    CHECK(service(CONTEXT+0x14,ISR,CONTEXT) && flips == 1 && !flip(&(PcFlipSlot){0}));
    CHECK(flip(&slot) && slot.released && slot.due >= from && slot.after == coming[1]);
    /* What let an image go is the clock's own, whoever took the request. */
    PcFlipSlot gone={.released=1};
    CHECK(!flip(&gone));
    last_tick = 1018*ms;
    CHECK(flip(&gone) && gone.released && gone.epoch == epoch && gone.due == 1018*ms && gone.after == coming[1]);
    ++epoch;
    CHECK(!flip(&slot));
    memset(coming,0,sizeof coming);
#endif
}

#ifdef TOPSPIN_PC_COMMANDS
/* The full dispatcher can deliver the frame request and a display pulse
 * together, in that order. Only the second call has advanced the serial.
 * Enter at the same two return sites as the verified queue consumer. */
static void complete_at(uint32_t caller)
{
    g_ecx = CONTEXT;
    g_esp = STACK-4;
    memory[g_esp/4] = TOPSPIN_DISPLAY_HANDLER + caller;
    CHECK(topspin_complete_frames(NOW) && g_esp == STACK);
}

static void check_transition_cut(void)
{
    const PcFrameCallbacks *cb=pc_frame_host_callbacks();
    const uint32_t request=0x10180041u;
    for (unsigned i=0;i<11;++i) {
        ++epoch;
        ++ticks;
        prepare(0,0,i==1 ? 0xffffffffu : 50,0);
        Q(0x1cc)=Q(0x1bc);
        CHECK(service(CONTEXT+0x14,ISR,CONTEXT));
        const uint32_t serial=Q(0x1c0);
        Q(0x1c8)=serial-3;
        PcFrameTag tag={.version=PC_FRAME_TAG_VERSION,.present_id=880+i,
            .valid=PC_TAG_HAS_PRESENT|PC_TAG_HAS_UPDATE|PC_TAG_HAS_SEQUENCE|
                PC_TAG_HAS_PHASE|PC_TAG_HAS_VIEW_COUNT|PC_TAG_HAS_INTERVAL,
            .interval=2,.view_count=1,.update=9,.sequence=3,.phase=PC_TAG_PHASE_REACTION,
            .flags=PC_TAG_WHOLE|PC_TAG_DISCONTINUITY};
        if (i==2) tag.flags=PC_TAG_WHOLE;
        if (i==3) tag.flags|=PC_TAG_MIXED;
        if (i==4) tag.phase=PC_TAG_PHASE_LIVE;
        if (i==5) tag.view_count=2;
        if (i==6) ++epoch;
        if (i==7) Q(0x1c8)=serial-2;
        if (i==8) Q(0x1c8)=serial-6;
        if (i==9) tag.valid&=~PC_TAG_HAS_UPDATE;
        cb->stage(&tag,PC_FRAME_STAGE_REQUESTED,request,pc_frame_clock_ns());
        CHECK(submit(CONTEXT+0x14,ISR,CONTEXT,request+(i==10 ? 0x200 : 0)));
        CHECK(flips==(i<2) && Q(0x1c8)==serial+(i>=2) && Q(0x1c4)==Q(0x1c8)+2);
    }
}

static void check_full_queue(void)
{
    const uint64_t period = 16666667;
    const PcFrameCallbacks *cb = pc_frame_host_callbacks();
    const uint32_t request = 0x10180041u;
    const PcFrameTag tag = { .version = PC_FRAME_TAG_VERSION, .present_id = 701, .valid = PC_TAG_HAS_PRESENT };
    PcFlipSlot slot = {0};
    ++epoch;
    ticks = 1;
    prepare(0,0,0xfffffffdu,0);
    last_tick = pc_frame_clock_ns();
    for (unsigned i=1; i<=3; ++i) coming[i] = last_tick + period*i;
    CHECK(service(CONTEXT+0x14,ISR,CONTEXT));
    CHECK(Q(0x1c0) == 0xfffffffeu && !flips);
    cb->stage(&tag,PC_FRAME_STAGE_REQUESTED,request,last_tick);
    Q(0x174) = 1;
    Q(0x178) = Q(0x1c8) = 0;           /* two ticks from now, through wrap */
    Q(0x17c) = (request >> 5) & ~15u;
    Q(0x1c4) = 2;
    Q(0x1cc) = 1;
    ++ticks;
    last_tick = pc_frame_clock_ns();
    complete_at(0x4d2);
    CHECK(!cb->next_flip(&slot) && !flips);
    ++Q(0x1c0);
    complete_at(0x126);
    CHECK(cb->next_flip(&slot) && slot.serial == 0 && slot.context == CONTEXT && slot.epoch == epoch &&
          slot.due == coming[1] && slot.after == coming[2] && !slot.released && !flips);
    PcFlipSlot wrong = slot;
    ++wrong.serial;
    CHECK(!cb->next_flip(&wrong));
    ++ticks;
    last_tick = pc_frame_clock_ns();
    ++Q(0x1c0);
    complete_at(0x126);
    CHECK(cb->next_flip(&slot) && slot.released && slot.after == coming[1]);
    CHECK(flips == 1 && Q(0x1bc) == 1 && !Q(0x174) && memory[NOW/4] == Q(0x17c));
    CHECK(!cb->next_flip(&(PcFlipSlot){0}));

    /* A request with no simultaneous pulse can be published immediately.
     * Neither the wrong site nor a different buffer may adopt the request. */
    PcFrameTag next = tag;
    ++next.present_id;
    cb->stage(&next,PC_FRAME_STAGE_REQUESTED,request,last_tick);
    Q(0x180) = 1;
    Q(0x184) = Q(0x1c8) = 2;
    Q(0x188) = Q(0x17c) + 16;
    Q(0x1c4) = 4;
    Q(0x1cc) = 2;
    complete_at(0x4d2);
    CHECK(!cb->next_flip(&(PcFlipSlot){0}));
    Q(0x188) = Q(0x17c);
    complete_at(0x120);
    CHECK(!cb->next_flip(&(PcFlipSlot){0}));
    complete_at(0x4d2);
    slot = (PcFlipSlot){0};
    CHECK(cb->next_flip(&slot) && slot.serial == 2 && slot.due == coming[2]);
    ++ticks;
    complete_at(0x126);                /* missing serial advance */
    CHECK(!cb->next_flip(&slot));
    ++Q(0x1c0);
    ++ticks;                           /* one clock publication was skipped */
    complete_at(0x126);
    CHECK(!cb->next_flip(&slot) && flips == 1);
    ++epoch;
    CHECK(!cb->next_flip(&slot));
    memset(coming,0,sizeof coming);
}
#endif

/* A picture that is shown later is counted once, when the window has got it or
 * never will, and with the time of that. */
static void queue_event(uint64_t id, int result, uint64_t at, int later)
{
    const PcVkFrameEvent e = { .version = PC_VK_FRAME_EVENT_VERSION, .kind = PC_VK_EVENT_QUEUED, .result = result,
                               .present_id = id, .time_ns = at, .later = (uint32_t)later };
    pc_frame_gpu_event(&e);
}
static void returned(uint64_t id, int result)
{
    const PcFrameTag tag = { .present_id = id, .version = PC_FRAME_TAG_VERSION, .sequence = 77, .interval = 2,
        .phase = PC_TAG_PHASE_REPLAY, .update = (uint32_t)id,
        .valid = PC_TAG_HAS_PRESENT | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE | PC_TAG_HAS_INTERVAL };
    pc_frame_host_callbacks()->present(&tag,NULL);
    CHECK(pc_frame_take_present() == id);
    pc_frame_post_return(1000000u*id,PC_FRAME_NS_UNKNOWN,0,0,result);
}
static void check_kept(void)
{
    const PcFrameTag tag = { .version = PC_FRAME_TAG_VERSION, .sequence = 77, .update = 1,
                             .valid = PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE };
    PcFrameSample got[8];
    CHECK(pc_frame_sequence_begin(&tag));
#define TOLD() pc_frame_sequence_samples(77,0,got,8)
    returned(1,PC_VK_KEPT);
    pc_frame_drain_done(0);
    CHECK(!TOLD());                     /* not before it is certain */
    returned(2,PC_VK_KEPT);             /* the outcome of the first is drained with the second */
    queue_event(1,PC_VK_QUEUED,pc_frame_clock_ns(),1);
    pc_frame_drain_done(0);
    CHECK(TOLD() == 1 && got[0].present_id == 1 && got[0].result == PC_VK_QUEUED);
    returned(3,PC_VK_QUEUED);           /* the second made way for it */
    queue_event(2,PC_VK_SKIPPED,pc_frame_clock_ns(),1);
    queue_event(3,PC_VK_QUEUED,pc_frame_clock_ns(),0);
    pc_frame_drain_done(0);
    CHECK(TOLD() == 3 && got[1].present_id == 2 && got[1].result == PC_VK_SKIPPED);
    CHECK(got[2].present_id == 3 && got[2].result == PC_VK_QUEUED);
    returned(4,PC_VK_KEPT);             /* and the game ends */
    pc_frame_drain_done(0);
    pc_frame_kept_lost();
    pc_frame_kept_lost();
    CHECK(TOLD() == 4 && got[3].present_id == 4 && got[3].result == PC_VK_SKIPPED);
#undef TOLD
}

/* Which of the two made a picture late: the one in between or the clock. */
static void check_late_cause(void)
{
    const uint64_t ms = 1000000, slot = 1000*ms;
#define CAUSE(...) between_cause(&(BetweenTurn){ .slot = slot, __VA_ARGS__ },4*ms,2*ms)
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot,.presented=slot+ms,.drawn=1) == BETWEEN_IN_TIME);
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot+ms,.presented=slot+2*ms,.drawn=1) == BETWEEN_IN_TIME);
    /* Its work: past the slot, waited for, or in the way of the present. */
    CHECK(CAUSE(.ended=slot+1,.released=slot+5*ms,.presented=slot+6*ms) == BETWEEN_OVERRAN);
    CHECK(CAUSE(.ended=slot-ms,.released=slot-2*ms,.presented=slot,.again=1) == BETWEEN_OVERRAN);
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot,.presented=slot+ms,.waited=1) == BETWEEN_WAITED);
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot,.presented=slot+5*ms,.drawn=1) == BETWEEN_PRESENT);
    /* The clock: let go late with nothing at work. */
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot+5*ms,.presented=slot+6*ms,.drawn=1) == BETWEEN_CLOCK);
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot+3*ms,.presented=slot+4*ms) == BETWEEN_CLOCK);
    /* Both at once is not excused. */
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot+5*ms,.presented=slot+10*ms,.drawn=1) == BETWEEN_PRESENT);
    CHECK(CAUSE(.ended=slot-9*ms,.released=slot+5*ms,.presented=slot+6*ms,.waited=1) == BETWEEN_WAITED);
    /* A replay's, that is kept until 17 ms later on purpose. */
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot+ms,.released=slot,.presented=slot+18*ms,.drawn=1,.again=1) == BETWEEN_IN_TIME);
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot+18*ms,.released=slot,.presented=slot+18*ms,.drawn=1) == BETWEEN_OVERRAN);
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot-ms,.released=slot,.presented=slot+22*ms,.drawn=1) == BETWEEN_PRESENT);
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot-ms,.released=slot,.presented=slot+17*ms,.drawn=1,.waited=1) == BETWEEN_IN_TIME);
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot-ms,.released=slot,.presented=slot+22*ms,.drawn=1,.waited=1) == BETWEEN_PRESENT);
    CHECK(CAUSE(.due=slot+17*ms,.ended=slot-ms,.released=slot+5*ms,.presented=slot+17*ms,.drawn=1) == BETWEEN_CLOCK);
#undef CAUSE
}

/* Given late to the window, and what the display says of it. */
static void check_shown_late(void)
{
    const int64_t ms = 1000000, refresh = 16666667;
    BetweenUsual usual = {0};
    for (unsigned i = 0; i < 4; ++i) between_usual_add(&usual, 14*ms, refresh);
    CHECK(between_shown_late(&usual,14*ms,refresh) < 0);    /* too few to know */
    between_usual_add(&usual, 15*ms, refresh);
    CHECK(!between_shown_late(&usual,14*ms,refresh) && !between_shown_late(&usual,20*ms,refresh));
    CHECK(between_shown_late(&usual,31*ms,refresh) > 0 && between_shown_late(&usual,48*ms,refresh) > 0);
    /* However many are late, that does not become what is usual. */
    for (unsigned i = 0; i < 3*BETWEEN_USUAL; ++i) between_usual_add(&usual, 31*ms, refresh);
    CHECK(between_usual(&usual) == 14*ms && between_shown_late(&usual,31*ms,refresh) > 0);
    /* If the first ones were late the others show it. */
    usual.n = 0;
    for (unsigned i = 0; i < BETWEEN_USUAL; ++i) between_usual_add(&usual, 31*ms, refresh);
    for (unsigned i = 0; i < BETWEEN_USUAL_LEAST; ++i) between_usual_add(&usual, 14*ms, refresh);
    CHECK(between_usual(&usual) == 14*ms && between_shown_late(&usual,31*ms,refresh) > 0);
}

/* The verdict on one picture, whatever the driver tells or does not. */
static void check_seen(void)
{
    const int64_t ms = 1000000, refresh = 16666667;
    BetweenUsual none = {0}, usual = {0};
    for (unsigned i = 0; i < 6; ++i) between_usual_add(&usual, 14*ms, refresh);
    CHECK(between_seen(&usual,1,0,0,0,refresh) == WATCH_WAIT && between_seen(&usual,1,7,0,0,refresh) == WATCH_WAIT);
    CHECK(between_seen(&usual,1,8,0,0,refresh) == WATCH_LATE && between_seen(&usual,0,8,0,0,refresh) == WATCH_FINE);
    CHECK(between_seen(&usual,1,0,-1,0,refresh) == WATCH_LATE && between_seen(&usual,0,0,-1,0,refresh) == WATCH_FINE);
    CHECK(between_seen(&usual,1,0,1,15*ms,refresh) == WATCH_FINE && between_seen(&usual,1,0,1,31*ms,refresh) == WATCH_LATE);
    CHECK(between_seen(&usual,0,0,1,15*ms,refresh) == WATCH_FINE && between_seen(&usual,0,0,1,31*ms,refresh) == WATCH_MISSED);
    /* With nothing to compare with the window's time stands. */
    CHECK(between_seen(&none,1,0,1,14*ms,refresh) == WATCH_LATE && between_seen(&none,0,0,1,31*ms,refresh) == WATCH_FINE);
}

/* What a step without a picture in between costs the ones after it. */
static void check_pause(void)
{
    const uint32_t least[] = {0,1,2,4,8,16,16};
    BetweenPause p = {0};
    for (unsigned i = 0; i < 7; ++i) {
        between_pause_failed(&p,16);
        CHECK(p.left == least[i]);
    }
    /* One step in four too tight: never a pause. */
    p = (BetweenPause){0};
    for (unsigned i = 0; i < 40; ++i) {
        if (i % 4) between_pause_shown(&p); else between_pause_failed(&p,16);
        CHECK(!p.left);
    }
    /* A long pause is worked off by pictures shown. */
    p.next = 16;
    for (unsigned i = 0; i < 5; ++i) between_pause_shown(&p);
    CHECK(!p.next);
    /* When a step is tried at all. */
    BetweenPlan plan = {0};
    CHECK(between_plan(&plan,0) == PLAN_TRY && between_plan(&plan,1) == PLAN_DOUBT);
    plan.pause.left = 2;
    plan.calm = 1;
    CHECK(between_plan(&plan,1) == PLAN_DOUBT && plan.pause.left == 2);
    CHECK(between_plan(&plan,0) == PLAN_PAUSE && between_plan(&plan,0) == PLAN_PAUSE);
    CHECK(between_plan(&plan,0) == PLAN_CALM && between_plan(&plan,0) == PLAN_TRY);
    /* The clock never ends a passage. A delay does, a replay forgives two. */
    for (unsigned i = 0; i < 9; ++i) between_plan_delayed(&plan,BETWEEN_CLOCK,1,6);
    CHECK(!plan.ended && plan.calm == 6 && !plan.delays);
    between_plan_delayed(&plan,BETWEEN_PRESENT,3,6);
    between_plan_delayed(&plan,BETWEEN_LOST,3,6);
    CHECK(!plan.ended);
    between_plan_delayed(&plan,BETWEEN_WAITED,3,6);
    CHECK(plan.ended && between_plan(&plan,0) == PLAN_ENDED);
    plan = (BetweenPlan){0};
    between_plan_delayed(&plan,BETWEEN_MISSED,1,6);
    CHECK(!plan.ended && plan.calm == 6);
    between_plan_delayed(&plan,BETWEEN_MISSED,1,6);
    CHECK(plan.ended);
    plan = (BetweenPlan){0};
    between_plan_delayed(&plan,BETWEEN_OVERRAN,1,6);
    CHECK(plan.ended);
}
#endif

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
#ifndef REFERENCE_ONLY
    CHECK(!topspin_frame_queue_init(0));
    CHECK(!topspin_display_init(OWNER) && !service);
    CHECK(topspin_frame_queue_init(1));
    if (!topspin_display_init(OWNER) || !service) return 2;
    check_next_flip();
    prepare(0,0,7,0);
    testing_private=1;
    mask=status=summary=0;
    Q(0)=0; /* No mapped scanout register block. */
    Q(0x1c8)=7;
    CHECK(topspin_frame_pump(0x10180121u));
    CHECK(Q(0x1cc)==1 && !flips && !events && !writes);
    CHECK(topspin_frame_pump(0));
    CHECK(Q(0x1c0)==8 && flips==1 && events==1 && !writes && !mask);
    CHECK(!topspin_frame_pump(5));
    Q(0x1a4)=0x00040000;
    CHECK(topspin_frame_pump(5) && events==2);
    Q(0x190)=1;
    CHECK(!topspin_frame_pump(0) && !topspin_frame_pump(0x10180121u));
    CHECK(events==2 && !writes && Q(0x1c0)==8);
    testing_private=0;
#ifdef TOPSPIN_PC_COMMANDS
    check_full_queue();
    check_transition_cut();
    if (argc == 2 && !strcmp(argv[1],"--slots")) {
        printf("%s display queue, %u errors\n", errors ? "FAIL" : "PASS", errors);
        return errors != 0;
    }
#endif
    reject_unknown();
    check_kept();
    check_late_cause();
    check_shown_late();
    check_seen();
    check_pause();
#endif
    check_requests();
    unsigned long long legacy = 0;
    const uint32_t times[] = {0,103,0xffffffffu};
    for (unsigned mode=0;mode<16;++mode)
    for (unsigned slots=0;slots<16;++slots)
    for (unsigned t=0;t<3;++t)
    for (unsigned flags=0;flags<128;++flags) {
        unsigned options = flags >> 1;
        ++trials;
#ifdef ORIGINAL_DISPLAY
        prepare(mode,slots,times[t],options);
        Result reference;
        original();
        finish(&reference,slots,times[t],options);
        legacy += touches;
#endif
#ifndef REFERENCE_ONLY
        Result result;
        prepare(mode,slots,times[t],options);
        CHECK(service(CONTEXT+0x14,ISR,CONTEXT));
        finish(&result,slots,times[t],options);
        CHECK(!imports && !posts && !touches && g_esp == STACK);
        uint8_t curve[768];
        int updated = topspin_take_display_curve(curve);
        CHECK(updated == ((options & 32) && flips));
        if (updated) CHECK(curve[0] == 11+((Q(0x1bc)-1)&1));
#ifdef ORIGINAL_DISPLAY
        CHECK(!memcmp(&reference,&result,sizeof result));
#endif
#endif
    }
    printf("%s %u display pulses, %llu legacy register accesses, %u errors\n",
           errors ? "FAIL" : "PASS", trials, legacy, errors);
    return errors ? 1 : 0;
}

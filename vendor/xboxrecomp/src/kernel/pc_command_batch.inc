/* Direct Game publications. djultra64.
 * The existing publication lock serializes producers and the exchange.
 * One bank belongs to the executor until the next snapshot, including
 * synchronous Vulkan uploads. Never wait for a producer-side flush. */
#include <string.h>
#include <stdio.h>
enum { PC_BATCH_BYTES=2*1024*1024 };
typedef struct {
    uint32_t begin,end,offset;
} PcBatchRange;
typedef struct {
    uint64_t epoch;
    uint32_t used, count;
    PcBatchRange range[2]; /* linear prefix and optional wrap */
    _Alignas(16) uint32_t data[PC_BATCH_BYTES/4];
} PcCommandBatch;
static struct {
    const uint8_t *memory;
    PcCommandBatch *pending,*reading;
    uint32_t expected;
    uint64_t expected_epoch;
    _Atomic uint32_t queued_bytes;
    uint64_t committed,bytes,wraps,invalidated,full,desync,resumed,retained;
    _Atomic uint64_t copied,copy_errors;
} batch;

int pc_commands_enable_batches(const void *memory)
{
    const char *opt=getenv("MAXSPIN_NATIVE_BATCH");
    if (!memory || (opt && *opt=='0')) return 0;
    PcCommandBatch *pair=calloc(2,sizeof *pair);
    if (!pair) return 0;
    lock_tags();
    if (batch.memory) { unlock_tags();free(pair);return 0; }
    batch.memory=memory;
    batch.pending=pair;
    batch.reading=pair+1;
    unlock_tags();
    return 1;
}

static void batch_drop(void)
{
    PcCommandBatch *b=batch.pending;
    if (!b) return;
    if (b->used) ++batch.invalidated;
    b->used=b->count=0;
}

/* Only copy complete, confirmed ranges of the same live allocation.
 * A gap or retirement cancels the whole unpublished batch. */
static void batch_append(uint32_t begin,uint32_t end,uint64_t epoch,int wrapped)
{
    PcCommandBatch *b=batch.pending;
    /* PUT can be exactly the wrap target. Keep the empty second
     * segment so its next append and the closing cursor both agree. */
    if (!b || (begin==end && !wrapped)) return;
    if (begin>end || !begin || !epoch || end>0x4000000u ||
        ((begin|end)&3) || allocation(begin,end-begin)!=epoch) {
        batch_drop();
        return;
    }
    uint32_t size=end-begin;
    if (b->count && (epoch!=b->epoch ||
        (!wrapped && begin!=b->range[b->count-1].end))) batch_drop();
    if (size>PC_BATCH_BYTES-b->used || (wrapped && b->count==2)) {
        ++batch.full;
        batch_drop();
        return;
    }
    if (!b->count || wrapped) {
        b->range[b->count++]=(PcBatchRange){begin,begin,b->used};
        if (wrapped) ++batch.wraps;
    }
    b->epoch=epoch;
    memcpy((uint8_t *)b->data+b->used,batch.memory+begin,size);
    b->used+=size;
    b->range[b->count-1].end=end;
}

/* Software acknowledgements may patch commands that follow the stop.
 * Only refresh a suffix whose original reservation is still current.
 * The executor calls this after the acknowledgement, never while waiting. */
static int batch_resume(uint32_t get,uint32_t put)
{
    PcCommandBatch *old=batch.reading,*next=batch.pending;
    if (!old->count || get==batch.expected || !get ||
        old->epoch!=allocation(get,4) || old->epoch!=allocation(put,4)) return 0;
    if (next->count) {
        if (next->epoch!=old->epoch || next->range[0].begin!=batch.expected ||
            next->range[next->count-1].end!=put) return 0;
    } else if (put!=batch.expected) return 0;
    unsigned i=0;
    while (i<old->count && !(get>=old->range[i].begin && get<old->range[i].end)) ++i;
    if (i==old->count) return 0;
    PcBatchRange spans[2];
    unsigned n=old->count-i;
    spans[0]=old->range[i];
    spans[0].begin=get;
    if (n==2) spans[1]=old->range[i+1];
    if (next->count) {
        if (n+next->count>3) return 0;
        spans[n-1].end=next->range[0].end;
        if (next->count==2) spans[n++]=next->range[1];
    }
    next->used=next->count=0;
    for (unsigned j=0;j<n;++j) {
        batch_append(spans[j].begin,spans[j].end,old->epoch,j!=0);
        if (next->count!=j+1) return 0;
    }
    ++batch.resumed;
    return 1;
}

static uint32_t batch_acquire(uint32_t get,uint32_t put)
{
    PcCommandBatch *b=batch.pending;
    if (!b) return put;
    /* A native notification cannot patch an unread suffix. Drain the
     * same immutable publication to its actual end before exchanging banks.
     * The producer may meanwhile publish a wrap in the other bank. */
    if (private_port && batch.expected_epoch && get && get!=batch.expected &&
        batch.expected_epoch==allocation(batch.expected,4)) {
        /* Even a packet-wise run can stop inside a call. Keep the next
         * bank intact until this run returns to its original boundary. */
        ++batch.retained;
        return batch.expected;
    }
    batch.expected_epoch=private_port ? allocation(put,4) : 0;
    int resumed=batch_resume(get,put);
    batch.reading->used=batch.reading->count=0;
    if (!b->count || !get || get!=b->range[0].begin ||
        put!=b->range[b->count-1].end || (!resumed && batch.expected && batch.expected!=get) ||
        b->epoch!=allocation(get,4) || b->epoch!=allocation(put,4)) {
        if (b->count && get) ++batch.desync;
        batch_drop();
        batch.expected=put;
        return put;
    }
    batch.pending=batch.reading;
    batch.reading=b;
    batch.expected=b->range[b->count-1].end;
    ++batch.committed;
    batch.bytes+=b->used;
    return batch.expected;
}

const uint32_t *pc_commands_view(uint32_t at,uint32_t *limit)
{
    const PcCommandBatch *b=batch.reading;
    if (!b || (at&3) || at<0x80000000u || at>=0x84000000u) return NULL;
    at-=0x80000000u;
    for (uint32_t i=0;i<b->count;++i) {
        const PcBatchRange *r=b->range+i;
        if (at<r->begin || at>=r->end) continue;
        if (*limit>0x80000000u+r->end) *limit=0x80000000u+r->end;
        return b->data+(r->offset+at-r->begin)/4;
    }
    return NULL;
}

/* Invoked for indirect lists and unbatchable ranges only. Copy exactly
 * the current header or the announced payload, never past a call/return.
 * The contiguous mapping is fixed until the render owner has stopped. */
int pc_commands_copy(uint32_t at,uint32_t *dst,uint32_t words)
{
    if (!batch.memory || !dst || !words || (at&3u) || at<0x80000000u ||
        at>=0x84000000u || words>(0x84000000u-at)/4) {
        ++batch.copy_errors;
        return 0;
    }
    const uint32_t *src=(const uint32_t *)(batch.memory+(at-0x80000000u));
    memcpy(dst,src,(size_t)words*4);
    batch.copied+=words;
    return 1;
}

uint32_t pc_commands_pending_bytes(void)
{
    return atomic_load_explicit(&batch.queued_bytes,memory_order_relaxed);
}

void pc_commands_batch_report(void)
{
    lock_tags();
    if (batch.memory)
        fprintf(stderr,"[PC-BATCH] committed=%llu bytes=%llu wraps=%llu cancelled=%llu full=%llu desync=%llu resumed=%llu retained=%llu local_words=%llu copy_errors=%llu\n",
                (unsigned long long)batch.committed,(unsigned long long)batch.bytes,
                (unsigned long long)batch.wraps,(unsigned long long)batch.invalidated,
                (unsigned long long)batch.full,(unsigned long long)batch.desync,
                (unsigned long long)batch.resumed,(unsigned long long)batch.retained,
                (unsigned long long)atomic_load(&batch.copied),
                (unsigned long long)atomic_load(&batch.copy_errors));
    unlock_tags();
}

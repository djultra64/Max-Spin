/* PC-owned Game submissions. Own work: djultra64.
 * Only a generation-checked key crosses the mixed control stream. A key
 * becomes visible after the payload is complete. The reader owns the slot
 * until execution returns, including synchronous uploads. Never block a
 * producer on a publication it has not yet been able to make. */
#include <stdatomic.h>

typedef struct {
    _Atomic uint64_t key;
    uint32_t kind, count;
    PcSceneVertices vertices;
} SceneSlot;
typedef struct {
    SceneSlot *slots;
    uint32_t *storage;
    uint32_t mask, stride;
    _Atomic uint64_t issued;
} ScenePool;
#define SCENE_POOL(name, slots, width) \
    static SceneSlot name##_slots[slots]; \
    static uint32_t name##_data[(slots)*(width)]
SCENE_POOL(small, 16384, 64);
SCENE_POOL(medium, 2048, 1024);
SCENE_POOL(large, 256, PC_SCENE_CAP);
/* Two in-flight frames of dense geometry during a change of camera. */
SCENE_POOL(geometry, 2048, 8192);
#define SCENE_LANE(name) {name##_slots, name##_data, \
    sizeof name##_slots / sizeof(SceneSlot)-1, sizeof name##_data / sizeof(uint32_t) / \
    (sizeof name##_slots / sizeof(SceneSlot)), 0}
static ScenePool pools[]={SCENE_LANE(small),SCENE_LANE(medium),SCENE_LANE(large),SCENE_LANE(geometry)};
#undef SCENE_LANE
#undef SCENE_POOL
static int delivery;
static _Atomic uint64_t last_delivered[4];
static _Thread_local struct {
    uint32_t object, offset, stride;
} stream_zero;
static _Atomic uint64_t vertex_draws, vertex_bytes, vertex_fallback, geometry_full;
static _Atomic uint64_t submitted, completed, payload_words, stale_keys, inline_full;

typedef struct {
    uint32_t *data;
    SceneSlot *slot;
    uint64_t key;
    uint32_t put, count;
} SceneWrite;

static SceneWrite scene_reserve_host(uint32_t put,uint32_t kind,uint32_t count,unsigned lane)
{
    ScenePool *pool=&pools[lane];
    for (unsigned try_slot=0;try_slot<4;++try_slot) {
        uint64_t seq=atomic_fetch_add_explicit(&pool->issued,1,memory_order_relaxed)+1;
        if (!seq || seq>=(UINT64_MAX>>2)) break;
        unsigned index=seq & pool->mask;
        SceneSlot *slot=pool->slots+index;
        uint64_t free_key=0;
        if (!atomic_compare_exchange_strong_explicit(&slot->key,&free_key,UINT64_MAX,
                memory_order_acquire,memory_order_relaxed)) continue;
        slot->vertices=(PcSceneVertices){0};
        slot->kind=kind;
        slot->count=count;
        return (SceneWrite){pool->storage+index*pool->stride,slot,(seq<<2)|lane,put,count};
    }
    return (SceneWrite){0};
}

static SceneWrite scene_begin(uint32_t put,uint32_t kind,uint32_t count)
{
    uint32_t *dst=address(put);
    if (delivery && count>2 && count<=PC_SCENE_CAP) {
        SceneWrite w=scene_reserve_host(put,kind,count,count<=64 ? 0 : count<=1024 ? 1 : 2);
        if (w.slot) return w;
        ++inline_full;
    }
    /* The producer always validates the entire original reservation. */
    *dst=pc_scene_marker(kind,count);
    return (SceneWrite){dst+1,NULL,0,put,count};
}

static uint32_t scene_finish(SceneWrite w)
{
    if (!w.slot) return w.put+4*(1+w.count);
    ++submitted;
    atomic_store_explicit(&w.slot->key,w.key,memory_order_release);
    uint32_t *dst=address(w.put);
    dst[0]=pc_scene_marker(PC_SCENE_KEY,2);
    dst[1]=(uint32_t)w.key;
    dst[2]=(uint32_t)(w.key>>32);
    return w.put+12;
}

#include "match_signals.inc"

static int scene_deliver(uint32_t kind,const uint32_t *data,uint32_t count)
{
    if (kind>=PC_SCENE_SIGNAL && kind<PC_SCENE_BARRIER)
        return count==2 && signal_consume(kind-PC_SCENE_SIGNAL,data[0],data[1]);
    if (kind!=PC_SCENE_KEY) return pc_scene_execute(kind,data,count);
    if (count!=2) return 0;
    uint64_t key=data[0]|((uint64_t)data[1]<<32);
    const unsigned lane=key&3u;
    if (key!=UINT64_MAX && key>>2) {
        ScenePool *pool=&pools[lane];
        const unsigned index=(key>>2)&pool->mask;
        SceneSlot *slot=pool->slots+index;
        if (atomic_compare_exchange_strong_explicit(&slot->key,&key,UINT64_MAX,
                    memory_order_acquire,memory_order_relaxed)) {
            const uint32_t *args=pool->storage+index*pool->stride;
            PcSceneVertices *v=&slot->vertices;
            int ok;
            if (v->bytes) {
                ok=pc_scene_execute_vertices(args,slot->count,v);
                if (v->used) {
                    ++vertex_draws;
                    vertex_bytes+=(uint64_t)v->stride*v->vertices;
                } else ++vertex_fallback;
            } else ok=pc_scene_execute(slot->kind,args,slot->count);
            payload_words+=slot->count;
            ++completed;
            atomic_store_explicit(&last_delivered[lane],key>>2,memory_order_relaxed);
            atomic_store_explicit(&slot->key,0,memory_order_release);
            return ok;
        }
    }
    ++stale_keys;
    return 0;
}

void topspin_scene_delivery(void)
{
    const char *opt=getenv("MAXSPIN_NATIVE_QUEUE");
    if (!enabled || (opt && !strcmp(opt,"0"))) return;
    pc_scene_install(scene_deliver);
    delivery=1;
    fputs("[PC-QUEUE] native storage enabled\n",stderr);
}

void topspin_scene_delivery_report(void)
{
    if (!delivery) return;
    signal_report();
#ifdef TOPSPIN_MATCH_SCENE
    if (pc_port_active())
        fprintf(stderr,"[PC-PORT] submitted=%08x consumed=%08x released=%llu rejected=%llu\n",
                pc_commands_position(pc_port_writer()),pc_port_consumed(),
                (unsigned long long)atomic_load(&port_released),
                (unsigned long long)atomic_load(&port_rejected));
#endif
    const unsigned long long done=atomic_load(&completed);
    /* Shutdown may meet a final batch still ahead of the reader.
     * Count older outstanding slots separately, without touching payloads. */
    unsigned behind=0;
    for (unsigned lane=0;lane<4;++lane) {
        uint64_t last=atomic_load(&last_delivered[lane]);
        for (unsigned i=0;i<=pools[lane].mask;++i) {
            uint64_t key=atomic_load(&pools[lane].slots[i].key);
            behind+=key && (key>>2)<last;
        }
    }
    fprintf(stderr,"[PC-VERTICES] draws=%llu bytes=%llu fallback=%llu full=%llu\n",
            (unsigned long long)vertex_draws,(unsigned long long)vertex_bytes,
            (unsigned long long)vertex_fallback,(unsigned long long)geometry_full);
    fprintf(stderr,"[PC-QUEUE] records=%llu payload_bytes=%llu key_bytes=%llu stale=%llu inline_full=%llu pending=%llu behind=%u\n",
            done,4ull*payload_words,12ull*done,(unsigned long long)stale_keys,
            (unsigned long long)inline_full,(unsigned long long)submitted-done,behind);
}

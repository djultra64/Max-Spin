/* PC timeline for the Game fence producer. Own work: djultra64.
 * The title still observes four read positions separated by eight bytes.
 * Only the immutable id crosses that stream. The wait, notify and cancel
 * transitions are atomic and remain visible after the producer commits. */
enum { SIGNAL_SLOTS=4096, SIGNAL_WAIT=1, SIGNAL_WAKE=2,
       SIGNAL_CANCEL=1u<<26, SIGNAL_ADVANCE=1u<<27, SIGNAL_ACTIVE=1u<<30 };
static _Atomic uint64_t signals[SIGNAL_SLOTS];
static _Atomic uint64_t signal_open,signal_closed,signal_patches,signal_fallback,signal_errors;

static uint64_t signal_identity(uint32_t record,uint32_t id)
{
    return ((uint64_t)id<<32)|SIGNAL_ACTIVE|(record&0x03fffffcu);
}

static unsigned signal_step(uint64_t state)
{
    return (unsigned)(state/SIGNAL_ADVANCE)&7u;
}

int topspin_scene_signal_begin(uint32_t record,uint32_t id)
{
    if (!delivery || !valid(record,32) || record<0x80000000u || record>0x83ffffe0u || (record&3)) return 0;
    _Atomic uint64_t *entry=&signals[(id>>1)%SIGNAL_SLOTS];
    uint64_t old=atomic_load(entry);
    do {
        if (old && signal_step(old)!=4) { ++signal_fallback; return 0; }
    } while (!atomic_compare_exchange_strong(entry,&old,signal_identity(record,id)));
    uint32_t *out=address(record);
    for (unsigned i=0;i<4;++i) {
        out[2*i]=pc_scene_marker(PC_SCENE_SIGNAL+i,1);
        out[2*i+1]=id;
    }
    ++signal_open;
    return 1;
}

int topspin_scene_signal_change(unsigned phase,uint32_t record,uint32_t id)
{
    if (!delivery || !phase || phase>3 || (record&3) ||
        record<0x80000000u || record>0x83ffffe0u) return 0;
    const uint64_t identity=signal_identity(record,id);
    _Atomic uint64_t *entry=&signals[(id>>1)%SIGNAL_SLOTS];
    uint64_t old=atomic_load(entry),next;
    do {
        if ((old&UINT64_C(0xffffffff43fffffc))!=identity) return 0;
        if (signal_step(old)==4) return 1;
        next=phase==3 ? (old&~UINT64_C(3))|SIGNAL_CANCEL :
                        (old|(phase==1 ? SIGNAL_WAIT : SIGNAL_WAKE));
    } while (!atomic_compare_exchange_strong(entry,&old,next));
    ++signal_patches;
    return 1;
}

static int signal_consume(unsigned step,uint32_t id,uint32_t at)
{
    at|=0x80000000u; /* Accept the physical and mapped views of the same slot. */
    if (step>=4 || at<0x80000000u+step*8 || at>=0x84000000u) return 0;
    const uint32_t record=at-step*8;
    const uint64_t identity=signal_identity(record,id);
    _Atomic uint64_t *entry=&signals[(id>>1)%SIGNAL_SLOTS];
    uint64_t old=atomic_load(entry);
    do {
        if ((old&UINT64_C(0xffffffff43fffffc))!=identity || signal_step(old)!=step) {
            ++signal_errors;
            return 0;
        }
    } while (!atomic_compare_exchange_strong(entry,&old,old+SIGNAL_ADVANCE));
    if (step==0) return pc_scene_sync(PC_SYNC_POSITION,(record<<5)|(id&31));
    if (step==1) return pc_scene_sync(PC_SYNC_RELEASE,id);
    if (step==3) ++signal_closed;
    if (step==2 && (old&SIGNAL_WAIT)) return pc_scene_sync(PC_SYNC_WAIT,0);
    if (step==3 && (old&SIGNAL_WAKE)) return pc_scene_sync(PC_SYNC_WAKE,0);
    return (old&SIGNAL_CANCEL) || pc_scene_sync(PC_SYNC_IDLE,0);
}

static void signal_report(void)
{
    fprintf(stderr,"[PC-SIGNALS] created=%llu completed=%llu changed=%llu fallback=%llu invalid=%llu\n",
            (unsigned long long)signal_open,(unsigned long long)signal_closed,
            (unsigned long long)signal_patches,(unsigned long long)signal_fallback,
            (unsigned long long)signal_errors);
}

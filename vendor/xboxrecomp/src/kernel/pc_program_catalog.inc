/* Private per-install program identities. djultra64.
 * Import and check each layout once at worker startup. The submission
 * thread only compares bytes and publishes an ID. Neither the index nor
 * its backing storage can change while scene records are in flight. */
#include "pc_scene.h"
enum { PC_PROGRAM_LIMIT=1024, PC_PROGRAM_BUCKETS=2048 };
typedef struct {
    uint32_t words,inputs,next,signature;
    uint32_t source[4*NV2A_VSH_SLOTS];
} PcProgramEntry;
static PcProgramEntry pc_library[PC_PROGRAM_LIMIT+1];
static PcVertexState pc_plans[PC_PROGRAM_LIMIT+1];
static uint32_t pc_buckets[PC_PROGRAM_BUCKETS],pc_library_count;
static uint32_t pc_bound[NV2A_VSH_SLOTS];
static uint32_t pc_identity[PC_PROGRAM_LIMIT+1][NV2A_VSH_SLOTS];

/* Preserve source identities for actor tags and capture tooling. */
static uint32_t pc_program_identity(const PcProgramEntry *p,unsigned slot)
{
    uint32_t *cached=&pc_identity[p-pc_library][slot];
    if (*cached) return *cached;
    uint32_t h=2166136261u^slot;
    for (unsigned i=0;i<p->words;i+=4)
        for (unsigned j=1;j<4;++j) h=(h^p->source[i+j])*16777619u;
    return *cached=h;
}

static uint32_t pc_signature(const uint32_t *words,unsigned count)
{
    uint32_t h=2166136261u;
    for (unsigned i=0;i<count;++i) h=(h^words[i])*16777619u;
    return h;
}

uint32_t pc_program_find(const uint32_t *words,unsigned count)
{
    if (!pc_library_count || !words || !count || count>4*NV2A_VSH_SLOTS || (count&3)) return 0;
    uint32_t sig=pc_signature(words,count);
    for (unsigned id=pc_buckets[sig%PC_PROGRAM_BUCKETS];id;id=pc_library[id].next) {
        const PcProgramEntry *entry=pc_library+id;
        if (entry->signature==sig && entry->words==count &&
            !memcmp(entry->source,words,count*4)) return id;
    }
    return 0;
}

unsigned pc_program_import(const void *data,size_t bytes)
{
    if (pc_library_count || !data || bytes<12 || bytes%4 || memcmp(data,"MSPROG01",8)) return 0;
    const uint8_t *cursor=(const uint8_t *)data+12;
    uint32_t count;
    memcpy(&count,cursor-4,4);
    if (!count || count>PC_PROGRAM_LIMIT) return 0;
    bytes-=12;
    memset(pc_buckets,0,sizeof pc_buckets);
    for (unsigned id=1;id<=count;++id) {
        uint32_t n;
        if (bytes<4) return 0;
        memcpy(&n,cursor,4);
        if (!n || n>NV2A_VSH_SLOTS || bytes<4+n*16) return 0;
        PcProgramEntry *e=pc_library+id;
        e->words=4*n;
        e->inputs=0;
        memcpy(e->source,cursor+4,n*16);
        cursor+=4+n*16;
        bytes-=4+n*16;
        for (unsigned i=0;i<n;++i) {
            const uint32_t *w=e->source+4*i;
            const unsigned mac=(w[1]>>21)&15,ilu=(w[1]>>25)&7;
            if (w[0] || (w[3]&1)!=(i+1==n) || mac>13 ||
                ((w[3]&0xf000) && !(w[3]&2048))) return 0;
        }
        pc_decode_plan(pc_plans+id,e->source,n);
        e->inputs=pc_plans[id].inputs;
        e->signature=pc_signature(e->source,e->words);
        unsigned bucket=e->signature%PC_PROGRAM_BUCKETS;
        e->next=pc_buckets[bucket];
        pc_buckets[bucket]=id;
    }
    if (bytes) return 0;
    pc_library_count=count;
    return count;
}

int pc_program_bind(unsigned id,unsigned slot)
{
    if (!id || id>pc_library_count) return 0;
    const PcProgramEntry *e=pc_library+id;
    if (slot>NV2A_VSH_SLOTS-e->words/4) return 0;
    /* No instruction upload or recompilation. The row view preserves
     * overlap and partial replacements for clients requesting raw data. */
    for (unsigned row=0;row<e->words/4;++row)
        pc_rows[slot+row]=e->source+4*row;
    pc_rows_pending=1;
    s_load_slot=slot+e->words/4;
    s_load_word=0;
    s_program_revision+=e->words;
    s_loaded=1;
    pc_bound[slot]=id;
    return 1;
}

/* Resource identity is rechecked after every upload, including single
 * component updates and overlapping programs at different start slots. */
static const PcProgramEntry *pc_current_program(void)
{
    static unsigned generation,slot;
    static const PcProgramEntry *active;
    if (!pc_library_count || s_start_slot>=NV2A_VSH_SLOTS) return NULL;
    if (generation==s_program_revision && slot==s_start_slot) return active;
    generation=s_program_revision;
    slot=s_start_slot;
    unsigned id=pc_bound[slot];
    if (id && pc_rows[slot]==pc_library[id].source) {
        const PcProgramEntry *p=pc_library+id;
        unsigned row=1;
        while (row<p->words/4 && pc_rows[slot+row]==p->source+4*row) ++row;
        if (row==p->words/4) return active=p;
    }
    pc_resolve_rows();
    if (!id || memcmp(s_program+slot,pc_library[id].source,pc_library[id].words*4)) {
        unsigned rows=0;
        while (slot+rows<NV2A_VSH_SLOTS) {
            if (s_program[slot+rows++][3]&1) break;
        }
        id=pc_program_find((const uint32_t *)(s_program+slot),rows*4);
        pc_bound[slot]=id;
    }
    active=id?pc_library+id:NULL;
    return active;
}

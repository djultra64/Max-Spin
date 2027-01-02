/* Host pipeline lifetimes. Own work: djultra64. */
#ifndef MAXSPIN_PC_PIPELINE_CACHE_H
#define MAXSPIN_PC_PIPELINE_CACHE_H

#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Everything a pipeline is built from. Compared and hashed as bytes, so it
 * is cleared with memset before it is filled. */
typedef struct {
    uint32_t vs, ps;            /* shader ids, 1-based */
    uint32_t color_format;      /* render-pass attachment compatibility */
    uint8_t  layout;            /* 0 fixed vertex, else float4 attribute count */
    uint8_t  instanced;
    uint8_t  topology;
    uint8_t  blend, src, dst, op;
    uint8_t  cw;
    uint8_t  cull;
    uint8_t  ztest, zfunc, zwrite, has_depth;
    uint8_t  polygon_offset;
    uint8_t  stencil, sfunc, sfail, szfail, spass;
    /* Hashed and compared as bytes. Struct assignment and return by value
     * need not preserve implicit tail padding on all ABIs. */
    uint8_t  reserved;
} PipeKey;

/* Keep the previous 1024-entry footprint as a residency target. A frame
 * may record more distinct states. Never destroy a pipeline while a
 * recorded or submitted command might still refer to it. */
enum { PC_PIPE_BUCKETS=1024, PC_PIPE_RESIDENT=1024 };
typedef struct PcPipeEntry {
    PipeKey key;
    VkPipeline pipe;
    uint64_t recorded;
    int borrowed; /* optional scene snapshots keep a process-lifetime handle */
    struct PcPipeEntry *collision, *older, *newer;
} PcPipeEntry;
typedef struct {
    PcPipeEntry *buckets[PC_PIPE_BUCKETS];
    PcPipeEntry *oldest, *newest;
    size_t count;
    uint64_t recording, completed;
    int retried;
} PcPipelineCache;

static inline unsigned pc_pipe_bucket(const PipeKey *key)
{
    const uint8_t *b=(const uint8_t *)key;
    uint32_t hash=2166136261u;
    for(size_t i=0;i<sizeof *key;i++) hash=(hash^b[i])*16777619u;
    return hash%PC_PIPE_BUCKETS;
}

static inline VkPipeline pc_pipeline_get(PcPipelineCache *cache,const PipeKey *key,
                                         VkPipeline (*make)(const PipeKey *))
{
    unsigned slot=pc_pipe_bucket(key);
    PcPipeEntry *item=cache->buckets[slot];
    while(item && memcmp(&item->key,key,sizeof *key)) item=item->collision;
    if(item){
        item->recorded=cache->recording;
        if(item==cache->newest) return item->pipe;
        if(item->older) item->older->newer=item->newer;
        else cache->oldest=item->newer;
        item->newer->older=item->older;
    }else{
        item=malloc(sizeof *item);
        if(!item) return VK_NULL_HANDLE;
        item->pipe=make(key);
        if(!item->pipe){
            free(item);
            return VK_NULL_HANDLE; /* A transient driver failure is never a cached result. */
        }
        memcpy(&item->key,key,sizeof *key);
        item->recorded=cache->recording;
        item->borrowed=0;
        item->collision=cache->buckets[slot];
        cache->buckets[slot]=item;
        cache->count++;
    }
    item->newer=NULL;
    item->older=cache->newest;
    if(cache->newest) cache->newest->newer=item;
    else cache->oldest=item;
    cache->newest=item;
    return item->pipe;
}

/* An entry made with a stand-in gets its real handle, or goes away when there
 * is none. It belongs to the open recording, so it cannot have been trimmed. */
static inline void pc_pipeline_settle(PcPipelineCache *cache,const PipeKey *key,VkPipeline pipe)
{
    PcPipeEntry **at=&cache->buckets[pc_pipe_bucket(key)];
    while(*at && memcmp(&(*at)->key,key,sizeof *key)) at=&(*at)->collision;
    PcPipeEntry *item=*at;
    if(!item || (item->pipe=pipe)!=VK_NULL_HANDLE) return;
    *at=item->collision;
    if(item->older) item->older->newer=item->newer;
    else cache->oldest=item->newer;
    if(item->newer) item->newer->older=item->older;
    else cache->newest=item->older;
    free(item);
    cache->count--;
}

/* Access moves an entry to the tail. All pipeline handles referenced by
 * commands since the last successful fence form a protected suffix. */
static inline void pc_pipeline_trim_idle(PcPipelineCache *cache,size_t keep,void (*drop)(VkPipeline))
{
    PcPipeEntry *cursor=cache->oldest;
    while(cache->count>keep && cursor){
        PcPipeEntry *item=cursor;
        if(item->recorded>=cache->completed) break;
        cursor=item->newer;
        if(item->borrowed) continue;
        PcPipeEntry **at=&cache->buckets[pc_pipe_bucket(&item->key)];
        while(*at!=item) at=&(*at)->collision;
        *at=item->collision;
        if(item->older) item->older->newer=item->newer;
        else cache->oldest=item->newer;
        if(item->newer) item->newer->older=item->older;
        else cache->newest=item->older;
        drop(item->pipe);
        free(item);
        cache->count--;
    }
}

/* A zero-based recording index becomes idle only when the corresponding
 * fence retires. A later recording can already have rebound the same pipe. */
static inline void pc_pipeline_submitted(PcPipelineCache *cache)
{
    ++cache->recording;
    cache->retried=0;
}

static inline void pc_pipeline_retire(PcPipelineCache *cache,size_t keep,void (*drop)(VkPipeline))
{
    if (cache->completed < cache->recording) ++cache->completed;
    pc_pipeline_trim_idle(cache,keep,drop);
}
#endif

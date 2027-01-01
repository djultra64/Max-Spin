/* Local vertex programs compiled from an installation. Own work: djultra64.
 * The runtime and the setup tool both hash the instructions through FINAL.
 * Start slots and constants are state, not part of the translated program. */
#ifndef MAXSPIN_PC_VERTEX_CACHE_H
#define MAXSPIN_PC_VERTEX_CACHE_H
#include "d3d8_vk_cache.h"
#include "../kernel/nv2a_vsh_interp.h"
#include <string.h>

typedef struct {
    char abi[72];
    uint32_t attributes;
    Nv2aVshInstruction code[NV2A_VSH_SLOTS];
} PcVertexKey;

/* A binary key with a NUL prefix cannot match a source string. CMake tags
 * it with the translator revision. Direct source builds use normal HLSL. */
static inline size_t pc_vertex_key(PcVertexKey *key,uint32_t attributes,
                                   const uint32_t (*program)[4],uint32_t capacity)
{
#if defined(MAXSPIN_VERTEX_CACHE_ABI)
    if (!program || !capacity || capacity>NV2A_VSH_SLOTS || (attributes&~0xffffu)) return 0;
    static const char abi[72]="\0vsh01:" MAXSPIN_VERTEX_CACHE_ABI;
    memcpy(key->abi,abi,sizeof abi);
    key->attributes=attributes;
    for(uint32_t i=0;i<capacity;++i) {
        /* Word zero is padding. The shared GPU translator only reads 1..3. */
        key->code[i][0]=0;
        memcpy(key->code[i]+1,program[i]+1,3*sizeof(uint32_t));
        if(program[i][3]&1u)
            return offsetof(PcVertexKey,code)+(i+1)*sizeof key->code[0];
    }
#else
    (void)key; (void)attributes; (void)program; (void)capacity;
#endif
    return 0;
}

/* The same upload can produce different device programs in each renderer.
 * The ABI also covers the blend and projection recognizers. */
static inline size_t pc_match_vertex_key(PcVertexKey *key,uint32_t attributes,
                                         const uint32_t (*program)[4],uint32_t capacity)
{
    size_t bytes=pc_vertex_key(key,attributes,program,capacity);
#ifdef MAXSPIN_MATCH_CACHE_ABI
    static const char abi[72]="\0pcv01:" MAXSPIN_MATCH_CACHE_ABI;
    if(bytes) memcpy(key->abi,abi,sizeof abi);
    return bytes;
#else
    (void)bytes;
    return 0;
#endif
}
#endif

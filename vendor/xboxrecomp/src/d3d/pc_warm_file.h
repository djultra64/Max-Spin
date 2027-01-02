/* Shared, installation-local pipeline cache format. djultra64. */
#ifndef MAXSPIN_WARM_FILE_H
#define MAXSPIN_WARM_FILE_H
#include "d3d8_vk_cache.h"
#include "pc_pipeline_cache.h"

enum { PC_WARM_LIMIT=256 };
typedef struct {
    VkcShaderId vertex, fragment;
    PipeKey state;
} PcRecipe;
typedef struct {
    char magic[8];
    uint64_t seed, digest;
    uint32_t count, stride;
    PcRecipe items[PC_WARM_LIMIT];
} PcWarmFile;
_Static_assert(sizeof(PipeKey)==32 && sizeof(PcRecipe)==80,"pipeline recipe ABI");

static inline int pc_warm_file_valid(const PcWarmFile *book,size_t bytes,uint64_t seed)
{
    return book && bytes>=offsetof(PcWarmFile,items) &&
        !memcmp(book->magic,"MSVKPS01",8) && book->stride==sizeof(PcRecipe) &&
        book->seed==seed && book->count && book->count<=PC_WARM_LIMIT &&
        bytes==offsetof(PcWarmFile,items)+book->count*sizeof(PcRecipe) &&
        book->digest==vkc_hash64(book->items,book->count*sizeof(PcRecipe),seed);
}
#endif

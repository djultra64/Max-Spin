/* Small, optimal-tiled sampled images for a match. djultra64.
 * No buffers or linear images share the allocation. A slice is never
 * reused until every image on its page has passed the retirement fence. */
enum { MATCH_PAGE_SIZE=2*1024*1024, MATCH_PAGE_COUNT=16 };
typedef struct {
    VkDeviceMemory memory;
    VkDeviceSize next;
    uint32_t type,live;
} MatchPage;
static MatchPage match_pages[MATCH_PAGE_COUNT];
static unsigned page_allocations,page_images;

static VkDeviceMemory match_texture_slice(const VkMemoryRequirements *req,
                                         uint32_t type,VkDeviceSize *offset)
{
    MatchPage *empty=NULL;
    if (!req->size || req->size>MATCH_PAGE_SIZE/4 || !req->alignment) return VK_NULL_HANDLE;
    for (unsigned i=0;i<MATCH_PAGE_COUNT;++i) {
        MatchPage *p=match_pages+i;
        if (!p->memory) {
            if (!empty) empty=p;
            continue;
        }
        if (p->type!=type) continue;
        VkDeviceSize at=(p->next+req->alignment-1)&~(req->alignment-1);
        if (at>MATCH_PAGE_SIZE-req->size) continue;
        *offset=at;
        p->next=at+req->size;
        ++p->live;
        ++page_images;
        return p->memory;
    }
    if (!empty) return VK_NULL_HANDLE;
    VkMemoryAllocateInfo ai={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.memoryTypeIndex=type;
    ai.allocationSize=MATCH_PAGE_SIZE;
    VkDeviceMemory mem;
    if (vkAllocateMemory(vk.dev,&ai,NULL,&mem)!=VK_SUCCESS) return VK_NULL_HANDLE;
    *empty=(MatchPage){mem,req->size,type,1};
    *offset=0;
    ++page_allocations;
    ++page_images;
    return mem;
}

static void texture_memory_release(VkDeviceMemory memory)
{
    if (!memory) return;
    for (unsigned i=0;i<MATCH_PAGE_COUNT;++i) {
        MatchPage *p=match_pages+i;
        if (p->memory!=memory) continue;
        if (--p->live) return;
        *p=(MatchPage){0};
        break;
    }
    vkFreeMemory(vk.dev,memory,NULL);
}

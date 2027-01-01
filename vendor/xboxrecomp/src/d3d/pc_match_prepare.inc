/* Native Vulkan state used by Game. Own work: djultra64.
 * Recipes have no guest addresses, input bytecode, driver handles or runtime
 * shader numbers. Reconstitute them before the first command buffer. */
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
static PcRecipe pc_recipes[PC_WARM_LIMIT];
static _Atomic unsigned pc_published;
static int pc_warm_enabled;
static VkPipeline pipeline_make(const PipeKey *key);

static int pc_recipe_valid(const PcRecipe *r)
{
    const PipeKey *k=&r->state;
    const PipeKey canonical=match_static_key(*k);
    return r->vertex.vertex==1 && !r->fragment.vertex &&
        r->vertex.length && r->fragment.length && !k->vs && !k->ps &&
        k->layout<=16 && k->instanced<=1 && k->has_depth<=1 &&
        k->topology<=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN &&
        k->blend<=1 && k->op<=VK_BLEND_OP_MAX && k->cw<=15 &&
        k->src<=VK_BLEND_FACTOR_SRC_ALPHA_SATURATE &&
        k->dst<=VK_BLEND_FACTOR_SRC_ALPHA_SATURATE &&
        (k->color_format==VK_FORMAT_R8G8B8A8_UNORM ||
         k->color_format==VK_FORMAT_R5G6B5_UNORM_PACK16 ||
         (k->color_format==VK_FORMAT_UNDEFINED && k->has_depth)) &&
        !memcmp(k,&canonical,sizeof *k);
}

/* Single producer, only on a pipeline miss. Cache writes may race shutdown.
 * Publish immutable entries after both shader identities are available. */
static void pc_remember(const PipeKey *key)
{
    unsigned at=atomic_load_explicit(&pc_published,memory_order_relaxed);
    if (!pc_warm_enabled || at>=PC_WARM_LIMIT) return;
    PcRecipe r={0};
    r.state=*key;
    r.state.vs=r.state.ps=0;
    for (unsigned i=0;i<SEEN_SLOTS;i++) {
        const ShaderSeen *s=&vk.seen[i];
        if (s->id==key->vs) r.vertex=s->source;
        if (s->id==key->ps) r.fragment=s->source;
        if (r.vertex.length && r.fragment.length) break;
    }
    if (!pc_recipe_valid(&r)) return;
    for (unsigned i=0;i<at;i++)
        if (!memcmp(&r,&pc_recipes[i],sizeof r)) return;
    pc_recipes[at]=r;
    atomic_store_explicit(&pc_published,at+1,memory_order_release);
}

static size_t pc_snapshot(PcWarmFile *book)
{
    unsigned n=atomic_load_explicit(&pc_published,memory_order_acquire);
    if (!n) return 0;
    memcpy(book->magic,"MSVKPS01",8);
    book->seed=pc_shader_cache_seed();
    book->count=n;
    book->stride=sizeof(PcRecipe);
    const size_t bytes=n*sizeof(PcRecipe);
    memcpy(book->items,pc_recipes,bytes);
    book->digest=vkc_hash64(book->items,bytes,book->seed);
    return offsetof(PcWarmFile,items)+bytes;
}

static uint32_t pc_preload_module(VkcShaderId source)
{
    ShaderSeen *slot=shader_slot(source);
    if (!slot || slot->id || vk.shader_n>=MAX_SHADERS/2)
        return slot ? slot->id : 0;
    size_t bytes;
    uint32_t *code=vkc_spirv_by_id(source,&bytes);
    if (!code) {
        /* Built-in materials have no file. Match by the complete source
         * identity and build the module from this executable's own pack. */
#ifdef MAXSPIN_STATIC_SPIRV
#define PC_WARM_BUILTIN(text,vs,label) \
        if (source.vertex==(vs) && source.length==strlen(text)) { \
            VkcShaderId builtin=vkc_shader_id(text,source.length,vs); \
            if (!memcmp(&builtin,&source,sizeof source)) return shader_make(text,vs,label); \
        }
        PC_FIXED_SHADERS(PC_WARM_BUILTIN)
#undef PC_WARM_BUILTIN
#endif
        return 0;
    }
    VkShaderModuleCreateInfo ci={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=bytes,.pCode=code};
    VkResult result=vkCreateShaderModule(vk.dev,&ci,NULL,&vk.shaders[vk.shader_n]);
    free(code);
    if (result==VK_ERROR_DEVICE_LOST) device_ok(result,"preload shader");
    if (result!=VK_SUCCESS) return 0;
    slot->id=++vk.shader_n;
    return slot->id;
}

static void pc_warm_start(void)
{
    const char *mode=getenv("MAXSPIN_VK_PREWARM");
    pc_warm_enabled=match_vk.enabled && vkc_enabled() && (!mode || strcmp(mode,"0"));
    if (!pc_warm_enabled) return;
    size_t bytes;
    const uint64_t begin=usec_now();
    PcWarmFile *book=vkc_match_load(sizeof *book,&bytes);
    if (!book) return;
    if (bytes<offsetof(PcWarmFile,items) || memcmp(book->magic,"MSVKPS01",8) ||
        book->stride!=sizeof(PcRecipe) || book->seed!=pc_shader_cache_seed() ||
        !book->count || book->count>PC_WARM_LIMIT ||
        bytes!=offsetof(PcWarmFile,items)+book->count*sizeof(PcRecipe) ||
        book->digest!=vkc_hash64(book->items,book->count*sizeof(PcRecipe),book->seed)) {
        LOG("[PC-WARM] discarded invalid or incompatible index");
        free(book);
        return;
    }
    unsigned prepared=0, prior=vk.shader_n;
    for (unsigned i=0;i<book->count && !vk.device_failed && !pc_vk_stopping();i++) {
        PcRecipe *r=&book->items[i];
        if (!pc_recipe_valid(r)) continue;
        PipeKey key=r->state;
        key.vs=pc_preload_module(r->vertex);
        if (!key.vs) continue;
        key.ps=pc_preload_module(r->fragment);
        if (!key.ps) continue;
        if (pc_pipeline_get(&vk.pipelines,&key,pipeline_make)) ++prepared;
        else break; /* optional preparation must not exhaust driver memory */
    }
    LOG("[PC-WARM] pipelines=%u/%u modules=%u load_ms=%.2f",prepared,book->count,
        vk.shader_n-prior,(double)(usec_now()-begin)/1000.0);
    free(book);
}

/* CPU-only installation tool. Receives bounded vertex programs from the
 * verified local edition on stdin. No game, Vulkan or window initialization.
 * Max Spin integration by djultra64. */
#include "pc_shader_compile.h"
#include "pc_vertex_cache.h"
#include "pc_fixed_shaders.h"
#include "pc_match_fragment.inc"
#include "pc_warm_file.h"
#include "pc_court_presets.h"
#include "../kernel/nv2a_vsh_cpu.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define MAX_PROGRAMS 1024u
static Nv2aVshInstruction code[NV2A_VSH_SLOTS];
static char hlsl[96*1024];

static int read_program(void)
{
    uint32_t count;
    if(fread(&count,sizeof count,1,stdin)!=1 || !count || count>NV2A_VSH_SLOTS) return 0;
    memset(code,0,sizeof code);
    if(fread(code,sizeof code[0],count,stdin)!=count) return 0;
    for(uint32_t i=0;i<count;++i)
        if(code[i][0] || (code[i][3]&1u)!=(i+1u==count)) return 0;
    for(uint32_t i=0;i<count;++i) nv2a_vsh_set_instruction(i,code[i]);
    return 1;
}

/* All shader identities are computed with the installed translator ABI
 * and local shaderc. Presets only populate the same cache used by live draws.
 * No Vulkan device, driver cache or game process is needed here. */
#define ARRAY_COUNT(a) (sizeof(a)/sizeof((a)[0]))
static int prepare_court(uint32_t count)
{
    if (count!=517) return 2;
    VkcShaderId vertices[518], fragments[ARRAY_COUNT(court_materials)];
    vertices[0]=vkc_shader_id(s_vs_fixed,strlen(s_vs_fixed),1);
    for (unsigned i=1;i<=count;i++) {
        PcVertexKey k;
        if (!read_program()) return 2;
        size_t n=pc_match_vertex_key(&k,pc_match_vertex_info(NULL,NULL),code,NV2A_VSH_SLOTS);
        if (!n) return 2;
        vertices[i]=vkc_shader_id((const char *)&k,n,1);
    }
    if (fgetc(stdin)!=EOF || ferror(stdin)) return 2;

    shaderc_compiler_t sc=NULL;
    shaderc_compile_options_t opts=NULL;
    unsigned compiled=0;
    int result=3;
    for (unsigned i=0;i<ARRAY_COUNT(court_materials);i++) {
        int n=match_fragment(&court_materials[i],hlsl,sizeof hlsl);
        if (n<=0 || (size_t)n!=strlen(hlsl)) goto done;
        fragments[i]=vkc_shader_id(hlsl,(size_t)n,0);
        size_t bytes=0;
        uint32_t *hit=vkc_spirv_by_id(fragments[i],&bytes);
        if (hit) { free(hit); continue; }
        if (!sc) sc=shaderc_compiler_initialize();
        if (!opts) opts=pc_hlsl_options();
        if (!sc || !opts) goto done;
        shaderc_compilation_result_t r=shaderc_compile_into_spv(
            sc,hlsl,(size_t)n,shaderc_fragment_shader,"ps_combiner","main",opts);
        if (!r) goto done;
        int ok=shaderc_result_get_compilation_status(r)==shaderc_compilation_status_success &&
            vkc_spirv_store(hlsl,(size_t)n,0,(const uint32_t *)shaderc_result_get_bytes(r),
                            shaderc_result_get_length(r));
        shaderc_result_release(r);
        if (!ok) goto done;
        compiled++;
    }

    /* Retain device-learned recipes. A full book is already warm.
     * Never replace a previous file until all modules have been checked. */
    PcWarmFile book={.magic="MSVKPS01",.seed=pc_shader_cache_seed(),.stride=sizeof(PcRecipe)};
    size_t bytes;
    PcWarmFile *previous=vkc_match_load(sizeof book,&bytes);
    if (pc_warm_file_valid(previous,bytes,book.seed)) memcpy(&book,previous,bytes);
    free(previous);
    unsigned prior=book.count;
    for (unsigned i=0;i<ARRAY_COUNT(court_draws) && book.count<PC_WARM_LIMIT;i++) {
        const PcCourtDraw *d=&court_draws[i];
        if (d->program>count) goto done;
        PcRecipe recipe={.vertex=vertices[d->program]};
        if (d->material<0) {
            unsigned fixed=(unsigned)(-1-d->material);
            if (fixed>=ARRAY_COUNT(court_fixed)) goto done;
            const char *src=court_fixed[fixed];
            recipe.fragment=vkc_shader_id(src,strlen(src),0);
        } else {
            if ((unsigned)d->material>=ARRAY_COUNT(fragments)) goto done;
            recipe.fragment=fragments[d->material];
        }
        recipe.state=(PipeKey){.color_format=d->format,.layout=d->layout,
            .instanced=d->instances,.topology=d->topology,.blend=d->blend,.src=d->src,
            .dst=d->dst,.op=d->op,.cw=d->mask,.has_depth=d->depth};
        unsigned j=0;
        while(j<book.count && memcmp(book.items+j,&recipe,sizeof recipe)) j++;
        if (j==book.count) book.items[book.count++]=recipe;
    }
    if (prior!=book.count) {
        size_t size=book.count*sizeof(PcRecipe);
        book.digest=vkc_hash64(book.items,size,book.seed);
        if (!vkc_match_store_at("match-pipelines.bin",&book,offsetof(PcWarmFile,items)+size)) goto done;
    }
    printf("materials=%u compiled=%u pipelines=%u\n",
           (unsigned)ARRAY_COUNT(fragments),compiled,book.count);
    result=0;
done:
    if (opts) shaderc_compile_options_release(opts);
    if (sc) shaderc_compiler_release(sc);
    return result;
}

int main(int argc,char **argv)
{
    char magic[8];
    uint32_t count,compiled=0,reused=0,skipped=0;
    shaderc_compiler_t compiler=NULL;
    shaderc_compile_options_t options=NULL;
    int status=2;
    if(argc!=2) return 2;
    const int match=!strcmp(argv[1],"--prepare-match");
    const int court=!strcmp(argv[1],"--prepare-court");
    if(!match && !court && strcmp(argv[1],"--prepare-vertices")) return 2;
#ifdef _WIN32
    if(_setmode(_fileno(stdin),_O_BINARY)<0) return 2;
#endif
    if(fread(magic,1,sizeof magic,stdin)!=sizeof magic || memcmp(magic,"MSVSH001",8) ||
       fread(&count,sizeof count,1,stdin)!=1 || !count || count>MAX_PROGRAMS) return 2;
    if(!vkc_open(".",pc_shader_cache_seed())) return 3;
    if(court) { status=prepare_court(count); goto done; }
    for(uint32_t i=0;i<count;++i) {
        if(!read_program()) goto done;
        PcVertexKey key;
        uint32_t inputs=match?pc_match_vertex_info(NULL,NULL):nv2a_vsh_inputs_used(NULL);
        size_t length=(match?pc_match_vertex_key:pc_vertex_key)(&key,inputs,code,NV2A_VSH_SLOTS),bytes=0;
        if(!length) goto done;
        uint32_t *hit=vkc_spirv_load((const char *)&key,length,1,&bytes);
        if(hit) {
            free(hit);
            ++reused;
            continue;
        }
        int n=(match?pc_match_vertex_shader:nv2a_vsh_emit_hlsl)(hlsl,sizeof hlsl,NULL);
        if(n<=0) { ++skipped; continue; }
        if(!compiler) compiler=shaderc_compiler_initialize();
        if(!options) options=pc_hlsl_options();
        status=3;
        if(!compiler || !options) goto done;
        shaderc_compilation_result_t result=shaderc_compile_into_spv(compiler,hlsl,(size_t)n,
                shaderc_vertex_shader,"nv2a_vsh","main",options);
        if(!result) goto done;
        shaderc_compilation_status rc=shaderc_result_get_compilation_status(result);
        if(rc==shaderc_compilation_status_success) {
            int ok=vkc_spirv_store((const char *)&key,length,1,
                   (const uint32_t *)shaderc_result_get_bytes(result),shaderc_result_get_length(result));
            if(!ok) {shaderc_result_release(result); goto done;}
            ++compiled;
        } else if(rc==shaderc_compilation_status_compilation_error) {
            ++skipped;
        } else {
            shaderc_result_release(result);
            goto done;
        }
        shaderc_result_release(result);
        status=2;
    }
    if(fgetc(stdin)!=EOF || ferror(stdin)) goto done;
    printf("compiled=%u reused=%u skipped=%u\n",compiled,reused,skipped);
    status=0;
done:
    if(options) shaderc_compile_options_release(options);
    if(compiler) shaderc_compiler_release(compiler);
    vkc_close();
    return status;
}

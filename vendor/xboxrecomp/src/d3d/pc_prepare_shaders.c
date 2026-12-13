/* CPU-only installation tool. Receives bounded vertex programs from the
 * verified local edition on stdin. No game, Vulkan or window initialization.
 * Max Spin integration by djultra64. */
#include "pc_shader_compile.h"
#include "pc_vertex_cache.h"
#include "../kernel/nv2a_vsh_cpu.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#define MAX_PROGRAMS 1024u
static Nv2aVshInstruction code[NV2A_VSH_SLOTS];
static uint32_t revision;
static char hlsl[96*1024];

/* Supply the same read-only upload view as the live renderer. */
const Nv2aVshInstruction *nv2a_vsh_program_data(uint32_t *version,uint32_t *start)
{
    *version=revision;
    *start=0;
    return code;
}

static int read_program(void)
{
    uint32_t count;
    if(fread(&count,sizeof count,1,stdin)!=1 || !count || count>NV2A_VSH_SLOTS) return 0;
    memset(code,0,sizeof code);
    if(fread(code,sizeof code[0],count,stdin)!=count) return 0;
    for(uint32_t i=0;i<count;++i)
        if(code[i][0] || (code[i][3]&1u)!=(i+1u==count)) return 0;
    ++revision;
    return 1;
}

int main(int argc,char **argv)
{
    char magic[8];
    uint32_t count,compiled=0,reused=0,skipped=0;
    shaderc_compiler_t compiler=NULL;
    shaderc_compile_options_t options=NULL;
    int status=2;
    if(argc!=2 || strcmp(argv[1],"--prepare-vertices")) return 2;
#ifdef _WIN32
    if(_setmode(_fileno(stdin),_O_BINARY)<0) return 2;
#endif
    if(fread(magic,1,sizeof magic,stdin)!=sizeof magic || memcmp(magic,"MSVSH001",8) ||
       fread(&count,sizeof count,1,stdin)!=1 || !count || count>MAX_PROGRAMS) return 2;
    if(!vkc_open(".",pc_shader_cache_seed())) return 3;
    for(uint32_t i=0;i<count;++i) {
        if(!read_program()) goto done;
        PcVertexKey key;
        uint32_t inputs=nv2a_vsh_inputs_used(NULL);
        size_t length=pc_vertex_key(&key,inputs,code,NV2A_VSH_SLOTS),bytes=0;
        if(!length) goto done;
        uint32_t *hit=vkc_spirv_load((const char *)&key,length,1,&bytes);
        if(hit) {
            free(hit);
            ++reused;
            continue;
        }
        int n=nv2a_vsh_emit_hlsl(hlsl,sizeof hlsl,NULL);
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

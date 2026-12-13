/* Recreate all built-in modules with the live compiler options.
 * Synthetic, CPU only. Max Spin test by djultra64. */
#include "pc_shader_compile.h"
#include "pc_fixed_shaders.h"
#include "pc_static_spirv.h"
#include <stdio.h>
#include <string.h>

static int matches(const char *name,const uint32_t *code,size_t bytes,
                   shaderc_compilation_result_t result)
{
    int ok=result && shaderc_result_get_compilation_status(result)==shaderc_compilation_status_success
        && shaderc_result_get_length(result)==bytes
        && !memcmp(code,shaderc_result_get_bytes(result),bytes);
    if(result) shaderc_result_release(result);
    printf("%s %s %zu bytes\n",ok?"PASS":"FAIL",name,bytes);
    return ok;
}

int main(void)
{
    shaderc_compiler_t compiler=shaderc_compiler_initialize();
    shaderc_compile_options_t opts=pc_hlsl_options();
    if(!compiler || !opts) return 2;
    int ok=1;
#define VERIFY(source,vertex,label) \
    ok&=matches(label,pc_spv_##source,sizeof pc_spv_##source, \
        shaderc_compile_into_spv(compiler,source,strlen(source), \
           vertex?shaderc_vertex_shader:shaderc_fragment_shader,label,"main",opts));
    PC_FIXED_SHADERS(VERIFY)
#undef VERIFY
    ok&=matches("xbr_linear",pc_spv_xbr_linear,sizeof pc_spv_xbr_linear,pc_compile_xbr(compiler,0));
    ok&=matches("xbr_rgba8",pc_spv_xbr_rgba8,sizeof pc_spv_xbr_rgba8,pc_compile_xbr(compiler,1));
    shaderc_compile_options_release(opts);
    shaderc_compiler_release(compiler);
    return !ok;
}

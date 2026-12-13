/* Shared build-time and runtime shaderc declarations. Based on xboxrecomp
 * (sp00nz, MIT). Max Spin integration by djultra64. */
#ifndef MAXSPIN_PC_SHADER_COMPILE_H
#define MAXSPIN_PC_SHADER_COMPILE_H
#include <shaderc/shaderc.h>
#include <stdbool.h>
#include "d3d8_vk_cache.h"

/* Bump when compiler options, bindings or entry points change. */
static inline uint64_t pc_shader_cache_seed(void)
{
    static const char tag[] = "d3d8_vk spirv: hlsl, io mapping, offsets, auto locations, "
                              "b0 t8 s16, performance, main";
    unsigned spv=0,rev=0;
    shaderc_get_spv_version(&spv,&rev);
    uint64_t seed=vkc_hash64(tag,sizeof tag,VKC_HASH_SEED);
    return vkc_hash64(&spv,sizeof spv,vkc_hash64(&rev,sizeof rev,seed))^1u;
}

static inline shaderc_compile_options_t pc_hlsl_options(void)
{
    shaderc_compile_options_t opts = shaderc_compile_options_initialize();
    if (!opts) return NULL;
    shaderc_compile_options_set_source_language(opts, shaderc_source_language_hlsl);
    shaderc_compile_options_set_hlsl_io_mapping(opts, true);
    shaderc_compile_options_set_hlsl_offsets(opts, true);
    shaderc_compile_options_set_auto_map_locations(opts, true);
    shaderc_compile_options_set_binding_base(opts, shaderc_uniform_kind_buffer, 0);
    shaderc_compile_options_set_binding_base(opts, shaderc_uniform_kind_texture, 8);
    shaderc_compile_options_set_binding_base(opts, shaderc_uniform_kind_sampler, 16);
    shaderc_compile_options_set_optimization_level(opts, shaderc_optimization_level_performance);
    return opts;
}

#ifndef MAXSPIN_STATIC_SPIRV
#include "sprite_xbr_source.h"
static inline shaderc_compilation_result_t pc_compile_xbr(shaderc_compiler_t compiler,int rgba8)
{
    shaderc_compile_options_t opts=shaderc_compile_options_initialize();
    if(!opts) return NULL;
    shaderc_compile_options_set_source_language(opts,shaderc_source_language_glsl);
    shaderc_compile_options_set_target_env(opts,shaderc_target_env_vulkan,shaderc_env_version_vulkan_1_0);
    shaderc_compile_options_add_macro_definition(opts,"FINAL_RGBA8",11,rgba8?"1":"0",1);
    shaderc_compilation_result_t result=shaderc_compile_into_spv(compiler,sxvk_shader_source,
        sizeof sxvk_shader_source-1,shaderc_compute_shader,"sprite_xbr.comp","main",opts);
    shaderc_compile_options_release(opts);
    return result;
}
#endif
#endif

/* Vulkan pixel programs for the title's common material families.
 * Same buffer layout and alpha comparison as the fixed PC renderer.
 * The material formulas already include the final light contribution.
 * Own work by djultra64. */
#ifndef MAXSPIN_PC_MATERIAL_SHADERS_H
#define MAXSPIN_PC_MATERIAL_SHADERS_H

#define PC_SURFACE_INPUTS \
    PS_FIXED_HEAD \
    "float4 expand_sample(float4 s, uint layout_code) {\n" \
    "    if (layout_code == 1) s.rgb = 1;\n" \
    "    else if (layout_code == 2) s = float4(s.rrr,1);\n" \
    "    else if (layout_code == 3) s = s.rrrg;\n" \
    "    return s;\n" \
    "}\n" \
    "float4 main(PS_IN input) : SV_TARGET {\n"
#define PC_TEX(n) \
    "Texture2D tex" #n " : register(t" #n "); SamplerState samp" #n " : register(s" #n ");\n"
#define PC_SAMPLE(n) \
    "    float4 layer" #n " = expand_sample(tex" #n ".Sample(samp" #n ", " \
    "input.tc" #n ".xy/input.tc" #n ".w),alpha_only[" #n "]);\n"

#define PC_LIGHT \
    "    float4 result = clamp(base, -1.0, 1.0);\n" \
    "    result.rgb = saturate(input.color1.rgb + result.rgb);\n" \
    "    result.a = max(result.a,0.0);\n" \
    PS_ALPHA_TAIL
static const char s_ps_texture_light[] =
    PC_TEX(0) PC_SURFACE_INPUTS PC_SAMPLE(0)
    "    float4 base = input.color0 * layer0;\n"
    PC_LIGHT;
static const char s_ps_vertex_light[] =
    PC_SURFACE_INPUTS
    "    float4 base = input.color0;\n"
    PC_LIGHT;
static const char s_ps_texture_diffuse[] =
    PC_TEX(0) PC_SURFACE_INPUTS PC_SAMPLE(0)
    "    float4 base = max(layer0,0.0) * max(input.color0,0.0);\n"
    PC_LIGHT;
static const char s_ps_texture_tint[] =
    PC_TEX(0) PC_SURFACE_INPUTS PC_SAMPLE(0)
    "    float4 base = max(c0[0],0.0) * max(layer0,0.0);\n"
    PC_LIGHT;

static const char s_ps_channel_mix[] =
    PC_TEX(0) PC_SURFACE_INPUTS PC_SAMPLE(0)
    "    float4 base = saturate(layer0 * input.color0);\n"
    "    float a = saturate(dot(2.0*max(c0[1].rgb,0.0)-1.0,base.rgb));\n"
    "    float b = saturate(dot(2.0*max(c1[1].rgb,0.0)-1.0,base.rgb));\n"
    "    float c = saturate(dot(2.0*max(c0[2].rgb,0.0)-1.0,base.rgb));\n"
    "    float3 first = saturate(max(c1[2].rgb,0.0)*a);\n"
    "    float3 weight = max(fc0.rgb,0.0);\n"
    "    float3 mix = first + weight*b + (1.0-weight)*(max(fc1.rgb,0.0)*c);\n"
    "    float4 result = float4(saturate(mix),base.a);\n"
    PS_ALPHA_TAIL;

#define PC_REFLECTION \
    "TextureCube env : register(t2); SamplerState reflect_sampler : register(s2);\n"
#define PC_REFLECTION_SAMPLE \
    "    float3 reflected = expand_sample(env.Sample(reflect_sampler,input.tc2.xyz),alpha_only[2]).rgb;\n"
#define PC_SURFACE_LIGHT(mask,opacity) \
    "    float intensity = saturate(dot(2.0*max(c0[0].rgb,0.0)-1.0,2.0*max(input.color0.rgb,0.0)-1.0));\n" \
    "    float3 lit = saturate(intensity*c0[1].rgb + reflected);\n" \
    "    float3 gloss = saturate(c1[0].rgb * " mask ");\n" \
    "    gloss = saturate(gloss * saturate(intensity + c1[1].a));\n" \
    "    float3 light = gloss * max(layer1.rgb,0.0) + lit * max(layer0.rgb,0.0);\n" \
    "    float4 result = float4(saturate(light)," opacity ");\n" \
    PS_ALPHA_TAIL
static const char s_ps_environment[] =
    PC_TEX(0) PC_TEX(1) PC_REFLECTION PC_SURFACE_INPUTS
    PC_SAMPLE(0) PC_SAMPLE(1) PC_REFLECTION_SAMPLE
    PC_SURFACE_LIGHT("layer0.a","1.0");
static const char s_ps_environment_mask[] =
    PC_TEX(0) PC_TEX(1) PC_REFLECTION PC_TEX(3) PC_SURFACE_INPUTS
    PC_SAMPLE(0) PC_SAMPLE(1) PC_REFLECTION_SAMPLE PC_SAMPLE(3)
    PC_SURFACE_LIGHT("layer3.a","max(layer0.a,0.0)");
static const char s_ps_dual_texture[] =
    PC_TEX(0) PC_TEX(1) PC_SURFACE_INPUTS PC_SAMPLE(0) PC_SAMPLE(1)
    "    float3 reflected = float3(0,0,0);\n"
    PC_SURFACE_LIGHT("layer0.a","1.0");

static const char s_ps_court[] =
    PC_TEX(0) PC_TEX(1) PC_TEX(2) PC_TEX(3) PC_SURFACE_INPUTS
    PC_SAMPLE(0)
    /* This binding uses raw XY, even when the other bindings are projected. */
    "    float4 layer1 = expand_sample(tex1.Sample(samp1,input.tc1.xy),alpha_only[1]);\n"
    PC_SAMPLE(2) PC_SAMPLE(3)
    "    float3 lit = saturate(layer3.rgb*input.color1.rgb);\n"
    "    float gloss = saturate(c0[0].a*layer2.a);\n"
    "    float3 light = gloss * max(layer1.rgb,0.0) + lit * max(layer0.rgb,0.0);\n"
    "    float4 result = float4(saturate(light),max(layer0.a,0.0));\n"
    PS_ALPHA_TAIL;

#define PC_MATERIAL_SHADERS(X) \
    X(s_ps_texture_light, 0, "ps_texture_light") \
    X(s_ps_vertex_light, 0, "ps_vertex_light") \
    X(s_ps_texture_diffuse, 0, "ps_texture_diffuse") \
    X(s_ps_texture_tint, 0, "ps_texture_tint") \
    X(s_ps_channel_mix, 0, "ps_channel_mix") \
    X(s_ps_environment, 0, "ps_environment") \
    X(s_ps_environment_mask, 0, "ps_environment_mask") \
    X(s_ps_dual_texture, 0, "ps_dual_texture") \
    X(s_ps_court, 0, "ps_court")

#undef PC_TEX
#undef PC_SAMPLE
static const char pc_match_surface_inputs[] = PC_SURFACE_INPUTS;
#undef PC_SURFACE_INPUTS
#undef PC_LIGHT
#undef PC_REFLECTION
#undef PC_REFLECTION_SAMPLE
#undef PC_SURFACE_LIGHT
#endif

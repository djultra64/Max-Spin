/* Max Spin host shaders. Derived from the xboxrecomp Vulkan backend (sp00nz,
 * MIT). PC packaging and packed depth pass by djultra64. No title resources. */
#ifndef MAXSPIN_PC_FIXED_SHADERS_H
#define MAXSPIN_PC_FIXED_SHADERS_H

/* The vertex shader's output and the pixel shader's input, as both
 * generators declare them. Kept in one place for the built-in shaders. */
#define VS_OUT_DECL \
    "struct VS_OUT {\n" \
    "    float4 pos      : SV_POSITION;\n" \
    "    float4 diffuse  : COLOR0;\n" \
    "    float4 specular : COLOR1;\n" \
    "    float4 tex0     : TEXCOORD0;\n" \
    "    float4 tex1     : TEXCOORD1;\n" \
    "    float4 tex2     : TEXCOORD2;\n" \
    "    float4 tex3     : TEXCOORD3;\n" \
    "    float  fog      : TEXCOORD4;\n" \
    "    float4 viewpos  : TEXCOORD5;\n" \
    "    float  psize    : TEXCOORD6;\n" \
    "};\n"

/* Pre-transformed vertices: the title's pixels to clip space, as the Direct3D
 * 11 backend's fixed-function shader does for FLAG_PRETRANSFORMED. The colour
 * arrives through a BGRA vertex format, so it is already in r,g,b,a order. */
static const char s_vs_fixed[] =
    "cbuffer VshFrame : register(b2) { float4 Screen; float4 TexScale; };\n"
    "struct VS_IN { float4 pos : ATTR0; float4 color : ATTR1; float2 uv : ATTR2; float fog : ATTR3; };\n"
    VS_OUT_DECL
    "VS_OUT main(VS_IN i) {\n"
    "    VS_OUT o;\n"
    "    o.pos = float4(i.pos.x * Screen.x - TexScale.w, 1.0 - i.pos.y * Screen.y, i.pos.z, 1.0);\n"
    "    if (i.pos.w != 0.0) o.pos /= i.pos.w;\n"
    "    o.diffuse = i.color;\n"
    "    o.specular = float4(0, 0, 0, 0);\n"
    "    o.tex0 = float4(i.uv, 0, 1);\n"
    "    o.tex1 = float4(0, 0, 0, 1); o.tex2 = float4(0, 0, 0, 1); o.tex3 = float4(0, 0, 0, 1);\n"
    "    o.fog = i.fog;\n"
    "    o.viewpos = float4(0, 0, 0, 1);\n"
    "    o.psize = 0.0;\n"
    "    return o;\n"
    "}\n";

/* No combiner program: stage 0 modulates the diffuse colour, or the diffuse
 * colour alone when nothing is bound there. The constants block is the
 * combiner shaders', so one buffer serves both. */
#define PS_FIXED_HEAD \
    "cbuffer CombinerCB : register(b0) {\n" \
    "    float4 c0[8]; float4 c1[8]; float4 fc0; float4 fc1; float4 fog_color;\n" \
    "    float alpha_ref; uint alpha_func; uint alpha_test_enable; uint fog_enable;\n" \
    "    uint4 alpha_only;\n" \
    "};\n" \
    "struct PS_IN {\n" \
    "    float4 pos : SV_POSITION; float4 color0 : COLOR0; float4 color1 : COLOR1;\n" \
    "    float4 tc0 : TEXCOORD0; float4 tc1 : TEXCOORD1; float4 tc2 : TEXCOORD2; float4 tc3 : TEXCOORD3; float fog : TEXCOORD4;\n" \
    "};\n"
#define PS_ALPHA_TAIL \
    "    if (alpha_test_enable) {\n" \
    "        bool pass = true;\n" \
    "        if      (alpha_func == 1u) pass = false;\n" \
    "        else if (alpha_func == 2u) pass = (result.a <  alpha_ref);\n" \
    "        else if (alpha_func == 3u) pass = (result.a == alpha_ref);\n" \
    "        else if (alpha_func == 4u) pass = (result.a <= alpha_ref);\n" \
    "        else if (alpha_func == 5u) pass = (result.a >  alpha_ref);\n" \
    "        else if (alpha_func == 6u) pass = (result.a != alpha_ref);\n" \
    "        else if (alpha_func == 7u) pass = (result.a >= alpha_ref);\n" \
    "        if (!pass) discard;\n" \
    "    }\n" \
    "    return result;\n" \
    "}\n"
#define PS_FIXED_TAIL \
    "    if (fog_enable) result.rgb = lerp(fog_color.rgb, result.rgb, saturate(input.fog));\n" \
    PS_ALPHA_TAIL
static const char s_ps_tex[] =
    "Texture2D tex0 : register(t0);\nSamplerState samp0 : register(s0);\n"
    PS_FIXED_HEAD
    "float4 main(PS_IN input) : SV_TARGET {\n"
    "    float4 result = tex0.Sample(samp0, input.tc0.xy) * input.color0;\n"
    PS_FIXED_TAIL;
static const char s_ps_notex[] =
    PS_FIXED_HEAD
    "float4 main(PS_IN input) : SV_TARGET {\n"
    "    float4 result = input.color0;\n"
    PS_FIXED_TAIL;

/* The Direct3D 11 backend's gamma shader: each channel through the ramp. */
static const char s_gamma_vs[] =
    "float4 main(uint id : SV_VertexID) : SV_Position {\n"
    "    return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);\n"
    "}\n";

static const char s_gamma_ps[] =
    "Texture2D pixels : register(t0);\n"
    "cbuffer Gamma : register(b0) { float4 ramp[256]; };\n"
    "float4 main(float4 p : SV_Position) : SV_Target {\n"
    "    float4 c = pixels.Load(int3(p.xy, 0));\n"
    "    uint3 i = (uint3)(saturate(c.rgb) * 255 + 0.5);\n"
    "    return float4(ramp[i.r].r, ramp[i.g].g, ramp[i.b].b, c.a);\n"
    "}\n";

/* Mean of the canvas area under one output pixel. Edges are exact integers in
 * units of 1/(canvas*output), so the weights always add up to size.x*size.y.
 * Alpha is reduced like the colors: the blit it replaces copied all four. */
static const char s_reduce_ps[] =
    "Texture2D pixels : register(t0);\n"
    "cbuffer Reduce : register(b0) { uint4 size; };\n"
    "float4 main(float4 p : SV_Position) : SV_Target {\n"
    "    uint2 low = (uint2)p.xy * size.xy;\n"
    "    uint2 high = low + size.xy;\n"
    "    uint2 first = low / size.zw;\n"
    "    float4 sum = float4(0, 0, 0, 0);\n"
    "    for (uint y = first.y; y * size.w < high.y; ++y) {\n"
    "        float4 row = float4(0, 0, 0, 0);\n"
    "        for (uint x = first.x; x * size.z < high.x; ++x) {\n"
    "            uint wx = min(high.x, (x + 1) * size.z) - max(low.x, x * size.z);\n"
    "            row += pixels.Load(int3(x, y, 0)) * (float)wx;\n"
    "        }\n"
    "        uint wy = min(high.y, (y + 1) * size.w) - max(low.y, y * size.w);\n"
    "        sum += row * (float)wy;\n"
    "    }\n"
    "    return sum / ((float)size.x * (float)size.y);\n"
    "}\n";

static const char packed_depth_ps[] =
    "Texture2D<float> zeta : register(t0);\n"
    "Texture2D<uint> stencil : register(t1);\n"
    "float4 main(float4 p : SV_Position) : SV_Target {\n"
    "    int3 tc = int3(p.xy, 0);\n"
    "    uint z = (uint)round(zeta.Load(tc) * 16777215.0);\n"
    "    uint s = stencil.Load(tc);\n"
    "    return float4(s, z & 255, (z >> 8) & 255, z >> 16) / 255.0;\n"
    "}\n";

/* Source, stage, diagnostic name. Keep shader identity identical for the
 * on-demand and build-time compilers. */
#include "pc_material_shaders.h"

#define PC_FIXED_SHADERS(X) \
    PC_MATERIAL_SHADERS(X) \
    X(s_vs_fixed, 1, "vs_fixed") \
    X(s_ps_tex, 0, "ps_tex") \
    X(s_ps_notex, 0, "ps_notex") \
    X(s_gamma_vs, 1, "gamma_vs") \
    X(s_gamma_ps, 0, "gamma_ps") \
    X(s_reduce_ps, 0, "reduce_ps") \
    X(packed_depth_ps, 0, "packed_depth_ps")
#endif

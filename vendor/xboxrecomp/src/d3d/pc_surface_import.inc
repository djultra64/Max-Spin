/* The material import boundary. djultra64. */
#include "pc_surface_plan.h"

static NV2ACombinerInput match_source_byte(unsigned byte,int final)
{
    NV2ACombinerInput src;
    unsigned reg=byte&15;
    /* The last two virtual registers change meaning for the final stage. */
    if (final && reg>=14) reg=reg==14 ? NV2A_REG_V1R0_SUM : NV2A_REG_EF_PROD;
    src.reg=(NV2ACombinerRegister)reg;
    src.alpha_rep=(byte>>4)&1;
    src.mapping=(NV2AInputMapping)((byte>>5)&7);
    return src;
}

static void match_decode_material(NV2ACombinerState *state,const DWORD *rgb,
                                  const DWORD *alpha,const DWORD *color_dest,
                                  const DWORD *alpha_dest,DWORD low,DWORD high)
{
    static const NV2AOutputMapping scales[8]={
        NV2A_OUT_IDENTITY,NV2A_OUT_BIAS,NV2A_OUT_SHIFTLEFT_1,NV2A_OUT_SHIFTLEFT_1_BIAS,
        NV2A_OUT_SHIFTLEFT_2,NV2A_OUT_IDENTITY,NV2A_OUT_SHIFTRIGHT_1,NV2A_OUT_IDENTITY
    };
    for (unsigned i=0;i<NV2A_MAX_COMBINER_STAGES;++i) {
        for (unsigned lane=0;lane<2;++lane) {
            DWORD in=lane ? alpha[i] : rgb[i];
            DWORD bits=lane ? alpha_dest[i] : color_dest[i];
            NV2ACombinerInput *src=lane ? state->stages[i].alpha_input : state->stages[i].rgb_input;
            NV2ACombinerOutput *dst=lane ? &state->stages[i].alpha_output : &state->stages[i].rgb_output;
            for (unsigned j=0;j<4;++j) src[j]=match_source_byte(in>>(24-8*j),0);
            dst->ab_dst=(NV2ACombinerRegister)((bits>>4)&15);
            dst->cd_dst=(NV2ACombinerRegister)(bits&15);
            dst->sum_dst=(NV2ACombinerRegister)((bits>>8)&15);
            dst->ab_dot=(bits>>13)&1;
            dst->cd_dot=(bits>>12)&1;
            dst->mux_sum=(bits>>14)&1;
            dst->output_map=scales[(bits>>15)&7];
            dst->ab_blue_to_alpha=(bits>>19)&1;
            dst->cd_blue_to_alpha=(bits>>18)&1;
        }
    }
    for (unsigned i=0;i<7;++i)
        state->final_input[i]=match_source_byte((i<4?low:high)>>(24-8*(i&3)),1);
}

static void match_material_import(int enabled)
{
    pc_material_decoder(enabled ? match_decode_material : NULL);
}

static int match_sample_kind(const NV2ACombinerState *m,unsigned i)
{
    unsigned op=(m->texture_program>>(5*i))&31;
    if (op==17) return MATCH_DOT;
    if (op==9) return MATCH_DEPENDENT;
    if (op==4) return MATCH_COORD;
    if (m->tex_mode[i]==NV2A_TEXMODE_NONE) return MATCH_NO_TEX;
    if (m->tex_mode[i]==NV2A_TEXMODE_CUBEMAP &&
        (!m->texture_info[i].valid || m->texture_info[i].cubemap)) return MATCH_CUBE;
    if (m->tex_mode[i]==NV2A_TEXMODE_3D &&
        (!m->texture_info[i].valid || m->texture_info[i].dimensionality==3)) return MATCH_VOLUME;
    return MATCH_UV;
}

static PcSurfaceRead import_read(const NV2ACombinerInput *in)
{
    return (PcSurfaceRead){in->reg&15,!!in->alpha_rep,in->mapping&7};
}

static PcSurfaceWrite import_write(const NV2ACombinerOutput *out,int color)
{
    return (PcSurfaceWrite){out->ab_dst,out->cd_dst,out->sum_dst,
        color && out->ab_dot,color && out->cd_dot,!!out->mux_sum,out->output_map,
        color && out->ab_blue_to_alpha,color && out->cd_blue_to_alpha};
}

/* Resolve texture operations *after* binding views. Ignore irrelevant
 * state, e.g. the previous texture's dimensions for normalized coordinates.
 * The initialized prefix doubles as a deterministic, pointer-free key. */
static unsigned import_surface(PcSurfacePlan *out,const NV2ACombinerState *m)
{
    if (!m || m->num_stages<0 || m->num_stages>8) return 0;
    const unsigned bytes=offsetof(PcSurfacePlan,stages)+m->num_stages*sizeof(PcSurfaceLayer);
    memset(out,0,bytes);
    out->num_stages=m->num_stages;
    out->alpha_test=!!m->explicit_nv2a;
    for (unsigned i=0;i<4;++i) {
        PcSurfaceSampler *v=out->samples+i;
        unsigned kind=v->kind=match_sample_kind(m,i);
        if (kind==MATCH_NO_TEX || kind==MATCH_COORD) continue;
        if (kind==MATCH_DOT || kind==MATCH_DEPENDENT) {
            if (!i || !m->texture_shader_control_known) return 0;
            v->from=i==1 ? 0 : (m->other_stage_input>>(8+4*i))&15;
            v->signed_dot=(m->dot_mapping>>(4*(i-1)))&15;
            if (v->from>=i || v->signed_dot>1 || (kind==MATCH_DOT && i>2)) return 0;
            if (kind==MATCH_DOT) continue;
            if (i<2 || out->samples[i-1].kind!=MATCH_DOT) return 0;
        }
        unsigned op=(m->texture_program>>(5*i))&31;
        v->project=kind==MATCH_UV && op!=3;
        if (i && m->texture_info[i].valid && m->texture_info[i].linear &&
            (kind==MATCH_UV || kind==MATCH_DEPENDENT)) {
            v->width=m->texture_info[i].width;
            v->height=m->texture_info[i].height;
            if (!v->width || !v->height) return 0;
        }
        if (kind==MATCH_UV && m->texture_info[i].valid &&
            (m->texture_info[i].format==D3DFMT_D16 || m->texture_info[i].format==D3DFMT_LIN_D16)) {
            if (!m->shadow_func_known) return 0;
            v->shadow=1+(m->shadow_func&7);
            v->depth_reference=op==2;
        }
        if (m->texture_control[i]&3) {
            if ((m->texture_control[i]&3)!=3 || !m->texture_key_known[i]) return 0;
            v->keyed=1;
            v->key=m->texture_key[i];
        }
    }
    for (int i=0;i<m->num_stages;++i) {
        PcSurfaceLayer *v=out->stages+i;
        for (int j=0;j<4;++j) {
            v->rgb_input[j]=import_read(&m->stages[i].rgb_input[j]);
            v->alpha_input[j]=import_read(&m->stages[i].alpha_input[j]);
        }
        v->rgb_output=import_write(&m->stages[i].rgb_output,1);
        v->alpha_output=import_write(&m->stages[i].alpha_output,0);
    }
    for (unsigned i=0;i<7;++i) out->final_input[i]=import_read(m->final_input+i);
    return bytes;
}

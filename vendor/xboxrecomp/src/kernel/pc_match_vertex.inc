/* Match vertex compiler. djultra64
 * Read each upload once, independently of the compatibility disassembler.
 * Both lanes see the same operands before either commits a masked write.
 * A program which changes the constant bank has ordered vertex invocations.
 * Use the same decoded operations there and after transient GPU failures. */
#include "nv2a_vsh_cpu.h"
#include "../d3d/pc_shader_text.h"
#include "../d3d/d3d8_fog.h"

typedef struct {
    uint8_t bank, index, swizzle, negative, relative;
} MatchOperand;

typedef struct {
    MatchOperand src[3];
    uint8_t vector, scalar, needed, reg, mask[3], output, constant, scalar_out;
} MatchOp;

#include "pc_vertex_transform.h"

typedef struct {
    uint32_t revision, start, inputs, hash;
    unsigned length, writes, complete, valid;
    PcVertexTransform transform;
    MatchOp code[NV2A_VSH_SLOTS];
} PcVertexState;

/* Programs are repeatedly rebound across players and passes. Keep a bounded
 * set of fully lowered transforms. The fingerprint only selects a bucket.
 * Check the complete instruction sequence before reusing any compiled plan. */
typedef struct {
    PcVertexState state;
    uint32_t source[NV2A_VSH_SLOTS][4];
} PcVertexEntry;

static PcVertexEntry vertex_cache[256];
static PcVertexState *current_vs=&vertex_cache[0].state;
#define match_vs (*current_vs)

static const uint8_t pc_operand_reads[] = {0,1,3,5,7,3,3,3,3,3,3,3,3,1,3,3};
/* Both the private library importer and mixed program uploads use this
 * compiler. A catalog entry is converted once before the first frame. */
static void pc_decode_plan(PcVertexState *plan,const uint32_t *code,unsigned rows)
{
    plan->inputs = plan->length = plan->writes = plan->complete = 0;
    plan->valid = 1;
    for (unsigned pc=0; pc<rows; ++pc) {
        const uint32_t *w = code+4*pc;
        const uint32_t hi=w[1], mid=w[2], lo=w[3];
        MatchOp *op = plan->code + plan->length++;
        *op=(MatchOp){0};
        op->vector = (hi>>21)&15;
        op->scalar = (hi>>25)&7;
        op->needed = pc_operand_reads[op->vector] | (op->scalar ? 4 : 0);
        op->reg = (lo>>20)&15;
        op->mask[0] = op->vector && op->vector!=13 ? (lo>>24)&15 : 0;
        op->mask[1] = op->scalar ? (lo>>16)&15 : 0;
        op->mask[2] = (lo>>12)&15;
        op->output = (lo>>3)&255;
        op->constant = !(lo&2048);
        op->scalar_out = (lo>>2)&1;
        plan->writes |= op->constant && op->mask[2];
        /* Three packed operands, including the split C register number. */
        const uint32_t regs[3] = {mid>>26,mid>>11,((mid&3)<<4)|(lo>>28)};
        const uint32_t signs[3] = {hi,mid>>17,mid>>2};
        for (unsigned i=0;i<3;++i) {
            if (!(op->needed & (1u<<i))) continue;
            MatchOperand *arg=&op->src[i];
            arg->bank=regs[i]&3;
            arg->negative=(signs[i]>>8)&1;
            arg->swizzle=signs[i]&255;
            arg->relative=(lo>>1)&1;
            switch (arg->bank) {
            case 1: arg->index=(regs[i]>>2)&15; if(arg->index>12) arg->index=0; break;
            case 2: arg->index=(hi>>9)&15; plan->inputs|=1u<<arg->index; break;
            default: arg->index=(hi>>13)&255; break;
            }
        }
        if (lo&1) { plan->complete=1; break; }
    }
    pc_transform_plan(&plan->transform,plan->code,plan->length);
}

#include "pc_program_catalog.inc"

static uint32_t pc_lower_vertex(uint32_t *hash, int *writes)
{
    const PcProgramEntry *entry_plan=pc_current_program();
    if (entry_plan) {
        current_vs=&pc_plans[entry_plan-pc_library];
        if (hash) *hash=pc_program_identity(entry_plan,s_start_slot);
        if (writes) *writes=0;
        return match_vs.inputs;
    }
    if (!match_vs.valid || match_vs.revision != s_program_revision || match_vs.start != s_start_slot) {
        uint32_t key=2166136261u^s_start_slot,n=0;
        for (unsigned pc=s_start_slot;pc<NV2A_VSH_SLOTS;++pc) {
            for (unsigned j=1;j<4;++j) key=(key^s_program[pc][j])*16777619u;
            ++n;
            if (s_program[pc][3]&1) break;
        }
        const unsigned bucket=((key>>16)^key)&255;
        PcVertexEntry *entry=vertex_cache+bucket;
        current_vs=&entry->state;
        if (n && match_vs.valid && match_vs.hash==key && match_vs.start==s_start_slot &&
            match_vs.length==n && !memcmp(entry->source,s_program+s_start_slot,n*sizeof *s_program)) {
            match_vs.revision=s_program_revision;
            if (hash) *hash=key;
            if (writes) *writes=(int)match_vs.writes;
            return match_vs.inputs;
        }
        if (n) memcpy(entry->source,s_program+s_start_slot,n*sizeof *s_program);
        match_vs.revision = s_program_revision;
        match_vs.start = s_start_slot;
        match_vs.hash = key;
        pc_decode_plan(current_vs,(const uint32_t *)entry->source,n);
    }
    if (hash) *hash=match_vs.hash;
    if (writes) *writes=(int)match_vs.writes;
    return match_vs.inputs;
}

uint32_t pc_match_vertex_info(uint32_t *hash,int *writes)
{
    const PcProgramEntry *p=pc_current_program();
    if (!p) return pc_lower_vertex(hash,writes);
    if (hash) *hash=pc_program_identity(p,s_start_slot);
    if (writes) *writes=0;
    return p->inputs;
}

static void match_operand(PcShaderText *s,const MatchOperand *a)
{
    const unsigned n=a->index;
    if (a->negative) pc_shader_line(s,"-");
    switch (a->bank) {
    case 1: pc_shader_line(s,"tmp[%u]",n); break;
    case 2: pc_shader_line(s,"i.v%u",n); break;
    case 3:
        if (a->relative) pc_shader_line(s,"joint[bankIndex(addr+%u)]",n);
        else pc_shader_line(s,"joint[%u]",n<NV2A_VSH_CONSTANTS?n:0);
        break;
    default: pc_shader_line(s,"float4(0,0,0,0)"); break;
    }
    pc_shader_line(s,".");
    for (int shift=6;shift>=0;shift-=2) pc_shader_line(s,"%c","xyzw"[(a->swizzle>>shift)&3]);
}

int pc_match_vertex_shader(char *buffer,int capacity,uint32_t *inputs)
{
    static const char *const vector[] = {
        "0","a","a*b","a+c","a*b+c","dot(a.xyz,b.xyz)","dot(a.xyz,b.xyz)+b.w",
        "dot(a,b)","float4(1,a.y*b.y,a.z,b.w)","min(a,b)","max(a,b)",
        "(a<b)?1.0:0.0","(a>=b)?1.0:0.0","0"
    };
    static const char *const scalar[] = {
        "0","c","c.x==0?asfloat(0x7f800000u):1.0/c.x","boundedRcp(c.x)",
        "c.x==0?asfloat(0x7f800000u):1.0/sqrt(abs(c.x))",
        "float4(exp2(floor(c.x)),frac(c.x),exp2(c.x),1)","logParts(abs(c.x))",
        "float4(1,max(0.0,c.x),c.x>0?pow(max(0.0,c.y),clamp(c.w,-127.9961,127.9961)):0,1)"
    };
    uint32_t used=pc_lower_vertex(NULL,NULL);
    if (!match_vs.complete || match_vs.writes) return -1;
    if (inputs) *inputs=used;
    PcShaderText text={buffer,capacity,0}, *s=&text;
    pc_shader_line(s,
        "cbuffer Pose:register(b1){float4 joint[%u];};\n"
        "cbuffer View:register(b2){float4 Screen;float4 TexScale;float4 FogData;};\n"
        "float4 projectPosition(float4 p,int first){float4 q=p.x*joint[first];"
        "q=p.y*joint[first+1]+q;q=p.z*joint[first+2]+q;return p.w*joint[first+3]+q;}\n"
        "int bankIndex(int k){return k>=0 && k<%u?k:0;}\n"
        "float boundedRcp(float x){float r=1.0/x;float m=clamp(abs(r),5.42101e-20,1.884467e19);return r<0?-m:m;}\n"
        "float4 logParts(float x){float p=log2(x);float e=floor(p);return float4(e,x==0?1:x/exp2(e),p,1);}\n"
        "%s\nstruct VS_IN {",NV2A_VSH_CONSTANTS,NV2A_VSH_CONSTANTS,D3D8_NV_FOG_HLSL);
    for (unsigned n=0;n<16;++n)
        if ((used?used:1)&(1u<<n)) pc_shader_line(s,"float4 v%u:ATTR%u;",n,n);
    pc_shader_line(s,
        "};\nstruct VS_OUT {float4 pos:SV_POSITION;float4 diffuse:COLOR0;float4 specular:COLOR1;"
        "float4 tex0:TEXCOORD0;float4 tex1:TEXCOORD1;float4 tex2:TEXCOORD2;float4 tex3:TEXCOORD3;"
        "float fog:TEXCOORD4;float4 viewpos:TEXCOORD5;float psize:TEXCOORD6;};\n"
        "VS_OUT main(VS_IN i) {\n"
        "float4 tmp[13],vary[13];int addr=0;[unroll] for(int k=0;k<13;k++){tmp[k]=0;vary[k]=0;}\n"
        "tmp[12].w=vary[3].w=vary[4].w=vary[9].w=vary[10].w=vary[11].w=vary[12].w=1;\n");
    const PcVertexTransform *plan=&match_vs.transform;
    if (plan->weights) pc_skin_source(s,plan->weights);
    for (unsigned pc=0;pc<match_vs.length;++pc) {
        const MatchOp *op=match_vs.code+pc;
        if (op->vector>=sizeof vector/sizeof *vector) return -1;
        pc_shader_line(s,"{\n");
        const int native=plan->bone[pc] || plan->project[pc] || (plan->weights && op->vector==13);
        for (unsigned i=0;i<3;++i) if (native ? (i==2 && op->scalar) : (op->needed&(1u<<i))) {
            pc_shader_line(s,"float4 %c=","abc"[i]);
            match_operand(s,&op->src[i]);
            pc_shader_line(s,";\n");
        }
        if (plan->bone[pc]) pc_shader_line(s,"float4 v=skin%u;",plan->bone[pc]-1);
        else if (plan->project[pc]) {
            const unsigned r=plan->source[pc]&15, first=plan->project[pc]-1;
            if (r==13) pc_shader_line(s,"float4 v=projectPosition(i.v0,%u);",first);
            else if (plan->source[pc]&16)
                pc_shader_line(s,"float4 v=projectPosition(float4(tmp[%u].xyz,i.v0.w),%u);",r,first);
            else pc_shader_line(s,"float4 v=projectPosition(tmp[%u],%u);",r,first);
        } else {
            if (op->vector==13 && !plan->weights) pc_shader_line(s,"addr=(int)floor(a.x+0.001);\n");
            pc_shader_line(s,"float4 v=%s;",vector[op->vector]);
        }
        pc_shader_line(s,"float4 f=%s;\n",scalar[op->scalar]);
        for (unsigned lane=0;lane<3;++lane) {
            unsigned dest=lane==2 ? (op->output?op->output:12) : lane==1 && op->vector ? 1 : op->reg;
            if (!op->mask[lane] || dest>12) continue;
            char mask[5]={0};
            unsigned count=0;
            for (unsigned bit=0;bit<4;++bit)
                if (op->mask[lane]&(8>>bit)) mask[count++]="xyzw"[bit];
            pc_shader_line(s,"%s[%u].%s=%c.%s;\n",lane==2 && op->output?"vary":"tmp",
                           dest,mask,(lane==2?op->scalar_out:lane)?'f':'v',mask);
        }
        pc_shader_line(s,"}\n");
    }
    pc_shader_line(s,
        "VS_OUT o;float4 p=tmp[12];float2 xy=float2(p.x*Screen.x-TexScale.w,1-p.y*Screen.y);\n"
        "o.pos=float4(xy*p.w,p.z*Screen.z*p.w,p.w);o.diffuse=saturate(vary[3]);o.specular=saturate(vary[4]);\n"
        "o.tex0=float4(vary[9].xy*TexScale.xy,vary[9].zw);o.tex1=vary[10];o.tex2=vary[11];o.tex3=vary[12];\n"
        "o.fog=nvFogFactor(vary[5].x);o.viewpos=float4(0,0,0,1);o.psize=vary[6].x;\n    return o;\n}\n");
    return text.size;
}

int pc_match_vertex_full(const float in[16][4], Nv2aVshOutput *out)
{
    pc_lower_vertex(NULL,NULL);
    if (!match_vs.complete) return 0;
    vec4 tmp[13]={0}, vary[13]={0};
    tmp[12].v[3]=vary[3].v[3]=vary[4].v[3]=1;
    for(unsigned i=9;i<13;++i) vary[i].v[3]=1;
    int addr=0;
    vec4 blend[12];
    const PcVertexTransform *plan=&match_vs.transform;
    if (plan->weights) pc_skin_rows(blend,plan->weights,in);
    for(unsigned pc=0;pc<match_vs.length;++pc){
        const MatchOp *op=match_vs.code+pc;
        vec4 arg[3]={0};
        for(unsigned i=0;i<3;++i) if(op->needed&(1u<<i)) {
            const MatchOperand *a=&op->src[i];
            if(!a->bank) continue;
            unsigned n=a->index;
            unsigned row=n+(a->relative?(unsigned)addr:0);
            const float *data=a->bank==1 ? tmp[n].v : a->bank==2 ? in[n] :
                              s_const[row<NV2A_VSH_CONSTANTS?row:0];
            for(unsigned j=0;j<4;++j){
                float x=data[(a->swizzle>>(6-2*j))&3];
                arg[i].v[j]=a->negative?-x:x;
            }
        }
        vec4 v={0}, f={0};
        if (plan->bone[pc]) v=blend[plan->bone[pc]-1];
        else if (plan->project[pc]) {
            const unsigned r=plan->source[pc]&15, first=plan->project[pc]-1;
            const float *p=r==13 ? in[0] : tmp[r].v;
            const float w=plan->source[pc]&16 ? in[0][3] : p[3];
            for (unsigned j=0;j<4;++j) {
                float q=p[0]*s_const[first][j];
                q=p[1]*s_const[first+1][j]+q;
                q=p[2]*s_const[first+2][j]+q;
                v.v[j]=w*s_const[first+3][j]+q;
            }
        } else if (op->vector && !(plan->weights && op->vector==13))
            v=run_mac(op->vector,arg[0],arg[1],arg[2],&addr);
        if(op->scalar) f=run_ilu(op->scalar,arg[2]);
        if(op->reg<13) write_masked(tmp[op->reg].v,&v,op->mask[0]);
        unsigned dest=op->vector?1:op->reg;
        if(dest<13) write_masked(tmp[dest].v,&f,op->mask[1]);
        if(!op->mask[2]) continue;
        const vec4 *value=op->scalar_out?&f:&v;
        if(op->constant) {
            if(s_cxt_write && op->output<NV2A_VSH_CONSTANTS){
                vec4 row;
                memcpy(row.v,s_const[op->output],sizeof row.v);
                write_masked(row.v,value,op->mask[2]);
                nv2a_vsh_set_constant(op->output,row.v);
            }
        } else if(op->output<13) {
            write_masked(op->output?vary[op->output].v:tmp[12].v,value,op->mask[2]);
        }
    }
    memcpy(out->pos,tmp[12].v,sizeof out->pos);
    memcpy(out->d0,vary[3].v,sizeof out->d0);
    memcpy(out->d1,vary[4].v,sizeof out->d1);
    memcpy(out->fog,vary[5].v,sizeof out->fog);
    for (unsigned i=0;i<4;++i) memcpy(out->tex[i],vary[9+i].v,sizeof out->tex[i]);
    return 1;
}

int pc_match_vertex_run(const float in[16][4],NvVshOutput *out)
{
    Nv2aVshOutput full;
    if (!pc_match_vertex_full(in,&full)) return 0;
    memcpy(out->pos,full.pos,sizeof out->pos);
    memcpy(out->d0,full.d0,sizeof out->d0);
    memcpy(out->t0,full.tex[0],sizeof out->t0);
    out->fog=full.fog[0];
    return 1;
}

#undef match_vs

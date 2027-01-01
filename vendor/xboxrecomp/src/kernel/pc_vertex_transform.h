/* Native skin and projection operations. Own work: djultra64.
 * Identify data flow, independent of program address, register allocation
 * and the scheduling of lighting, texture or fog operations. */
#ifndef PC_VERTEX_TRANSFORM_H
#define PC_VERTEX_TRANSFORM_H

typedef struct {
    uint8_t bone[NV2A_VSH_SLOTS];  /* 1..12 cumulative affine rows */
    uint8_t project[NV2A_VSH_SLOTS], source[NV2A_VSH_SLOTS];
    unsigned weights, matrices;
} PcVertexTransform;

static int pc_operand(const MatchOperand *a,unsigned bank,unsigned index,unsigned swizzle)
{
    return a->bank==bank && a->index==index && a->swizzle==swizzle &&
           !a->negative && (bank!=3 || !a->relative);
}

static unsigned pc_weight(const MatchOperand *a,const unsigned sums[13])
{
    if (a->negative) return 0;
    for (unsigned j=0;j<3;++j) if (pc_operand(a,2,3,j*85)) return 1u<<j;
    return a->bank==1 && a->index<13 && !a->swizzle ? sums[a->index] : 0;
}

static unsigned pc_skin_plan(PcVertexTransform *plan,const MatchOp *code,unsigned length)
{
    unsigned sums[13]={0},live[13]={0},influences=0,rows=0;
    for (unsigned i=0;i<length;++i) influences+=code[i].vector==13;
    if (influences<2 || influences>4) return 0;
    unsigned joint=0;
    for (unsigned i=0;i<length;++i) {
        const MatchOp *op=&code[i];
        const MatchOperand *a=op->src,*b=a+1,*c=b+1;
        unsigned sum=0,blend=0;
        if (op->vector==13) {
            if (rows!=joint*3 || !pc_operand(a,2,4,joint*85) ||
                (op->mask[2] && !op->scalar_out)) return 0;
            ++joint;
        }
        if (op->vector==3) {
            unsigned x=pc_weight(a,sums),y=pc_weight(c,sums);
            if ((x==1 && y==2) || (x==4 && y==3)) sum=x|y;
            if (pc_operand(a,3,96,0) && c->negative) {
                MatchOperand positive=*c;
                positive.negative=0;
                const unsigned used=pc_weight(&positive,sums);
                if (used==(1u<<(influences-1))-1) sum=8;
            }
        }
        for (unsigned j=0;j<3;++j) {
            if (!(op->needed&(1u<<j)) || op->src[j].bank!=3 || !op->src[j].relative) continue;
            const unsigned row=rows%3;
            if (j!=1 || joint!=1+rows/3 || b->negative || b->index!=96+row || b->swizzle!=27 ||
                op->vector!=(joint==1?2:4) || op->mask[0]!=15 || op->reg>=12 ||
                op->scalar || op->mask[2] || pc_weight(a,sums)!=(joint==influences?8:1u<<(joint-1)))
                return 0;
            if (joint>1 && (c->bank!=1 || c->index>=13 || c->negative ||
                              c->swizzle!=27 || live[c->index]!=rows-2)) return 0;
            plan->bone[i]=(uint8_t)(blend=++rows);
        }
        if (op->mask[0] && op->reg<13) {
            if (op->mask[0]&8) sums[op->reg]=sum;
            live[op->reg]=blend;
        }
        if (op->mask[1]) {
            const unsigned r=op->vector?1:op->reg;
            if (r<13) { live[r]=0; if (op->mask[1]&8) sums[r]=0; }
        }
        if (op->mask[2] && !op->output) { sums[12]=0; live[12]=0; }
    }
    return rows==influences*3 ? influences : 0;
}

/* Fold x*M[0]+y*M[1]+z*M[2]+w*M[3]. Only fold a chain when the
 * components it already consumed still have their original values. */
static void pc_transform_plan(PcVertexTransform *plan,const MatchOp *code,unsigned length)
{
    memset(plan,0,sizeof *plan);
    plan->weights=pc_skin_plan(plan,code,length);
    if (!plan->weights) memset(plan->bone,0,sizeof plan->bone);
    typedef struct { unsigned n,base,source; } Chain;
    Chain reg[13]={{0}};
    for (unsigned i=0;i<length;++i) {
        const MatchOp *op=code+i;
        const MatchOperand *a=op->src,*b=a+1,*c=b+1;
        Chain next={0};
        if (b->bank==3 && !b->negative && !b->relative && b->swizzle==27 &&
            (op->needed&2) && b->index<NV2A_VSH_CONSTANTS) {
            if (op->vector==2 && !a->negative && !a->swizzle &&
                ((a->bank==2 && !a->index) || (a->bank==1 && a->index<12)))
                next=(Chain){1,b->index,a->bank==2?13:a->index};
            if (op->vector==4 && c->bank==1 && c->index<13 && !c->negative && c->swizzle==27) {
                Chain prev=reg[c->index];
                if (prev.n && b->index==prev.base+prev.n &&
                    (pc_operand(a,prev.source==13?2:1,prev.source==13?0:prev.source,prev.n*85) ||
                     (prev.n==3 && pc_operand(a,2,0,255)))) {
                    next=prev;
                    if (++next.n==4) {
                        plan->project[i]=(uint8_t)(prev.base+1);
                        plan->source[i]=(uint8_t)(prev.source+(a->bank==2?16:0));
                        ++plan->matrices;
                        next.n=0;
                    }
                }
            }
        }
        for (unsigned lane=0;lane<3;++lane) {
            if (!op->mask[lane] || (lane==2 && op->output)) continue;
            const unsigned r=lane==2?12:lane==1 && op->vector?1:op->reg;
            if (r>=13) continue;
            reg[r]=(lane==0 && op->mask[0]==15)?next:(Chain){0};
            for (unsigned j=0;j<13;++j) if (reg[j].n && reg[j].source==r &&
                    (op->mask[lane]&(16-(16>>reg[j].n)))) reg[j].n=0;
        }
    }
}

/* Retain intermediate blends for programs that also need partial rows. */
static void pc_skin_rows(vec4 blend[12],unsigned n,const float v[16][4])
{
    float sum=v[3][0];
    for (unsigned j=1;j+1<n;++j) sum+=v[3][j];
    for (unsigned j=0;j<n;++j) {
        const float weight=j+1==n ? s_const[96][0]-sum : v[3][j];
        float base=floorf(v[4][j]+0.001f);
        for (unsigned k=0;k<3;++k) {
            const float offset=base+(float)(96+k);
            const float *row=s_const[offset>=0 && offset<NV2A_VSH_CONSTANTS?(unsigned)offset:0];
            const unsigned dest=j*3+k;
            for (unsigned lane=0;lane<4;++lane) {
                float value=weight*row[lane];
                blend[dest].v[lane]=j ? value+blend[dest-3].v[lane] : value;
            }
        }
    }
}

static void pc_skin_source(PcShaderText *s,unsigned n)
{
    pc_shader_line(s,"float4 weights=i.v3; int4 bones=(int4)floor(i.v4+0.001);\n"
                     "weights.%c=joint[96].x-(%s);\n","xyzw"[n-1],
                     n==2?"weights.x":n==3?"weights.x+weights.y":"weights.x+weights.y+weights.z");
    for (unsigned j=0;j<n;++j)
        for (unsigned k=0;k<3;++k) {
            pc_shader_line(s,"float4 skin%u=weights.%c*joint[bankIndex(bones.%c+%u)]",
                           3*j+k,"xyzw"[j],"xyzw"[j],96+k);
            if (j) pc_shader_line(s,"+skin%u",3*j+k-3);
            pc_shader_line(s,";\n");
        }
}
#endif

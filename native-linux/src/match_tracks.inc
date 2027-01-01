/* Native animation input and dual palettes. Own work: djultra64.
 * Keep the final element on the original epilogue so the caller sees the
 * precise register state, including condition codes and FP temporaries. */
#include <math.h>

static float track_float(uint32_t p)
{
    float f;
    memcpy(&f,address(p),4);
    return f;
}

static double precision(double v,int wide)
{
    return wide ? v : (double)(float)v;
}

static void track_blend(float *old,const float q[4],float t,int wide,float threshold)
{
    /* Match the four shuffled dot-product additions and the two stores
     * of rounded weights. Flip the incoming quaternion on the short arc. */
    float dot=old[0]*q[0];
    for (int k=3;k>0;--k) dot+=old[k]*q[k];
    float a=1.0f-t,b=t;
    float sign=dot<0 ? -1.0f : 1.0f;
    double d=dot*sign;
    if (precision(1.0-d,wide)>threshold) {
        double s=precision(sqrt(precision(1.0-precision(d*d,wide),wide)),wide);
        float angle=(float)atan2(s,d);
        double inv=precision(1.0/s,wide);
        a=(float)(sin(precision((double)angle*a,wide))*inv);
        b=(float)(sin(precision((double)angle*t,wide))*inv);
    }
    for (unsigned j=0;j<4;++j) old[j]=old[j]*a+q[j]*(b*sign);
}

unsigned topspin_scene_tracks(uint32_t dst,uint32_t src,unsigned count,
                              int blend,uint32_t weight,int wide)
{
    if (!enabled || count<2 || count>PC_SCENE_JOINTS || (dst&3) ||
        !valid(dst,count*16) || !valid(src,count*6) ||
        overlap(dst,count*16,src,count*6) || !valid(0x227858,8) ||
        !valid(0x2227e8,4) || track_float(0x2227e8)!=1.0f ||
        track_float(0x22785c)!=2.0f) return 0;
    float t=0,threshold=0;
    if (blend) {
        memcpy(&t,&weight,4);
        if (!(t>=0 && t<=1) || !valid(0x22e370,4) ||
            track_float(0x22353c)!=0 || track_float(0x223818)!=-1) return 0;
        threshold=track_float(0x22e370);
        if (!(threshold>0 && threshold<1)) return 0;
    }
    const float unit=track_float(0x227858);
    const uint8_t *packed=address(src);
    float *out=address(dst);
    for (unsigned i=0;i<count-1;++i) {
        uint16_t h[3];
        memcpy(h,packed+6*i,6);
        float q[4];
        for (unsigned j=0;j<3;++j) q[j]=((float)h[j]*2.0f)*unit-1.0f;
        const float sum=(q[0]*q[0]+q[1]*q[1])+q[2]*q[2];
        q[3]=sum<=1.0f ? (float)sqrt(precision(1.0-sum,wide)) : 0.0f;
        if (blend) track_blend(out+4*i,q,t,wide,threshold);
        else memcpy(out+4*i,q,16);
    }
    static _Thread_local unsigned noted[2];
    if (!noted[!!blend]++) fprintf(stderr,"[PC-TRACKS] blend=%d count=%u\n",blend,count);
    return count-1;
}

/* Both palettes use the unscaled parent's world transform. The adjusted
 * one scales each local axis by the actor and uniform scale. A child's
 * translation also inherits its parent's scale. */
unsigned topspin_scene_scaled(uint32_t actor,uint32_t tracks,uint32_t world,
                              uint32_t base,unsigned first,unsigned count,int wide)
{
    if (!enabled || !first || first>=count || count-first<2 || count>PC_SCENE_JOINTS ||
        !valid(actor,0x130) || !valid(tracks,16) || ((world|base)&15)) return 0;
    const unsigned size=64*(count+1);
    if (!valid(world,size) || !valid(base,size) || overlap(world,size,base,size)) return 0;
    uint32_t tree=word(actor+0xb0);
    if (!valid(tree,0x5c)) return 0;
    const uint32_t parents=word(tree+0x58),pos=word(tracks),scale=word(tracks+4);
    const uint32_t rot=word(tracks+8),adjust=word(actor+0x5c);
    const int special=word(actor+0x12c)!=0;
    const uint32_t overrides=special ? word(actor+0x128) : parents;
    const uint32_t addr[]={parents,pos,scale,rot,adjust,overrides,actor,tracks,tree};
    const uint32_t bytes[]={count*4,count*12,count*12,count*16,count*12,count*4,0x130,16,0x5c};
    for (unsigned i=0;i<sizeof addr/sizeof *addr;++i)
        if ((addr[i]&3) || !valid(addr[i],bytes[i]) || overlap(base,size,addr[i],bytes[i]) ||
            overlap(world,size,addr[i],bytes[i])) return 0;
    const float uniform=track_float(tracks+12);
    const float *positions=address(pos),*rotations=address(rot);
    const float *scales=address(scale),*factors=address(adjust);
    float *posed=address(world),*raw=address(base);
    unsigned i=first;
    for (;i<count-1;++i) {
        const unsigned parent=word(parents+4*i)+1u;
        if (parent>i || (special && word(overrides+4*i))) break;
        float translation[3],local[16],adjusted[16];
        for (unsigned j=0;j<3;++j) {
            float v=positions[i*3+j];
            if (parent) {
                unsigned k=(parent-1)*3+j;
                v*=uniform*(scales[k]*factors[k]);
            }
            translation[j]=v;
        }
        const float zero[3]={0};
        joint_matrix(local,rotations+4*i,zero,wide);
        memcpy(adjusted,local,sizeof local);
        for (unsigned j=0;j<3;++j) {
            const unsigned k=3*i+j;
            const float s=scales[k],u=uniform*(s*factors[k]);
            for (unsigned c=0;c<4;++c) {
                float v=local[4*j+c];
                local[4*j+c]=v*s;
                adjusted[4*j+c]=v*u;
            }
            local[12+j]=adjusted[12+j]=translation[j];
        }
        compose_matrix(posed+16*(i+1),adjusted,raw+16*parent,NULL);
        compose_matrix(raw+16*(i+1),local,raw+16*parent,NULL);
    }
    static _Thread_local unsigned noted;
    if (i!=first && !noted++) fprintf(stderr,"[PC-TRACKS] dual palette joints=%u batch=%u\n",count,i-first);
    return i-first;
}

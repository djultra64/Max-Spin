/* Capture only at the reviewed Game producers, under the title's original
 * allocation and publication rules. Own work: djultra64. */
#include "match_scene.h"
#include "d3d/d3d8_vk_cache.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <xmmintrin.h>

extern ptrdiff_t g_xbox_mem_offset;
extern ptrdiff_t xbox_GetMemoryOffset(void);
extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;
static int enabled;
static _Thread_local PcSceneState current;
static _Thread_local uint64_t bypassed;

void topspin_scene_start(void)
{
    const char *opt=getenv("MAXSPIN_NATIVE_SCENE");
    if ((opt && !strcmp(opt,"0")) || getenv("RECOMP_FRAME_TRACE") ||
        getenv("RECOMP_FRAME_TRACE_METHODS") || getenv("RECOMP_TRANS_INLINE_DRAW")) return;
    size_t bytes=0;
    void *index=vkc_match_index(&bytes);
    unsigned entries=pc_program_import(index,bytes);
    free(index);
    fprintf(stderr,"[PC-LIBRARY] native vertex programs=%u\n",entries);
    pc_scene_install(pc_scene_execute);
    enabled=1;
    fprintf(stderr,"[PC-SCENE] Game indexed draws and constant rows enabled\n");
}

uint32_t topspin_scene_actor(uint32_t actor)
{
    uint32_t previous=current.actor;
    current.actor=actor;
    return previous;
}

uint32_t topspin_scene_mesh(uint32_t mesh)
{
    uint32_t previous=current.mesh;
    current.mesh=mesh;
    return previous;
}

void topspin_scene_camera(uint32_t object,const float eye[3],const float target[3])
{
    current.camera=object;
    if (object) {
        memcpy(current.eye,eye,sizeof current.eye);
        memcpy(current.target,target,sizeof current.target);
    } else {
        memset(current.eye,0,sizeof current.eye);
        memset(current.target,0,sizeof current.target);
    }
}

static void *address(uint32_t p)
{
    const ptrdiff_t base=p<0x80000000u ? xbox_GetMemoryOffset() : g_xbox_mem_offset;
    return (void *)((uintptr_t)base+p);
}
static int valid(uint32_t p,uint32_t bytes);
#ifdef TOPSPIN_MATCH_SCENE
static _Atomic uint64_t port_rejected, port_released;
#endif
#include "match_delivery.inc"

/* A legacy fence can be edited in place after publication. Once any
 * signal falls back, keep the live view for the rest of this session. */
int topspin_scene_can_snapshot(void)
{
    return delivery && !atomic_load(&signal_fallback);
}

static int valid(uint32_t p,uint32_t bytes)
{
    const uint32_t base=p>=0x80000000u ? p-0x80000000u : p;
    const uint64_t end=(uint64_t)base+bytes;
    return (p>=0x80000000u ? end<=0x4000000u : p>=0x10000u) &&
           end<=g_xbox_total_ram && end<=xbox_GetMappedSize();
}
#ifdef TOPSPIN_MATCH_SCENE
/* Render owner, after the Vulkan completion barrier. Read the title's
 * current pair on each release, including after a device re-creation. */
void topspin_scene_timeline(unsigned op,uint32_t value)
{
    static uint32_t marker;
    if (op==PC_SYNC_POSITION) { marker=value; return; }
    const uint32_t owner=pc_commands_position(address(0x1b9438u));
    if ((owner&3u) || !valid(owner,0x34u)) { ++port_rejected; return; }
    uint32_t done=pc_commands_position(address(owner+0x30u));
    if ((done&3u) || !valid(done,4) ||
        !pc_port_complete(address(done),pc_commands_position(address(owner+0x2cu)),marker,value))
        ++port_rejected;
    else ++port_released;
}
#endif

static int writable(uint32_t put,uint32_t bytes,uint32_t p,uint32_t n)
{
    if ((put&3) || put<0x80000000u || !valid(put,bytes) || !valid(p,n)) return 0;
    /* Both views may refer to the same physical bytes. */
    put-=0x80000000u;
    p&=0x7fffffffu;
    return p+n<=put || put+bytes<=p;
}

static uint32_t word(uint32_t p)
{
    uint32_t value;
    memcpy(&value,address(p),4);
    return value;
}

static int overlap(uint32_t a,uint32_t bytes,uint32_t b,uint32_t size)
{
    a&=0x7fffffffu;
    b&=0x7fffffffu;
    return a<b+size && b<a+bytes;
}

/* Row-vector convention. Read the whole left operand before storing:
 * both the skeleton and the camera compose matrices in place. */
static void compose_matrix(float *dst,const float *left,const float *right,PcPoseExit *tail)
{
    __m128 basis[4],r[4];
    for (unsigned i=0;i<4;++i) basis[i]=_mm_loadu_ps(right+4*i);
    for (unsigned i=0;i<4;++i) {
        __m128 q=_mm_mul_ps(_mm_set1_ps(left[4*i]),basis[0]);
        for (unsigned k=1;k<4;++k) {
            const __m128 term=_mm_mul_ps(_mm_set1_ps(left[4*i+k]),basis[k]);
            if (tail && i==3 && k>=2) _mm_storeu_ps(tail->value[k-2],term);
            q=_mm_add_ps(q,term);
        }
        r[i]=q;
    }
    for (unsigned i=0;i<4;++i) {
        _mm_storeu_ps(dst+4*i,r[i]);
        if (tail) _mm_storeu_ps(tail->value[2+i],r[i]);
    }
}

int topspin_scene_compose(uint32_t caller,uint32_t dst,uint32_t left,uint32_t right,
                          PcPoseExit *exit_state)
{
    /* Only the animation, model and camera math call sites in Game. */
    if (!enabled || !((caller>=0x63000 && caller<0x66100) ||
                      (caller>=0x708f0 && caller<0x74900)) ||
        !valid(dst,64) || !valid(left,64) || !valid(right,64) ||
        ((dst|left|right)&15)) return 0;
    compose_matrix(address(dst),address(left),address(right),exit_state);
    return 1;
}

/* Use x,y,z,w in the authored order. Keep the individual rounding points
 * of the stored products and preserve non-unit interpolated quaternions. */
static void joint_matrix(float *m,const float *q,const float *translation,int wide)
{
    const double x=q[0],y=q[1],z=q[2],w=q[3];
    const float xx=(float)(2*x*x),yy=(float)(2*y*y),xy=(float)(2*x*y);
    const float xz=(float)(2*x*z),yz=(float)(2*y*z);
    const double zz=wide?2*z*z:(float)(2*z*z),wx=wide?2*w*x:(float)(2*w*x);
    const double wy=wide?2*w*y:(float)(2*w*y),wz=wide?2*w*z:(float)(2*w*z);
    const double before_x=wide?1.0-xx:(float)(1.0-xx);
    const double before_y=wide?1.0-yy:(float)(1.0-yy);
    const float minus_x=(float)(1.0-xx);
    const float result[16]={
        (float)(before_y-zz),(float)(xy+wz),(float)(xz-wy),0,
        (float)(xy-wz),(float)(before_x-zz),(float)(yz+wx),0,
        (float)(xz+wy),(float)(yz-wx),minus_x-yy,0,
        translation[0],translation[1],translation[2],1
    };
    memcpy(m,result,sizeof result);
}

#include "match_tracks.inc"
#include "match_assets.inc"

int topspin_scene_rotation(uint32_t caller,uint32_t dst,uint32_t quaternion,int wide)
{
    static const float origin[3]={0};
    if (!enabled || (caller!=0x18537c && caller!=0x185267) ||
        !valid(dst,64) || !valid(quaternion,16)) return 0;
    joint_matrix(address(dst),address(quaternion),origin,wide);
    return 1;
}

/* The root includes controller movement and has already been resolved.
 * Slot zero is the scene transform. Slot one is the root. A parent of
 * -1 refers to the scene. Reject cycles and future parents before writing. */
int topspin_scene_hierarchy(uint32_t actor,uint32_t tracks,uint32_t matrices,
                            unsigned count,int wide,PcPoseExit *exit_state)
{
    if (!enabled || count<2 || count>PC_SCENE_JOINTS || !valid(actor,0xb4) ||
        !valid(tracks,12) || (matrices&15) || !valid(matrices,64*(count+1))) return 0;
    const uint32_t tree=word(actor+0xb0),positions=word(tracks),rotations=word(tracks+8);
    if (!valid(tree,0x5c)) return 0;
    const uint32_t parents=word(tree+0x58);
    if (!valid(parents,4*count) || !valid(positions,12*count) || !valid(rotations,16*count) ||
        overlap(matrices,(count+1)*64,parents,4*count) ||
        overlap(matrices,(count+1)*64,positions,12*count) ||
        overlap(matrices,(count+1)*64,rotations,16*count)) return 0;
    for (unsigned i=1;i<count;++i) if (word(parents+4*i)+1u>i) return 0;
    for (unsigned i=1;i<count;++i) {
        float local[16];
        const uint32_t parent=word(parents+4*i)+1u;
        joint_matrix(local,address(rotations+i*16),address(positions+12*i),wide);
        compose_matrix(address(matrices+(i+1)*64),local,address(matrices+parent*64),
                       i+1==count?exit_state:NULL);
    }
    static _Thread_local unsigned seen;
    if (!seen++) fprintf(stderr,"[PC-RIG] hierarchy joints=%u\n",count);
    return 1;
}

/* A controller may return world matrices or a pose relative to bind.
 * Preserve missing bindings, repeated destinations and controller order. */
int topspin_scene_remap(uint32_t actor,uint32_t matrices,unsigned count,int direct,
                        PcPoseExit *exit_state)
{
    if (!enabled || !count || count>PC_SCENE_JOINTS || !valid(actor,0x108)) return 0;
    const uint32_t map=word(actor+0x104),dst=word(actor+0x54),figure=word(actor+0xfc);
    if (!valid(map,2*count) || !valid(matrices,64*count) || !valid(dst,64) ||
        (!direct && !valid(figure,20)) || ((dst|matrices)&15)) return 0;
    const uint32_t bind=direct?0:word(figure+16);
    if (!direct && !valid(bind,96*count-32)) return 0;
    unsigned last=0;
    uint16_t slots[PC_SCENE_JOINTS];
    memcpy(slots,address(map),count*2);
    for (unsigned i=0;i<count;++i) {
        if (slots[i]==65535) continue;
        if (slots[i]>=PC_SCENE_JOINTS) return 0;
        const unsigned target=dst+64*slots[i];
        if (!valid(target,64) || overlap(target,64,matrices,64*count) ||
            (!direct && overlap(target,64,bind,96*count-32))) return 0;
        last=i+1;
    }
    if (!last) return 0;
    for (unsigned i=0;i<last;++i) {
        if (slots[i]==65535) continue;
        float *to=address(dst+64*slots[i]);
        if (direct) memcpy(to,address(matrices+64*i),64);
        else compose_matrix(to,address(bind+96*i),address(matrices+64*i),i+1==last?exit_state:NULL);
    }
    static _Thread_local unsigned seen;
    if (!(seen&(1u<<!!direct))) {
        seen|=1u<<!!direct;
        fprintf(stderr,"[PC-RIG] mapped joints=%u direct=%d\n",count,direct);
    }
    return 1;
}

/* The title has already evaluated animation, including secondary facial
 * joints. Work on the complete array before LOD selection and skin remaps.
 * Match the source's four products and three ordered additions. */
int topspin_scene_pose(uint32_t manager,uint32_t world,unsigned mode,PcPoseExit *exit_state)
{
    if (!enabled || !exit_state || mode>PC_POSE_IN_PLACE || !valid(manager,0xd0)) return 0;
    const uint32_t count=word(manager+0xc0), dst=word(manager+0xcc);
    const uint32_t src=mode==PC_POSE_IN_PLACE ? dst : word(manager+0xc4);
    if (!count || count>PC_SCENE_JOINTS || count>word(manager+0xc8) ||
        ((src|dst)&15) || !valid(src,64*count) || !valid(dst,64*count) ||
        (src!=dst && overlap(src,count*64,dst,count*64)) ||
        overlap(dst,count*64,manager,0xd0)) return 0;
    __m128 basis[4];
    if (mode==PC_POSE_WORLD) {
        if ((world&15) || !valid(world,64) || overlap(world,64,dst,count*64)) return 0;
        for (unsigned i=0;i<4;++i) basis[i]=_mm_loadu_ps(address(world+16*i));
    }
    __m128 r[4];
    for (unsigned i=0;i<count;++i) {
        const float *in=address(src+64*i);
        for (unsigned j=0;j<4;++j,in+=4) {
            if (mode!=PC_POSE_WORLD) { r[j]=_mm_loadu_ps(in); continue; }
            __m128 sum=_mm_mul_ps(_mm_set1_ps(in[0]),basis[0]);
            for (unsigned k=1;k<4;++k)
                sum=_mm_add_ps(sum,_mm_mul_ps(_mm_set1_ps(in[k]),basis[k]));
            r[j]=sum;
        }
        if (i+1==count) {
            float (*tail)[4]=exit_state->value;
            _mm_storeu_ps(tail[0],_mm_unpacklo_ps(r[0],r[1]));
            _mm_storeu_ps(tail[1],_mm_unpackhi_ps(r[0],r[1]));
            _mm_storeu_ps(tail[2],r[1]);
            _mm_storeu_ps(tail[3],_mm_unpacklo_ps(r[2],r[3]));
            _mm_storeu_ps(tail[4],_mm_unpackhi_ps(r[2],r[3]));
            _mm_storeu_ps(tail[5],r[3]);
        }
        _MM_TRANSPOSE4_PS(r[0],r[1],r[2],r[3]);
        for (unsigned j=0;j<4;++j) _mm_storeu_ps(address(dst+64*i+16*j),r[j]);
    }
    static _Thread_local unsigned seen;
    if (!(seen&(1u<<mode))) {
        fprintf(stderr,"[PC-RIG] mode=%u joints=%u\n",mode,count);
        seen|=1u<<mode;
    }
    return 1;
}

/* Weighted point sets (attachments). Resolve every binding before committing
 * any output. A missing name must never index the matrix before the array. */
int topspin_scene_points(uint32_t model,uint32_t out,uint32_t transforms,
                         uint32_t bindings,uint32_t joints)
{
    if (!enabled || !valid(model,0x28) || !joints || joints>PC_SCENE_JOINTS ||
        !valid(transforms,64*joints) || !valid(bindings,20*joints)) return 0;
    const uint32_t table=word(model+0x20), count=word(model+0x24);
    if (!count || count>1024 || !valid(table,4*count) || !valid(out,count*12)) return 0;
    float result[1024][3];
    for (unsigned i=0;i<count;++i) {
        const uint32_t point=word(table+4*i);
        if (!valid(point,20)) return 0;
        const uint32_t links=word(point), n=word(point+4);
        if (!n || n>8 || !valid(links,8*n)) return 0;
        float v[3];
        memcpy(v,address(point+8),12);
        __m128 sum=_mm_setzero_ps();
        for (unsigned k=0;k<n;++k) {
            const uint32_t id=word(links+8*k);
            unsigned j=0;
            while (j<joints && word(bindings+j*20)!=id) ++j;
            if (j==joints) return 0;
            const float *m=address(transforms+64*j);
            __m128 xyz=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(v[0]),_mm_loadu_ps(m)),_mm_loadu_ps(m+12));
            for (unsigned a=1;a<3;++a)
                xyz=_mm_add_ps(xyz,_mm_mul_ps(_mm_set1_ps(v[a]),_mm_loadu_ps(m+4*a)));
            if (n==1) sum=xyz;
            else {
                float weight;
                memcpy(&weight,address(links+8*k+4),4);
                sum=_mm_add_ps(sum,_mm_mul_ps(xyz,_mm_set1_ps(weight)));
            }
        }
        float value[4];
        _mm_storeu_ps(value,sum);
        memcpy(result[i],value,12);
    }
    memcpy(address(out),result,12*count);
    return 1;
}

/* Same logical slots and dirty flags as the allocator. Advance the
 * publication cursor only after all bindings and all rows are complete. */
uint32_t topspin_scene_palette(uint32_t renderer,uint32_t palette,uint32_t ids,uint32_t count)
{
    if (!enabled || !count || count>PC_SCENE_PALETTE_LIMIT ||
        !valid(0x1bbc57-96,192) || !valid(renderer,0x5c) || !valid(ids,2*count)) return 0;
    const uint32_t slots=word(renderer+0x58),put=word(0x1b9440),limit=word(0x1b9444);
    const uint32_t words=1+count*13,bytes=4+words*4;
    if (!valid(slots,2*count) || put>=limit || bytes>limit-put ||
        !writable(put,bytes,ids,count*2) || !writable(put,bytes,slots,count*2)) return 0;
    uint32_t record[1+PC_SCENE_PALETTE_LIMIT*13],last=0;
    record[0]=current.mesh;
    for (unsigned i=0;i<count;++i) {
        int16_t relative;
        uint16_t joint;
        memcpy(&relative,address(slots+2*i),2);
        memcpy(&joint,address(ids+2*i),2);
        const uint64_t start=(uint64_t)palette+joint*64u;
        if (relative < -96 || relative>93 || joint>=PC_SCENE_JOINTS || start>UINT32_MAX ||
            !writable(put,bytes,(uint32_t)start,48)) return 0;
        last=(uint32_t)start;
        record[1+13*i]=(uint32_t)(relative+96);
        memcpy(record+2+13*i,address(last),48);
    }
    for (unsigned i=0;i<count;++i) memset(address(0x1bbc57-96+record[1+13*i]),1,3);
    SceneWrite w=scene_begin(put,PC_SCENE_PALETTE,words);
    memcpy(w.data,record,words*4);
    const uint32_t next=scene_finish(w);
    memcpy(address(0x1b9440),&next,4);
    return last;
}

/* A declaration has sixteen logical attributes, possibly in a different
 * physical order. Resolve the base vertex before any stream goes live.
 * Missing buffers leave their existing offsets alone. */
uint32_t topspin_scene_streams(uint32_t put,uint32_t declaration,uint32_t order,
                               uint32_t base,uint32_t formats,uint32_t *tail)
{
    stream_zero.object=0;
    if (!enabled || !tail || (put&3) || put<0x80000000u ||
        !valid(declaration,0x110) || !valid(order,16) || !valid(0x1bb8d0,12*16)) return 0;
    uint32_t layout[16],offsets[16],mask=0,n=0,end=0;
    for (unsigned i=0;i<16;++i) {
        const unsigned index=*(const uint8_t*)address(order+i);
        if (index>=16) return 0;
        uint32_t a=declaration+16*index;
        const uint32_t stream=word(a+0x14),format=word(a+0x1c);
        if (stream>=16) return 0;
        const uint32_t binding=0x1bb8d0+12*stream,stride=word(binding),object=word(binding+8);
        layout[i]=(stride<<8)+format;
        end=base ? declaration : a;
        if (format==2) continue;
        if (base) end=binding;
        if (!object) continue;
        if (!valid(object,8)) return 0;
        offsets[n++]=word(object+4)+word(a+0x18)+word(binding+4)+stride*base;
        mask|=1u<<i;
    }
    const unsigned size=(formats?17:0)+(n?n+2:0);
    /* 35 words maximum, inside the producer's 128-word guard. */
    if (!valid(put,4*size)) return 0;
    if (delivery && mask) {
        const uint32_t object=word(0x1bb8d8),stride=word(0x1bb8d0);
        if (object && valid(object,8) && stride && stride<=255) {
            uint64_t off=(uint64_t)word(object+4)+word(0x1bb8d4)+(uint64_t)stride*base;
            if (off<=UINT32_MAX) {
                stream_zero.object=object;
                stream_zero.offset=(uint32_t)off;
                stream_zero.stride=stride;
            }
        }
    }
    if (formats) {
        SceneWrite w=scene_begin(put,PC_SCENE_LAYOUT,16);
        memcpy(w.data,layout,64);
        put=scene_finish(w);
    }
    if (n) {
        SceneWrite w=scene_begin(put,PC_SCENE_STREAMS,n+1);
        w.data[0]=mask;
        memcpy(w.data+1,offsets,4*n);
        put=scene_finish(w);
    }
    *tail=end;
    return put;
}

/* Cached resources may contain other state. Only fuse pure code blocks.
 * The direct path receives the shader's words before packet construction. */
uint32_t topspin_scene_program(uint32_t put,uint32_t slot,uint32_t src,uint32_t words,int cached)
{
    if (!enabled || slot>=PC_SCENE_CODE_ROWS || !words || words>PC_SCENE_CODE_ROWS*4+17 ||
        (src&3) || !writable(put,8+4*words,src,4*words)) return 0;
    uint32_t *out=address(put);
    const unsigned remaining=4*(PC_SCENE_CODE_ROWS-slot);
    uint32_t linear[4*PC_SCENE_CODE_ROWS];
    const uint32_t *code=address(src);
    unsigned used=0;
    if (cached) {
        const uint32_t *block=address(src);
        for (unsigned at=0;at<words;) {
            const uint32_t header=block[at++],n=header>>18;
            if ((header&0x3ffff)!=0xb00 || !n || n>32 || (n&3) ||
                n>words-at || n>remaining-used) return 0;
            at+=n;
            used+=n;
        }
        unsigned dst=0;
        for (unsigned at=0;at<words;) {
            const unsigned n=block[at++]>>18;
            memcpy(linear+dst,block+at,4*n);
            dst+=n; at+=n;
        }
        code=linear;
    } else {
        if (words>remaining || (words&3)) return 0;
        used=words;
    }
    const uint32_t id=pc_program_find(code,used);
    if (id) {
        out[0]=pc_scene_marker(PC_SCENE_BIND,2);
        out[1]=slot;
        out[2]=id;
        return put+12;
    }
    SceneWrite w=scene_begin(put,PC_SCENE_PROGRAM,1+used);
    w.data[0]=slot;
    memcpy(w.data+1,code,4*used);
    return scene_finish(w);
}

int topspin_scene_select(uint32_t put,uint32_t slot)
{
    if (!enabled || slot>=PC_SCENE_CODE_ROWS || (put&3) || put<0x80000000u || !valid(put,8)) return 0;
    uint32_t *out=address(put);
    out[0]=pc_scene_marker(PC_SCENE_SELECT,1);
    out[1]=slot;
    return 1;
}

/* A range fits even the smallest six-word allocation. No 256-vertex
 * segmentation or dependency on the current base of the index stream. */
uint32_t topspin_scene_range(uint32_t put,uint32_t primitive,uint32_t first,uint32_t count)
{
    if (!enabled || (put&3) || put<0x80000000u || !valid(put,16) ||
        !primitive || primitive>10 || !count || count>32768 || first>0x1000000u-count) return 0;
    SceneWrite w=scene_begin(put,PC_SCENE_RANGE,3);
    w.data[0]=primitive;
    w.data[1]=first;
    w.data[2]=count;
    return scene_finish(w);
}

/* Strip command framing at the source. The first material form supplies
 * a complete program and sampler dependencies, the other replaces only
 * the four arithmetic tables and leaves the current factors intact. */
uint32_t topspin_scene_surface(uint32_t put,uint32_t source)
{
    if (!enabled || (source&3) || !writable(put,55*4,source,0xe4)) return 0;
    SceneWrite w=scene_begin(put,PC_SCENE_SURFACE,54);
    memcpy(w.data,address(source),32);
    memcpy(w.data+8,address(source+0x28),44*4);
    /* The sampling program at 0xD8 is selected separately. */
    memcpy(w.data+52,address(source+0xdc),2*4);
    return scene_finish(w);
}

uint32_t topspin_scene_layers(uint32_t put,uint32_t source,uint32_t control)
{
    if (!enabled || (source&3) || !writable(put,34*4,source,35*4)) return 0;
    SceneWrite w=scene_begin(put,PC_SCENE_LAYERS,33);
    w.data[0]=control;
    for (unsigned i=0;i<4;++i) memcpy(w.data+1+8*i,address(source+36*i),32);
    return scene_finish(w);
}

uint32_t topspin_scene_tag(uint32_t kind,uint32_t size,uint32_t original)
{
    return enabled ? pc_scene_marker(kind,size) : original;
}

uint32_t topspin_scene_sampler(uint32_t header)
{
    const uint32_t offset=header-0x81b08;
    if (!enabled || offset>192 || (offset&63)) return header;
    return pc_scene_marker(PC_SCENE_SAMPLER+offset/64,4);
}

uint32_t topspin_scene_padding(uint32_t original)
{
    return enabled ? 0 : original;
}

uint32_t topspin_scene_boundary(void)
{
    return enabled ? pc_scene_marker(PC_SCENE_PRIMITIVE,1) : 0x417FC;
}

/* The caller uses its header arithmetic to advance and set flags. Change
 * only the published word and retain its original length and address. */
uint32_t topspin_scene_block(uint32_t word)
{
    unsigned count=(word>>18)&2047;
    return enabled && count && (word&0xe003ffffu)==0x40001818u ?
           pc_scene_marker(PC_SCENE_VERTICES,count) : word;
}

uint32_t topspin_scene_reserve(uint32_t primitive,uint32_t count,uint32_t capacity)
{
    if (!enabled || !pc_scene_valid_draw(primitive,count)) return PC_SCENE_RESERVE;
    const uint32_t words=1+PC_SCENE_FIXED+(count+1)/2;
    return words>PC_SCENE_RESERVE && words*4+0x204<=capacity/2 ? words : PC_SCENE_RESERVE;
}

void topspin_scene_snapshot(PcSceneState *state,uint32_t device,uint32_t shader)
{
    if (!enabled) return;
    *state=current;
    state->shader=shader;
    /* Capture the bindings themselves. The higher-level texture cache
     * may have been bypassed by a direct bind or an unbind. */
    if (valid(0x1bb8d0,12)) {
        memcpy(&state->stride,address(0x1bb8d0),4);
        memcpy(&state->stream,address(0x1bb8d8),4);
    }
    if (valid(device,0xf88)) memcpy(state->texture,address(device+0xf78),16);
}

/* Keep the original allocation bound, even when only a key is emitted. */
uint32_t topspin_scene_texture(uint32_t put,uint32_t stage,uint32_t object,
                               uint32_t offset,uint32_t format,uint32_t size)
{
    const uint32_t words=!object ? 1 : size ? 6 : 2;
    if (!enabled || stage>=4 || (put&3) || put<0x80000000u || !valid(put,4+4*words)) return 0;
    SceneWrite w=scene_begin(put,PC_SCENE_TEXTURE+stage,words);
    w.data[0]=object ? offset : 0;
    if (object) {
        w.data[1]=format;
        if (size) {
            w.data[2]=size;
            w.data[3]=object;
            w.data[4]=w.data[5]=0;
        }
    }
    return scene_finish(w);
}

/* Freeze just the referenced interval of an interleaved stream. The same
 * slot owns the indices and the vertex bytes. Sparse or uncertain spans
 * keep their native indices and use the checked binding at execution. */
static SceneWrite scene_geometry(uint32_t put,uint32_t words,uint32_t indices,
                                 uint32_t count,const PcSceneState *state)
{
    const uint32_t stride=stream_zero.stride;
    if (!delivery || !stream_zero.object || state->stream!=stream_zero.object ||
        state->stride!=stride || !stride || words>=8192) return (SceneWrite){0};
    uint32_t first=UINT16_MAX,last=0;
    const uint8_t *src=address(indices);
    for (unsigned i=0;i<count;++i) {
        uint16_t v;
        memcpy(&v,src+2*i,2);
        if (v<first) first=v;
        if (v>last) last=v;
    }
    const uint32_t n=last-first+1,bytes=n*stride;
    if (n>count*4 || bytes>4*(8192-words)) return (SceneWrite){0};
    uint32_t origin=pc_scene_source(stream_zero.offset);
    const uint64_t start=(uint64_t)origin+first*stride;
    if (start+bytes>UINT32_MAX || !valid(origin,1) ||
        !writable(put,4*(1+words),(uint32_t)start,bytes)) return (SceneWrite){0};
    SceneWrite w=scene_reserve_host(put,PC_SCENE_DRAW,words,3);
    if (!w.slot) { ++geometry_full; return w; }
    uint8_t *dst=(uint8_t *)(w.data+words);
    memcpy(dst,address((uint32_t)start),bytes);
    w.slot->vertices=(PcSceneVertices){dst,origin,first,n,stride,0};
    return w;
}

uint32_t topspin_scene_draw(uint32_t put,uint32_t primitive,uint32_t count,
                            uint32_t indices,const PcSceneState *state,uint32_t reservation)
{
    if (!enabled) return 0;
    if (!pc_scene_valid_draw(primitive,count) || (indices&1) ||
        1+PC_SCENE_FIXED+(count+1)/2>reservation ||
        !writable(put,sizeof(PcSceneDraw)+4+4*((count+1)/2),indices,count*2)) {
        if (!(bypassed++ & 8191u))
            fprintf(stderr,"[PC-SCENE] retained draws=%llu primitive=%u indices=%u\n",
                    (unsigned long long)bypassed,primitive,count);
        return 0;
    }
    const PcSceneDraw draw={primitive,count,*state};
    const uint32_t words=PC_SCENE_FIXED+(count+1)/2;
    SceneWrite w=scene_geometry(put,words,indices,count,state);
    if (!w.slot) w=scene_begin(put,PC_SCENE_DRAW,words);
    memcpy(w.data,&draw,sizeof draw);
    w.data[words-1]=0;
    memcpy(w.data+PC_SCENE_FIXED,address(indices),count*2);
    return scene_finish(w);
}

uint32_t topspin_scene_rows(uint32_t put,uint32_t slot,uint32_t source,uint32_t words,
                            uint32_t caller)
{
    const uint32_t kind=caller==0x74581 ? PC_SCENE_BONE : PC_SCENE_ROWS;
    if (!enabled || !pc_scene_valid_rows(kind,slot,words) || (source&3) ||
        !writable(put,12+words*4,source,words*4)) return 0;
    SceneWrite w=scene_begin(put,kind,words+2);
    w.data[0]=slot;
    w.data[1]=source;
    memcpy(w.data+2,address(source),words*4);
    return scene_finish(w);
}

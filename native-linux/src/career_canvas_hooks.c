/* Generated image-scoped original RUI resize adapter. Own work: djultra64. */
#include "native_video.h"
#include "rui_canvas_profiles.h"
extern void sub_000A7D10_gen(void);
static const TopspinRuiCanvasProfile profile=TOPSPIN_RUI_CAREER_PROFILE;
void sub_000A7D10(void)
{topspin_rui_canvas_resize(&profile,topspin_native_video_selected_size,sub_000A7D10_gen);}

#if TOPSPIN_CAREER_MAP_ROUTES
/* World map projection on the 1280x720 canvas.
 *
 * The title scales each scene root by canvas/640x480 in X and Y but keeps Z at
 * 1, and widens the vertical camera angle by the same height ratio. Both agree
 * on a flat interface. The world map tilts its interface and its camera by 45
 * degrees, so there the missing depth shows as a tilted, shrunken sheet. Scale
 * the depth too and give the camera its authored angle again. Flat scenes stay
 * where they were. One change without the other moves every scene, so a camera
 * is only corrected under a root that was. */
#include "rui_font_profiles.h"
#include <math.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern _Thread_local uint32_t g_ecx,g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern void __real_sub_0012A608(void);
extern void __real_sub_000CB2E0(void);
extern void __real_sub_000C0F20(void);

/* Return addresses of the scene root scaling and of the scene camera. */
#define ROOT_SCALE_RETURN 0x0009d072u
#define CAMERA_RETURN     0x000c4739u

/* The map fades in from a black sheet drawn in its own tilted plane. The sheet
 * is exactly as large as the authored view, and the map camera looks a little
 * above its centre, so about one line of 720 (three of 2160) stays bright at
 * the top. A television hid it. Draw that sheet slightly larger. */
#define NODE_DRAW_RETURN  0x000a14bau
#define UNTEXTURED_NODE   0x001da508u
#define SHEET_GROWTH      1.02f
static const char sheet_name[]="IntroAlpha";

/* Same renderer and manager as the text of this image. */
static const TopspinRuiFontProfile ui=TOPSPIN_RUI_FONT_CAREER_PROFILE;

enum { MAP_SCALE, MAP_FOV, MAP_SHEET, MAP_HOOKS };
enum {
    MAP_HIT,
    MAP_OTHER,          /* another caller: never touched, not a reject */
    MAP_OFF,            /* TOPSPIN_CAREER_MAP=0 */
    MAP_STACK,          /* unmapped or unaligned arguments */
    MAP_VIDEO,          /* native 1280x720 output not owned */
    MAP_CANVAS,         /* active canvas is not 1280x720 */
    MAP_VALUES,         /* unexpected root scale */
    MAP_RENDERER,       /* receiver or its class */
    MAP_CLIP,           /* near and far clip distances */
    MAP_ANGLE,          /* vertical angle outside (0, pi) */
    MAP_UNPAIRED,       /* the scene root of this call was not corrected */
    MAP_ALIAS,          /* matrix shared with an object the draw can change */
    MAP_OUTCOMES
};
static const char *const hook_names[MAP_HOOKS]={"scale","fov","sheet"};
static const char *const outcome_names[MAP_OUTCOMES]={
    "hit","other","off","stack","video","canvas","values","renderer","clip","angle","unpaired","alias"};
static atomic_uint calls[MAP_HOOKS],counts[MAP_HOOKS][MAP_OUTCOMES];

/* The title draws the camera inside the draw of its scene root. */
static _Thread_local int root_scaled;

/* Diagnostic only, not a player setting: 0 keeps both original calls. */
static int map_enabled(void)
{
    const char *value=getenv("TOPSPIN_CAREER_MAP");
    return !(value && !strcmp(value,"0"));
}

static int guest_words(uint32_t at,void *out,uint32_t count)
{
    if(at<0x10000u || (at&3u) || (uint64_t)at+count*4u>0x4000000u)return 0;
    memcpy(out,(const void*)((uintptr_t)g_xbox_mem_offset+at),count*4u);
    return 1;
}

static void put_float(uint32_t at,float value)
{
    memcpy((void*)((uintptr_t)g_xbox_mem_offset+at),&value,4);
}

static int map_canvas(void)
{
    uint32_t size[2],manager,canvas[2];
    if(!topspin_native_video_selected_size(profile.label,size)
       || size[0]!=1280u || size[1]!=720u)return MAP_VIDEO;
    if(!guest_words(profile.manager_global,&manager,1)
       || manager>0x4000000u-0x1428u || !guest_words(manager+0x1420u,canvas,2)
       || canvas[0]!=1280u || canvas[1]!=720u)return MAP_CANVAS;
    return MAP_HIT;
}

/* One line for the first call of a hook and for the first reject of each kind,
 * then one each time the calls from the expected place double. */
static void map_count(int hook,int outcome)
{
    if(!atomic_fetch_add_explicit(&calls[hook],1,memory_order_relaxed))
        fprintf(stderr,"[CAREER-MAP] hook=%s routed=1 enabled=%d\n",hook_names[hook],map_enabled());
    const unsigned before=atomic_fetch_add_explicit(&counts[hook][outcome],1,memory_order_relaxed);
    if(outcome==MAP_OTHER)return;
    unsigned n[MAP_OUTCOMES],site=0;
    for(int i=0;i<MAP_OUTCOMES;i++) {
        n[i]=atomic_load_explicit(&counts[hook][i],memory_order_relaxed);
        if(i!=MAP_OTHER)site+=n[i];
    }
    const int first_reject=!before && outcome!=MAP_HIT;
    if(!first_reject && (site<64u || (site&(site-1u))))return;
    fprintf(stderr,"[CAREER-MAP] hook=%s calls=%u hits=%u rejects=%u off=%u stack=%u video=%u canvas=%u values=%u renderer=%u clip=%u angle=%u unpaired=%u alias=%u other_callers=%u first_reject=%s\n",
            hook_names[hook],site,n[MAP_HIT],site-n[MAP_HIT],n[MAP_OFF],n[MAP_STACK],n[MAP_VIDEO],
            n[MAP_CANVAS],n[MAP_VALUES],n[MAP_RENDERER],n[MAP_CLIP],n[MAP_ANGLE],n[MAP_UNPAIRED],
            n[MAP_ALIAS],n[MAP_OTHER],first_reject?outcome_names[outcome]:"-");
}

static int near_to(float value,float expected)
{
    return isfinite(value) && fabsf(value-expected)<=0.00001f;
}

/* Entry stack: return, matrix, X, Y, Z. */
static int scale_root(void)
{
    uint32_t caller,entry=g_esp;
    float scale[3],after[3];
    if(!guest_words(entry,&caller,1))return MAP_STACK;
    if(caller!=ROOT_SCALE_RETURN)return MAP_OTHER;
    if(!map_enabled())return MAP_OFF;
    if(!guest_words(entry+8u,scale,3))return MAP_STACK;
    const int canvas=map_canvas();
    if(canvas!=MAP_HIT)return canvas;
    /* The title multiplies by a rounded 1/480, so Y is one step above 1.5. */
    if(!near_to(scale[0],2.f) || !near_to(scale[1],1.5f) || !near_to(scale[2],1.f))
        return MAP_VALUES;
    put_float(entry+0x10u,scale[1]);
    static atomic_flag shown=ATOMIC_FLAG_INIT;
    if(!atomic_flag_test_and_set_explicit(&shown,memory_order_relaxed)
       && guest_words(entry+8u,after,3))
        fprintf(stderr,"[CAREER-MAP] hook=scale first_hit canvas=1280x720 scale=%.7f/%.7f/%.7f -> %.7f/%.7f/%.7f\n",
                (double)scale[0],(double)scale[1],(double)scale[2],
                (double)after[0],(double)after[1],(double)after[2]);
    return MAP_HIT;
}

/* Entry stack: return, aspect, vertical angle, near clip, far clip. */
static int camera_angle(void)
{
    uint32_t caller,renderer,renderer_class,entry=g_esp;
    float view[4],after[4];
    if(!guest_words(entry,&caller,1))return MAP_STACK;
    if(caller!=CAMERA_RETURN)return MAP_OTHER;
    if(!map_enabled())return MAP_OFF;
    if(!guest_words(entry+4u,view,4))return MAP_STACK;
    const int canvas=map_canvas();
    if(canvas!=MAP_HIT)return canvas;
    if(!guest_words(ui.renderer_global,&renderer,1) || renderer!=g_ecx
       || !guest_words(renderer,&renderer_class,1) || renderer_class!=ui.renderer_class)
        return MAP_RENDERER;
    if(!isfinite(view[2]) || !isfinite(view[3]) || view[2]<=0.f || view[2]>=view[3])
        return MAP_CLIP;
    if(!isfinite(view[1]) || view[1]<=0.f || (double)view[1]>=3.14159265358979323846)
        return MAP_ANGLE;
    if(!root_scaled)return MAP_UNPAIRED;
    put_float(entry+8u,(float)(2.0*atan(tan(view[1]*0.5)*480.0/720.0)));
    static atomic_flag shown=ATOMIC_FLAG_INIT;
    if(!atomic_flag_test_and_set_explicit(&shown,memory_order_relaxed)
       && guest_words(entry+4u,after,4))
        fprintf(stderr,"[CAREER-MAP] hook=fov first_hit canvas=1280x720 aspect=%.4f -> %.4f angle=%.4f -> %.4f near=%g far=%g\n",
                (double)view[0],(double)after[0],(double)view[1],(double)after[1],
                (double)after[2],(double)after[3]);
    return MAP_HIT;
}

static int overlaps(uint32_t a,uint32_t a_size,uint32_t b,uint32_t b_size)
{
    return (uint64_t)a+a_size>b && (uint64_t)b+b_size>a;
}

static int is_sheet(uint32_t node)
{
    uint32_t name;
    if(!guest_words(node+8u,&name,1) || name<0x10000u
       || (uint64_t)name+sizeof sheet_name>0x4000000u)return 0;
    return !memcmp((const void*)((uintptr_t)g_xbox_mem_offset+name),sheet_name,sizeof sheet_name);
}

/* Entry: node in ECX; stack: return, model matrix. */
static int grow_sheet(uint32_t *matrix,float model[16])
{
    uint32_t args[2],node_class,renderer,renderer_class;
    const uint32_t entry=g_esp,node=g_ecx;
    if(!guest_words(entry,args,2))return MAP_STACK;
    if(args[0]!=NODE_DRAW_RETURN || !guest_words(node,&node_class,1)
       || node_class!=UNTEXTURED_NODE || !is_sheet(node))return MAP_OTHER;
    if(!map_enabled())return MAP_OFF;
    if(!guest_words(args[1],model,16))return MAP_STACK;
    const int canvas=map_canvas();
    if(canvas!=MAP_HIT)return canvas;
    if(!root_scaled)return MAP_UNPAIRED;
    if(!guest_words(ui.renderer_global,&renderer,1) || !guest_words(renderer,&renderer_class,1)
       || renderer_class!=ui.renderer_class)return MAP_RENDERER;
    if(overlaps(args[1],64u,renderer,0xf64u) || overlaps(args[1],64u,node,0x20u)
       || overlaps(args[1],64u,entry,8u))return MAP_ALIAS;
    for(int i=0;i<16;i++)if(!isfinite(model[i]))return MAP_VALUES;
    *matrix=args[1];
    static atomic_flag shown=ATOMIC_FLAG_INIT;
    if(!atomic_flag_test_and_set_explicit(&shown,memory_order_relaxed))
        fprintf(stderr,"[CAREER-MAP] hook=sheet first_hit growth=%.2f x_row=%g/%g/%g y_row=%g/%g/%g origin=%g/%g/%g\n",
                (double)SHEET_GROWTH,(double)model[0],(double)model[1],(double)model[2],
                (double)model[4],(double)model[5],(double)model[6],
                (double)model[12],(double)model[13],(double)model[14]);
    return MAP_HIT;
}

void __wrap_sub_0012A608(void)
{
    const int outcome=scale_root();
    if(outcome!=MAP_OTHER)root_scaled=outcome==MAP_HIT;
    map_count(MAP_SCALE,outcome);
    __real_sub_0012A608();
}

void __wrap_sub_000CB2E0(void)
{
    map_count(MAP_FOV,camera_angle());
    __real_sub_000CB2E0();
}

/* The matrix may belong to the parent node: the renderer copies it during the
 * call, so the original values go back afterwards. */
void __wrap_sub_000C0F20(void)
{
    uint32_t matrix=0;
    float model[16];
    const int outcome=grow_sheet(&matrix,model);
    map_count(MAP_SHEET,outcome);
    if(outcome!=MAP_HIT) {
        __real_sub_000C0F20();
        return;
    }
    for(uint32_t i=0;i<7u;i++)
        if(i!=3u)put_float(matrix+i*4u,model[i]*SHEET_GROWTH);
    __real_sub_000C0F20();
    for(uint32_t i=0;i<7u;i++)
        if(i!=3u)put_float(matrix+i*4u,model[i]);
}
#endif

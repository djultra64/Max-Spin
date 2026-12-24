/* Shared body-verified original Font2d model adjustment. Own work: djultra64.
 * Profiles bind exact original classes/globals, never infer another image.
 * Menu keeps its delivered standalone implementation for manual evidence. */
#include "rui_font_aspect.h"
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include <stdatomic.h>
extern _Thread_local uint32_t g_ecx,g_esp;
extern ptrdiff_t g_xbox_mem_offset;
static int range(uint32_t p,uint32_t n)
{return p>=0x10000u&&(uint64_t)p+n<=0x4000000u;}
static int read_words(uint32_t p,void*out,uint32_t n)
{if(!range(p,n))return 0;memcpy(out,(void*)((uintptr_t)g_xbox_mem_offset+p),n);return 1;}
static int overlap(uint32_t a,uint32_t an,uint32_t b,uint32_t bn)
{return (uint64_t)a+an>b&&(uint64_t)b+bn>a;}
/* Career only: also corrects text tilted about X. Declared by its adapter. */
void topspin_rui_font_aspect_tilted(const TopspinRuiFontProfile*,TopspinFontVideoSelectedSize,void(*original)(void));
enum { FONT_FLAT,FONT_TILTED,FONT_VIDEO,FONT_RECEIVER,FONT_CANVAS,FONT_ALIAS,FONT_BASIS,FONT_PROJECTION,FONT_OUTCOMES };
/* Rows of a model turned about X by less than a right angle, as the Career
 * world map does. X stays aligned, Y and Z stay orthogonal and right handed,
 * and the row lengths keep the 4/3 of the wide canvas, within a thousandth: the
 * region title has an authored width of 1.0001. With the depth of that
 * scene unscaled Y and Z are not orthogonal, so its text stays untouched. */
static int tilted_basis(const float v[16],double*ratio,double*cosine)
{
 const double y=sqrt((double)v[5]*v[5]+(double)v[6]*v[6]);
 const double z=sqrt((double)v[9]*v[9]+(double)v[10]*v[10]);
 if(v[0]<=0.f||v[5]<=0.f||v[10]<=0.f||!(y>0.)||!(z>0.))return 0;
 *ratio=v[0]/y;*cosine=((double)v[5]*v[9]+(double)v[6]*v[10])/(y*z);
 return (double)v[5]*v[10]-(double)v[6]*v[9]>0.
    &&fabs(*cosine)<=0.0001&&fabs(*ratio-4./3.)<=0.001;
}
static int selected_model(const TopspinRuiFontProfile*p,TopspinFontVideoSelectedSize selected,int tilt,uint32_t *matrix,float value[16])
{
 uint32_t dimensions[2],args[3],shader,renderer,renderer_class,manager,canvas[2];
 float projection[16];
 const char*gate=getenv("TOPSPIN_RUI_FONT_ASPECT");
 if((gate&&strcmp(gate,"1"))||!selected(p->label,dimensions)
    ||dimensions[0]!=1280u||dimensions[1]!=720u)return FONT_VIDEO;
 if(!read_words(g_esp,args,sizeof args)||!read_words(g_ecx,&shader,4)
    ||shader!=p->font_class||!read_words(p->renderer_global,&renderer,4)
    ||!read_words(renderer,&renderer_class,4)||renderer_class!=p->renderer_class)return FONT_RECEIVER;
 if(!read_words(p->manager_global,&manager,4)||!range(manager,0x145cu)
    ||!read_words(manager+0x1420u,canvas,sizeof canvas)
    ||canvas[0]!=1280u||canvas[1]!=720u)return FONT_CANVAS;
 if(!range(renderer,0xf64u)
    ||!read_words(renderer+0x90u,projection,sizeof projection)
    ||!read_words(args[2],value,64))return FONT_ALIAS;
 /* This original input is borrowed, then restored after the shader copies it.
  * Reject aliasing with objects/ABI arguments which the original can mutate. */
 if(overlap(args[2],64,renderer,0xf64u)||overlap(args[2],64,manager,0x145cu)
    ||overlap(args[2],64,g_ecx,0x18u)||overlap(args[2],64,g_esp,12u))return FONT_ALIAS;
 for(unsigned i=0;i<16;i++)if(!isfinite(value[i])||!isfinite(projection[i]))return FONT_BASIS;
 /* The proven Font2d route is axis-aligned. Preserve rotated/sheared models
  * until their local basis and intended placement have separate evidence. */
 const unsigned zero[]={1,2,3,4,7,8,11};
 for(unsigned i=0;i<sizeof zero/sizeof zero[0];i++)if(fabsf(value[zero[i]])>0.00001f)return FONT_BASIS;
 const int turned=fabsf(value[6])>0.00001f||fabsf(value[9])>0.00001f;
 if(value[15]!=1.f||(turned&&!tilt))return FONT_BASIS;
 if(turned){
  double ratio=0,cosine=0;
  const int accepted=tilted_basis(value,&ratio,&cosine);
  static atomic_flag shown[2]={ATOMIC_FLAG_INIT,ATOMIC_FLAG_INIT};
  if(!atomic_flag_test_and_set_explicit(&shown[accepted],memory_order_relaxed))
   fprintf(stderr,"[%s-MAP] hook=font first_%s x_row=%g y_row=%g/%g z_row=%g/%g x_to_y=%.4f yz_cosine=%.4f\n",
    p->label,accepted?"tilted":"turned_reject",(double)value[0],(double)value[5],(double)value[6],
    (double)value[9],(double)value[10],ratio,cosine);
  if(!accepted)return FONT_BASIS;
 }else if(value[0]<=0.f||value[5]<=0.f||value[10]<=0.f
    ||fabsf(value[0]/value[5]-4.f/3.f)>0.0001f)return FONT_BASIS;
 if(projection[0]<=0.f||projection[5]<=0.f
    ||fabsf(projection[0]/projection[5]-9.f/16.f)>0.0001f)return FONT_PROJECTION;
 *matrix=args[2];return turned?FONT_TILTED:FONT_FLAT;
}
/* Career only. First text, first reject of each kind, then each doubling. */
static void font_count(const char*label,int outcome)
{
 static const char*const names[FONT_OUTCOMES]={"flat","tilted","video","receiver","canvas","alias","basis","projection"};
 static atomic_uint counts[FONT_OUTCOMES];
 const unsigned before=atomic_fetch_add_explicit(&counts[outcome],1,memory_order_relaxed);
 unsigned n[FONT_OUTCOMES],calls=0;
 for(int i=0;i<FONT_OUTCOMES;i++)calls+=n[i]=atomic_load_explicit(&counts[i],memory_order_relaxed);
 if(before&&(calls<64u||(calls&(calls-1u))))return;
 fprintf(stderr,"[%s-MAP] hook=font calls=%u hits=%u flat=%u tilted=%u rejects=%u video=%u receiver=%u canvas=%u alias=%u basis=%u projection=%u first=%s\n",
  label,calls,n[FONT_FLAT]+n[FONT_TILTED],n[FONT_FLAT],n[FONT_TILTED],calls-n[FONT_FLAT]-n[FONT_TILTED],
  n[FONT_VIDEO],n[FONT_RECEIVER],n[FONT_CANVAS],n[FONT_ALIAS],n[FONT_BASIS],n[FONT_PROJECTION],before?"-":names[outcome]);
}
static void font_aspect(const TopspinRuiFontProfile*p,TopspinFontVideoSelectedSize selected,int tilt,void(*original)(void))
{
 uint32_t matrix=0;float model[16];
 const int outcome=selected_model(p,selected,tilt,&matrix,model);
 const int applied=outcome==FONT_FLAT||outcome==FONT_TILTED;
 if(tilt)font_count(p->label,outcome);
 if(applied){float x=model[0]*.75f;memcpy((void*)((uintptr_t)g_xbox_mem_offset+matrix),&x,4);}
 original();
 if(applied){
  static unsigned logs;
  memcpy((void*)((uintptr_t)g_xbox_mem_offset+matrix),model,4);
  const char*trace=getenv("TOPSPIN_VIDEO_TRACE");
  if(trace&&!strcmp(trace,"1")&&logs++<4)
   fprintf(stderr,"[%s-RUI-FONT-ASPECT] original_scale=%g/%g requested_scale=%g/%g anchors_preserved=1\n",
    p->label,(double)model[0],(double)model[5],(double)(model[0]*.75f),(double)model[5]);
 }
}
void topspin_rui_font_aspect(const TopspinRuiFontProfile*p,TopspinFontVideoSelectedSize selected,void(*original)(void))
{font_aspect(p,selected,0,original);}
void topspin_rui_font_aspect_tilted(const TopspinRuiFontProfile*p,TopspinFontVideoSelectedSize selected,void(*original)(void))
{font_aspect(p,selected,1,original);}

/* Native guest raster preferences. Own work: djultra64. */
#include "render_config.h"
#include "canvas_limits.h"
#include "sprite_ui_admission.h"
#include "d3d/d3d8_sprite_xbr.h"
#include "d3d/d3d8_present.h"
#include "d3d/d3d8_vk_rt.h"
#include "d3d/pc_vulkan.h"
#include "kernel/pc_between_options.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned output_width=1280,output_height=720;
static unsigned active_height=720;
static unsigned available_modes,requested_factor=1;
static TopspinCinematicFps cinematic_fps;
TopspinCinematicFps topspin_render_cinematic_fps(void){return cinematic_fps;}
static TopspinInterpolation interpolation;
TopspinInterpolation topspin_render_interpolation(void){return interpolation;}
static TopspinGraphicsAA running_aa=TOPSPIN_AA_GUEST;
static int known_height(const char *text,unsigned *height)
{
 static const unsigned heights[]={TOPSPIN_RESOLUTION_HEIGHTS};
 if(!text)return 0;
 for(unsigned i=0;i<sizeof heights/sizeof heights[0];i++){
  char value[16];snprintf(value,sizeof value,"%u",heights[i]);
  if(!strcmp(text,value)){*height=heights[i];return 1;}
 }
 return 0;
}
static int implemented(const TopspinGraphicsSettings *s)
{return s && topspin_graphics_settings_validate(s,NULL,0) && (s->aa==TOPSPIN_AA_GUEST || s->aa==TOPSPIN_AA_SSAA2X2)
 && s->filter2d<TOPSPIN_FILTER_COUNT && s->frame_cap==60;}
int topspin_render_graphics_ready(const TopspinGraphicsSettings *s,void *unused)
{
 uint32_t w,h;(void)unused;
 if(!implemented(s)||!d3d8_vk_raster_limits(&w,&h))return 0;
 if(s->filter2d!=TOPSPIN_FILTER_ORIGINAL&&(!sxui_available()||!d3d8_vk_sprite_filter_supported()))return 0;
 /* Include the menu's guest AA1 horizontal backing in the size contract.
  * This does not promise all scene targets fit the separate RT byte budget. */
 unsigned factor=s->aa==TOPSPIN_AA_SSAA2X2?2u:1u;
 return topspin_canvas_supported(w,h,s->resolution_height,factor)
     && (available_modes&topspin_canvas_bit(s->resolution_height))
     && (available_modes&topspin_canvas_bit(s->resolution_height*factor));
}
unsigned topspin_render_active_height(void){return active_height;}
int topspin_render_fit(const PcVkRasterCaps *caps,uint32_t *width,uint32_t *height)
{
 uint32_t mw=caps->max_width,mh=caps->max_height;
 unsigned long long mib=(unsigned long long)(caps->target_budget>>20);
 unsigned factor=requested_factor;
 unsigned lines=output_height*requested_factor;
 TopspinCanvasMeasurement sample;
 available_modes=topspin_canvas_measure_modes(caps,lines,&sample);
 fprintf(stderr,"[RENDER-CONFIG] requested_lines=%u admission=%s color_bytes=%llu depth_bytes=%llu wide_color_bytes=%llu wide_depth_bytes=%llu budget_bytes=%llu\n",
         lines,(available_modes&topspin_canvas_bit(lines)) && !(available_modes&topspin_canvas_bit(output_height))?"base":sample.result,
         (unsigned long long)sample.color,(unsigned long long)sample.depth,
         (unsigned long long)sample.wide_color,(unsigned long long)sample.wide_depth,
         (unsigned long long)topspin_canvas_budget(caps,lines));
 if(!topspin_canvas_fit(available_modes,output_height,&factor,width,height)){
  fprintf(stderr,"[RENDER-CONFIG] Admission limit %ux%u, %llu MiB. Cannot fit the 720p render targets including 2560x720 attachments.\n",mw,mh,mib);
  return 0;
 }
 active_height=*height/factor;
 running_aa=factor==2?TOPSPIN_AA_SSAA2X2:TOPSPIN_AA_GUEST;
 fprintf(stderr,"[RENDER-CONFIG] requested=%up/%s effective=%up/%s raster=%ux%u wide=%ux%u budget_bytes=%llu modes=0x%x\n",
         output_height,requested_factor==2?"ssaa2x2":"guest",active_height,factor==2?"ssaa2x2":"guest",
         *width,*height,*width*2u,*height,(unsigned long long)topspin_canvas_budget(caps,*height),available_modes);
 if(active_height!=output_height||factor!=requested_factor)
  fprintf(stderr,"[RENDER-CONFIG] Admission limit %ux%u, %llu MiB for requested raster. Requested %up x%u, using %up x%u. Output remains %ux%u.\n",
          mw,mh,(unsigned long long)(topspin_canvas_budget(caps,lines)>>20),output_height,requested_factor,active_height,factor,output_width,output_height);
 return 1;
}
TopspinGraphicsAA topspin_render_antialiasing(void){return running_aa;}
void topspin_render_output_size(unsigned *width,unsigned *height)
{if(width)*width=output_width;if(height)*height=output_height;}
int topspin_configure_render_scale(void)
{
 const char *session_height=getenv("TOPSPIN_SESSION_INTERNAL_HEIGHT");
 const char *explicit_height=getenv("TOPSPIN_INTERNAL_HEIGHT");
 const char *legacy=getenv("TOPSPIN_RENDER_SCALE");
 const char *preference_path=getenv("TOPSPIN_GRAPHICS_INI");
 const char *ini=getenv("TOPSPIN_SESSION_RENDER_INI");
 if(!ini)ini=preference_path;
 unsigned height=720,scale=1;int old_host_only=0,loaded_preferences=0;
 TopspinGraphicsSettings saved;topspin_graphics_settings_defaults(&saved);
 if(ini&&*ini){
  char error[256]={0};TopspinGraphicsSettings loaded;
  if(topspin_graphics_settings_load(ini,&loaded,error,sizeof error)){saved=loaded;loaded_preferences=1;}
  else {
   saved.interpolation=TOPSPIN_INTERPOLATION_PAN;
   fprintf(stderr,"[RENDER-CONFIG] graphics.ini unavailable or invalid. Using 720p and pan only (%s)\n",error);
  }
 }
 height=saved.resolution_height;

 if(session_height){
  /* Immutable persistent-owner size. Menu preference commits affect the next
   * supervisor session, never a later child in the same visible window. */
  if(!known_height(session_height,&height)){
   fputs("[RENDER-CONFIG] invalid TOPSPIN_SESSION_INTERNAL_HEIGHT\n",stderr);return 0;
  }
 }else if(explicit_height){
  if(!known_height(explicit_height,&height)){
   fputs("[RENDER-CONFIG] invalid TOPSPIN_INTERNAL_HEIGHT: expected720,900,1080,1440,1800 or2160\n",stderr);return 0;
  }
 }else if(!loaded_preferences&&!(preference_path&&*preference_path)&&legacy){
  if(legacy[0]<'1'||legacy[0]>'4'||legacy[1]){
   fputs("[RENDER-CONFIG] invalid TOPSPIN_RENDER_SCALE: expected1..4\n",stderr);return 0;
  }
  scale=(unsigned)(legacy[0]-'0');old_host_only=1;
 }
 saved.resolution_height=height;
 /* An older preference or a pinned session height can make a valid pair
  * impractical. Resolve once at startup without editing the user's INI or
  * advertising the unsupported pair in the graphics menu. */
 if(saved.frame_cap!=60){
  fprintf(stderr,"[RENDER-CONFIG] Unsupported frame cap %u. Using 60 FPS for this session.\n",saved.frame_cap);
  saved.frame_cap=60;
 }
 if(saved.aa!=TOPSPIN_AA_GUEST && saved.aa!=TOPSPIN_AA_SSAA2X2){
  fprintf(stderr,"[RENDER-CONFIG] Unsupported antialiasing at %up. Using the game's AA for this session.\n",height);
  saved.aa=TOPSPIN_AA_GUEST;
 }
 if(!implemented(&saved))return 0;
 if(!d3d8_vk_set_sprite_filter(saved.filter2d==TOPSPIN_FILTER_SUPERXBR4X?4:saved.filter2d==TOPSPIN_FILTER_SUPERXBR2X?2:1))return 0;
 unsigned multiplier=saved.aa==TOPSPIN_AA_SSAA2X2?2u:1u;
 /* Game also selects a 640x480 two-sample pass (5120 bytes per row).
  * It needs the same final line count as the main scene, even when the
  * first allocation is inferred from just part of the camera's clip. */
 if(!old_host_only && !pc_vk_set_raster(topspin_graphics_resolution_width(height)*multiplier,
                                        height*multiplier,640,480)){
  fputs("[RENDER-CONFIG] raster configuration rejected; device must not exist yet\n",stderr);return 0;
 }
 if(setenv("RECOMP_VIDEO_WIDESCREEN","1",1)||setenv("RECOMP_VIDEO_MODE","720p",1)||
    setenv("RECOMP_LANGUAGE",topspin_graphics_language_code(saved.language),1)){
  perror("[RENDER-CONFIG] video settings");return 0;
 }
 /* The variable wins over the saved choice, also to turn it off. */
 const int override=getenv("TOPSPIN_INTERP")!=NULL;
 if(!override&&saved.interpolation!=TOPSPIN_INTERPOLATION_OFF&&
    setenv("TOPSPIN_INTERP",saved.interpolation==TOPSPIN_INTERPOLATION_PAN?"pan":"1",0)){
  perror("[RENDER-CONFIG] interpolation");return 0;
 }
 d3d8_present_enable_scaling(1);d3d8_present_set_render_scale(scale);
 d3d8_present_set_canvas_aspect(0,0);d3d8_present_set_aspect(1,16,9);
 /* Preserve AF quality default; explicit diagnostic0 remains available. */
 if(!getenv("RECOMP_MAX_ANISOTROPY")&&setenv("RECOMP_MAX_ANISOTROPY","1",1)){
  perror("[RENDER-CONFIG] texture quality");return 0;
 }
 output_width=old_host_only?1280u*scale:height/9u*16u;
 output_height=old_host_only?720u*scale:height;
 active_height=output_height;
 available_modes=0;
 requested_factor=multiplier;
 running_aa=saved.aa;
 cinematic_fps=saved.cinematic_fps;
 const PcBetweenOptions request=pc_between_requested();
 interpolation=request.mode==2?TOPSPIN_INTERPOLATION_ON:request.mode==1?TOPSPIN_INTERPOLATION_PAN:TOPSPIN_INTERPOLATION_OFF;
 fprintf(stderr,"[RENDER-CONFIG] interpolation=%s source=%s replays=%d\n",
         request.mode==2?"on":request.mode==1?"pan":"off",override?"env":loaded_preferences?"ini":"default",request.replays);
 const char *source=session_height?"session":explicit_height||old_host_only?"env":loaded_preferences?"ini":"default";
 fprintf(stderr,"[RENDER-CONFIG] source=%s AA=%s; requested canvas raster %ux%u before presentation resolve\n",source,running_aa==TOPSPIN_AA_SSAA2X2?"SSAA2x2":"guest",output_width*multiplier,output_height*multiplier);
 fprintf(stderr,"[RENDER-CONFIG] title720p widescreen; requested internal/output %ux%u; %s; requires process restart\n",output_width,output_height,old_host_only?"legacy host-only scale, guest RT unchanged":"real guest RGBA raster density");
 return 1;
}

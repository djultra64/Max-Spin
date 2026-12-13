/* Real owner startup/ready protocol, with display calls replaced. djultra64. */
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "graphics_settings.h"
static int window_token,display_token,xlib_token;
static bool sync_ok,create_ok=true,size_ok=true;
static Sint64 window_id=123;
static void *native_display=&display_token;
static unsigned sync_calls;
static TopspinWindowMode mode=TOPSPIN_WINDOW_FULLSCREEN;
TopspinWindowMode topspin_graphics_session_window_mode(void){return mode;}
static bool metadata(const char*a,const char*b,const char*c){(void)a;(void)b;(void)c;return true;}
static bool hint(const char*a,const char*b,SDL_HintPriority c){(void)a;(void)b;(void)c;return true;}
static bool init(SDL_InitFlags f){(void)f;return true;}
static const char *driver(void){return "x11";}
static const char *error_text(void){return "";}
static SDL_DisplayID primary(void){return 1;}
static bool bounds(SDL_DisplayID id,SDL_Rect *r){(void)id;*r=(SDL_Rect){0,0,3840,2160};return true;}
static SDL_Window *create(const char*t,int w,int h,SDL_WindowFlags flags)
{(void)t;assert(w==3712&&h==2088);assert(!!(flags&SDL_WINDOW_FULLSCREEN)==(mode==TOPSPIN_WINDOW_FULLSCREEN));return create_ok?(SDL_Window*)&window_token:NULL;}
static bool sync_window(SDL_Window*w){assert(w);sync_calls++;return sync_ok;}
static bool aspect(SDL_Window*w,float a,float b){(void)w;(void)a;(void)b;return true;}
static SDL_PropertiesID properties(SDL_Window*w){assert(w);return 1;}
static Sint64 number(SDL_PropertiesID p,const char*n,Sint64 d){(void)p;(void)n;(void)d;return window_id;}
static void *pointer(SDL_PropertiesID p,const char*n,void*d){(void)p;(void)n;(void)d;return native_display;}
static bool pixels(SDL_Window*w,int *x,int*y){assert(w);*x=3840;*y=2160;return size_ok;}
static bool raise_window(SDL_Window*w){assert(w);return true;}
static int select_input(void*d,unsigned long id,long mask){assert(d==&display_token&&id==123&&mask);return 0;}
static int x_sync(void*d,int discard){assert(d==&display_token&&!discard);return 0;}
static void *open_xlib(const char*p,int flags){(void)flags;assert(!strcmp(p,"libX11.so.6"));return &xlib_token;}
static void *symbol(void*lib,const char*n){assert(lib==&xlib_token);return !strcmp(n,"XSelectInput")?(void*)select_input:!strcmp(n,"XSync")?(void*)x_sync:NULL;}
#define SDL_SetAppMetadata metadata
#define SDL_SetHintWithPriority hint
#define SDL_Init init
#define SDL_GetCurrentVideoDriver driver
#define SDL_GetError error_text
#define SDL_GetPrimaryDisplay primary
#define SDL_GetDisplayUsableBounds bounds
#define SDL_CreateWindow create
#define SDL_SyncWindow sync_window
#define SDL_SetWindowAspectRatio aspect
#define SDL_GetWindowProperties properties
#define SDL_GetNumberProperty number
#define SDL_GetPointerProperty pointer
#define SDL_GetWindowSizeInPixels pixels
#define SDL_RaiseWindow raise_window
#define dlopen open_xlib
#define dlsym symbol
#define main unused_owner_entry
#include "../native-linux/src/window_host_sdl.c"
#undef main
static void no_stop(void*u){(void)u;}
static int no_events(void*u){(void)u;return 1;}
static void no_delay(void*u){(void)u;}
int main(void)
{
 setenv("TOPSPIN_WINDOW_WIDTH","3840",1);setenv("TOPSPIN_WINDOW_HEIGHT","2160",1);
 /* A compositor timeout must still produce the actual native ready record. */
 int control[2],ready[2];assert(!pipe(control)&&!pipe(ready));assert(write(control[1],"Q",1)==1);
 Owner owner={0};TopspinWindowHostOps ops={&owner,start,no_events,no_delay,no_stop};
 assert(topspin_window_host_run(&ops,control[0],ready[1])==0);
 close(ready[1]);char record[256]={0};assert(read(ready[0],record,sizeof record-1)>0);
 assert(!strcmp(record,"{\"protocol\":1,\"window\":123,\"driver\":\"x11\",\"width\":3840,\"height\":2160}\n"));
 close(control[0]);close(control[1]);close(ready[0]);close(ready[1]);
 TopspinWindowInfo info={0};sync_ok=true;assert(start(&owner,&info));
 sync_ok=false;size_ok=false;assert(!start(&owner,&info));size_ok=true;
 window_id=0;assert(!start(&owner,&info));window_id=123;
 native_display=NULL;assert(!start(&owner,&info));native_display=&display_token;
 create_ok=false;unsigned before=sync_calls;assert(!start(&owner,&info)&&sync_calls==before);create_ok=true;
 mode=TOPSPIN_WINDOW_WINDOWED;before=sync_calls;assert(start(&owner,&info)&&sync_calls==before);
 puts("PASS fullscreen timeout retains validated native ready protocol; invalid window/size/display still fail; no real display or game");
 return 0;
}

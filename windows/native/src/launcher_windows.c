/* Persistent native window + exact original launch-page supervisor.
 * Own work: djultra64. No original game data is embedded. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <wchar.h>
#include <string.h>
#include "graphics_settings.h"
#include "image_handoff.h"
#include "page_io_windows.h"
#include "window_geometry.h"
#include "display_dpi.h"
#include "ui_layout_windows.h"
#include "character_launcher.h"
#include "character_command.h"
#include "portable_paths.h"
#include "session_log.h"
#include "session_picture.h"
#ifndef MAXSPIN_VERSION /* CMake sets the release number. */
#define MAXSPIN_VERSION "development"
#endif
/* A worker that ignores the closed window is ended after this long. */
#define WORKER_CLOSE_MS 10000u
static HWND window;static HANDLE quit_event;static int closing,managed;
static ULONGLONG close_deadline; /* Set once, when the window is closed. */
static const wchar_t*keys[]={L"boot",L"menu",L"game",L"career",L"training",L"playercreator",L"shop",L"online",L"stop"};
static const wchar_t*files[]={L"default.xbe",L"TopSpin(Menu).xbe",L"TopSpin(Game).xbe",L"TopSpin(Career).xbe",L"TopSpin(Training).xbe",L"TopSpin(PlayerCreator).xbe",L"TopSpin(Shop).xbe",L"TopSpin(Online).xbe",L"TopSpin(Stop).xbe"};
static int desktop_fullscreen;
static SessionLog session_log;

static LRESULT CALLBACK procedure(HWND h,UINT m,WPARAM w,LPARAM l)
{
 if(m==WM_CLOSE){if(!closing)close_deadline=GetTickCount64()+WORKER_CLOSE_MS;closing=1;if(quit_event)SetEvent(quit_event);return 0;}
 LRESULT painted;
 if(session_picture_message(h,m,w,l,&painted))return painted;
 if(m==WM_DESTROY){PostQuitMessage(0);return 0;}
 if(m==WM_DPICHANGED){
  RECT next=*(RECT*)l;
  MONITORINFO info={.cbSize=sizeof info};
  if(desktop_fullscreen&&GetMonitorInfoW(MonitorFromRect(&next,MONITOR_DEFAULTTONEAREST),&info))
   next=info.rcMonitor;
  SetWindowPos(h,NULL,next.left,next.top,next.right-next.left,next.bottom-next.top,
               SWP_NOZORDER|SWP_NOACTIVATE);
  return 0;
 }
 if(m==WM_SIZING&&!desktop_fullscreen){
  RECT outer,inner,*rect=(RECT*)l;
  if(GetWindowRect(h,&outer)&&GetClientRect(h,&inner)){
   int borders_x=outer.right-outer.left-inner.right;
   int borders_y=outer.bottom-outer.top-inner.bottom;
   int units=(w==WMSZ_TOP||w==WMSZ_BOTTOM)?(rect->bottom-rect->top-borders_y+4)/9:
                                             (rect->right-rect->left-borders_x+8)/16;
   if(units<20)units=20;
   int width=units*16+borders_x,height=units*9+borders_y;
   if(w==WMSZ_LEFT||w==WMSZ_TOPLEFT||w==WMSZ_BOTTOMLEFT)rect->left=rect->right-width;
   else rect->right=rect->left+width;
   if(w==WMSZ_TOP||w==WMSZ_TOPLEFT||w==WMSZ_TOPRIGHT)rect->top=rect->bottom-height;
   else rect->bottom=rect->top+height;
   return TRUE;
  }
 }
 return DefWindowProcW(h,m,w,l);
}

static int create_owner(HINSTANCE instance,int show,const unsigned char *bytes,DWORD count)
{
 /* Older systems fall back to system-aware pixels. This process owns only
  * the window. The child sessions can render to a larger internal target. */
 maxspin_display_dpi();
 WNDCLASSW klass={.lpfnWndProc=procedure,.hInstance=instance,
  .hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32512)),.lpszClassName=L"MaxSpinWindow"};
 if(!RegisterClassW(&klass))return 0;
 TopspinGraphicsSettings preferences;
 topspin_graphics_settings_defaults(&preferences);
 if(count)(void)topspin_graphics_settings_parse((const char*)bytes,count,&preferences,NULL,0);
 /* The renderer can drop a stale AA or cap by itself. Preserve the monitor
  * mode and nominal dimensions when freezing the owner for all workers. */
 wchar_t height[16],override[16];
 DWORD n=GetEnvironmentVariableW(L"TOPSPIN_INTERNAL_HEIGHT",override,16);
 if(n){
  if(n>=16)return 0;
  unsigned candidate=(unsigned)wcstoul(override,NULL,10);
  swprintf(height,16,L"%u",candidate);
  if(wcscmp(height,override)||!topspin_graphics_resolution_width(candidate))return 0;
  preferences.resolution_height=candidate;
 }
 swprintf(height,16,L"%u",(unsigned)preferences.resolution_height);
 if(!SetEnvironmentVariableW(L"TOPSPIN_SESSION_INTERNAL_HEIGHT",height))return 0;
 MONITORINFO monitor={.cbSize=sizeof monitor};
 if(!GetMonitorInfoW(MonitorFromPoint((POINT){0,0},MONITOR_DEFAULTTOPRIMARY),&monitor))return 0;
 int request_w=(int)topspin_graphics_resolution_width(preferences.resolution_height);
 int request_h=(int)preferences.resolution_height;
 desktop_fullscreen=preferences.window_mode==TOPSPIN_WINDOW_FULLSCREEN;
 DWORD style=WS_CLIPCHILDREN|(desktop_fullscreen?WS_POPUP:WS_OVERLAPPEDWINDOW);
 RECT frame=monitor.rcMonitor;
 if(!desktop_fullscreen){
  RECT work=monitor.rcWork,borders={0};
  int client_w,client_h;
  if(!AdjustWindowRect(&borders,style,FALSE)||
     !topspin_fit_window(request_w,request_h,work.right-work.left,work.bottom-work.top,
                         borders.right-borders.left,borders.bottom-borders.top,&client_w,&client_h))
   return 0;
  int width=client_w+borders.right-borders.left,height_px=client_h+borders.bottom-borders.top;
  frame.left=work.left+(work.right-work.left-width)/2;
  frame.top=work.top+(work.bottom-work.top-height_px)/2;
  frame.right=frame.left+width;
  frame.bottom=frame.top+height_px;
 }
 window=CreateWindowExW(0,klass.lpszClassName,L"Max Spin",style,frame.left,frame.top,
                        frame.right-frame.left,frame.bottom-frame.top,NULL,NULL,instance,NULL);
 if(!window)return 0;
 ShowWindow(window,show);
 UpdateWindow(window);
 wchar_t identity[40];
 swprintf(identity,40,L"%llu",(unsigned long long)(uintptr_t)window);
 return SetEnvironmentVariableW(L"MAX_SPIN_PARENT_HWND",identity)!=0;
}
static int error(const wchar_t*s){
 if(managed){
  char text[8192];int n=WideCharToMultiByte(CP_UTF8,0,s,-1,text,sizeof text,NULL,NULL);DWORD written;
  if(n>0){text[n-1]='\n';WriteFile(session_log.write?session_log.write:GetStdHandle(STD_ERROR_HANDLE),text,n,&written,NULL);}
 }else{fwprintf(stderr,L"[Max Spin] %ls\n",s);fflush(stderr);
  /* Black behind the message, not the image of a mode that has ended. */
  if(window)session_picture_clear(window);
  MessageBoxW(window,s,L"Max Spin",MB_OK|MB_ICONERROR);}
 OutputDebugStringW(s);return 1;
}
static int path(wchar_t*out,size_t cap,const wchar_t*a,const wchar_t*b){int n=swprintf(out,cap,L"%ls/%ls",a,b);return n>0&&(size_t)n<cap;}
static int regular(const wchar_t*p){DWORD a=GetFileAttributesW(p);return a!=INVALID_FILE_ATTRIBUTES&&!(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));}
/* Refuse existing junctions/reparse files before creating portable paths.
 * Inspect ancestors too: a junction named Settings must not redirect writes. */
static int safe_location(const wchar_t *name,int directory,int create)
{
 wchar_t part[32768];size_t n=wcslen(name);if(n>=32768)return 0;wcscpy(part,name);
 for(size_t i=3;i<=n;i++)if(!part[i]||part[i]==L'/'){
  wchar_t saved=part[i];part[i]=0;int is_directory=i<n||directory;
  DWORD attributes=GetFileAttributesW(part);
  if(attributes==INVALID_FILE_ATTRIBUTES){
   DWORD reason=GetLastError();
   if(reason!=ERROR_FILE_NOT_FOUND&&reason!=ERROR_PATH_NOT_FOUND){part[i]=saved;return 0;}
   if(create&&is_directory){
    if(!CreateDirectoryW(part,NULL)&&GetLastError()!=ERROR_ALREADY_EXISTS){part[i]=saved;return 0;}
    attributes=GetFileAttributesW(part);
    if(attributes==INVALID_FILE_ATTRIBUTES){part[i]=saved;return 0;}
   }
  }
  if(attributes!=INVALID_FILE_ATTRIBUTES&&((attributes&FILE_ATTRIBUTE_REPARSE_POINT)||!!(attributes&FILE_ATTRIBUTE_DIRECTORY)!=is_directory)){part[i]=saved;return 0;}
  part[i]=saved;
 }
 return 1;
}
/* The portable data root owns all three logs. Development invocations
 * with explicit folders keep the caller's save-directory convention. */
static HANDLE standalone_log(const wchar_t *root,const wchar_t *saves,int portable)
{
 wchar_t directory[32768],names[3][32768];
 const wchar_t *files[]={L"MaxSpin.log",L"MaxSpin-1.log",L"MaxSpin-2.log"};
 if(portable){
  if(!path(directory,32768,root,L"Logs")||!safe_location(directory,1,1))
   return INVALID_HANDLE_VALUE;
 }else wcscpy(directory,saves);
 for(int i=0;i<3;i++)
  if(!path(names[i],32768,directory,files[i])||!safe_location(names[i],0,0))
   return INVALID_HANDLE_VALUE;
 for(int i=1;i>=0;i--){
  /* A reader may briefly block either end of a log rotation. Match the
   * managed frontend's bounded wait without rotating an older file twice. */
  for(unsigned attempt=0;!MoveFileExW(names[i],names[i+1],MOVEFILE_REPLACE_EXISTING);attempt++){
   DWORD code=GetLastError();
   if(code==ERROR_FILE_NOT_FOUND)break;
   if(attempt>=12||(code!=ERROR_ACCESS_DENIED&&code!=ERROR_SHARING_VIOLATION&&
      code!=ERROR_LOCK_VIOLATION))return INVALID_HANDLE_VALUE;
   Sleep(25);
   if(!safe_location(names[i],0,0)||!safe_location(names[i+1],0,0))return INVALID_HANDLE_VALUE;
  }
 }
 SECURITY_ATTRIBUTES inherit={sizeof inherit,NULL,TRUE};
 return CreateFileW(names[0],GENERIC_WRITE,FILE_SHARE_READ,&inherit,CREATE_NEW,
                    FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
}
/* The workers write to the same handle, so these lines keep their order. */
static void log_text(HANDLE log,const char *text)
{
 DWORD written;
 if(log!=INVALID_HANDLE_VALUE)WriteFile(log,text,(DWORD)strlen(text),&written,NULL);
}
static int review_enabled(const wchar_t *name)
{
 wchar_t value[2];
 return GetEnvironmentVariableW(name,value,2)==1&&value[0]==L'1';
}

static int review_conflict(HANDLE log)
{
 static const wchar_t *const names[]={
  L"TOPSPIN_SCENE_RATE", L"TOPSPIN_SCENE_RATE_INTRO", L"TOPSPIN_INTERNAL_HEIGHT",
  L"TOPSPIN_RENDER_SCALE", L"TOPSPIN_SESSION_INTERNAL_HEIGHT", L"TOPSPIN_REVIEW_LEG",
  L"RECOMP_TEXTURE_EPOCH", L"RECOMP_VBLANK_HZ", L"RECOMP_FRAMES_IN_FLIGHT",
  L"RECOMP_PRESENT_HOST_WAIT", L"RECOMP_RT_BUDGET_MB", L"RECOMP_TIMER_DEADLINE_WAIT",
  L"TOPSPIN_FLIP_SYNC", L"TOPSPIN_NATIVE_SCANOUT", L"TOPSPIN_NATIVE_FRAME_REQUESTS",
  L"TOPSPIN_NATIVE_VBLANK", L"TOPSPIN_COMMAND_WAIT", L"TOPSPIN_NATIVE_SUBMIT",
  L"TOPSPIN_MANUAL_DIAGNOSTICS", L"RECOMP_HEADLESS", L"RECOMP_PAD_SCRIPT", L"RECOMP_PAD_PRESS",
  L"RECOMP_PAD_LIVE", L"RECOMP_INPUT_VIRTUAL_PADS", L"TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD",
  L"RECOMP_WINDOW_SHOT", L"TOPSPIN_CAPTURE_PREFIX", L"TOPSPIN_BLACK_WATCH_PREFIX",
  L"TOPSPIN_REPLAY_SAMPLE_PREFIX", L"TOPSPIN_CROWD_CAPTURE_PREFIX",
  L"RECOMP_POINT_CAPTURE_PREFIX", L"RECOMP_HAIR_CAPTURE_PREFIX", L"TOPSPIN_FRAME_CSV",
  L"TOPSPIN_DRIVER_PRESENT_TIMING",
 };
 for(unsigned i=0;i<sizeof names/sizeof names[0];++i){
  wchar_t value[2];
  DWORD length=GetEnvironmentVariableW(names[i],value,2);
  if(length==1&&value[0]==L'0'&&!wcscmp(names[i],L"TOPSPIN_MANUAL_DIAGNOSTICS"))continue;
  if(length){
   char line[128];
   snprintf(line,sizeof line,"[LAUNCH] Owner review conflicts with %ls\r\n",names[i]);
   log_text(log,line);
   return 1;
  }
 }
 return 0;
}

/* Edit a private copy of the inherited Unicode block, including the hidden
 * drive entries. The supervisor never changes its own rate or session pin. */
static void review_entry(wchar_t *block,size_t *used,const wchar_t *entry)
{
 const size_t key=(size_t)(wcschr(entry,L'=')-entry)+1;
 wchar_t *at=NULL;
 for(wchar_t *p=block;;p+=wcslen(p)+1){
  if(!*p){if(!at)at=p;break;}
  int order=_wcsnicmp(p,entry,key);
  if(!order){at=p;break;}
  if(order>0&&!at)at=p;
 }
 size_t old=_wcsnicmp(at,entry,key)==0?wcslen(at)+1:0;
 size_t length=wcslen(entry)+1;
 memmove(at+length,at+old,(*used-(size_t)(at-block)-old)*sizeof *at);
 memcpy(at,entry,length*sizeof *at);
 *used=*used-old+length;
}

static wchar_t *review_environment(unsigned leg)
{
 wchar_t *env=GetEnvironmentStringsW();
 if(!env)return NULL;
 size_t used=0;
 while(env[used])used+=wcslen(env+used)+1;
 ++used;
 /* At most two additional entries, each bounded to 48 characters. */
 wchar_t *copy=malloc((used+96)*sizeof *copy);
 if(copy){
  memcpy(copy,env,used*sizeof *copy);
  wchar_t mark[48];
  swprintf(mark,48,L"TOPSPIN_REVIEW_LEG=%u",leg);
  review_entry(copy,&used,mark);
  if(leg==3)review_entry(copy,&used,L"TOPSPIN_SCENE_RATE=original");
  if(leg==4)review_entry(copy,&used,L"TOPSPIN_SESSION_INTERNAL_HEIGHT=1080");
 }
 FreeEnvironmentStringsW(env);
 return copy;
}

static int review_bounds(const RECT *bounds)
{
 RECT client,actual;
 return SetWindowPos(window,NULL,bounds->left,bounds->top,bounds->right-bounds->left,
                     bounds->bottom-bounds->top,SWP_NOZORDER|SWP_NOACTIVATE)&&
        GetWindowRect(window,&actual)&&EqualRect(bounds,&actual)&&
        GetClientRect(window,&client)&&client.right==bounds->right-bounds->left&&
        client.bottom==bounds->bottom-bounds->top;
}

/* Only a borderless fullscreen owner on the requested physical desktop
 * can provide the second 1:1 client. Do not change display mode or style. */
static int review_client(const unsigned char *bytes,DWORD size,RECT *restore,RECT *small)
{
 TopspinGraphicsSettings settings;
 MONITORINFO info={.cbSize=sizeof info};
 if(!desktop_fullscreen||IsIconic(window)||IsZoomed(window)||
    !topspin_graphics_settings_parse((const char*)bytes,size,&settings,NULL,0)||
    settings.resolution_height!=1440||settings.aa!=TOPSPIN_AA_SSAA2X2||
    !GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONULL),&info)||
    !GetWindowRect(window,restore)||!EqualRect(restore,&info.rcMonitor)||
    restore->right-restore->left!=2560||restore->bottom-restore->top!=1440)return 0;
 *small=*restore;
 return InflateRect(small,-320,-180);
}

static uint64_t monotonic_ns(void)
{
 LARGE_INTEGER counter,frequency;
 if(!QueryPerformanceFrequency(&frequency)||frequency.QuadPart<=0||!QueryPerformanceCounter(&counter))return 0;
 uint64_t ticks=counter.QuadPart,hz=frequency.QuadPart;
 return ticks/hz*UINT64_C(1000000000)+ticks%hz*UINT64_C(1000000000)/hz;
}

static void log_handoff(HANDLE log,unsigned number,int image,uint64_t spawn,
                        uint64_t previous,uint64_t first,uint64_t last)
{
 char line[320],gap[32]="unknown";
 if(previous&&first>=previous)snprintf(gap,sizeof gap,"%llu",(unsigned long long)(first-previous));
 snprintf(line,sizeof line,"[HANDOFF] gen=%u image=%ls spawn_ns=%llu exit_ns=%llu "
          "previous_ns=%llu first_ns=%llu last_ns=%llu gap_ns=%s\r\n",
          number,keys[image],(unsigned long long)spawn,(unsigned long long)monotonic_ns(),
          (unsigned long long)previous,(unsigned long long)first,(unsigned long long)last,gap);
 log_text(log,line);
}

static DWORD time_left(ULONGLONG deadline)
{
 ULONGLONG now=GetTickCount64();
 return now<deadline?(DWORD)(deadline-now):0;
}

typedef struct { const wchar_t *name; wchar_t *base; } TraceOutput;
static TraceOutput outputs[]={
 {L"TOPSPIN_FRAME_CSV",NULL}, {L"TOPSPIN_CAPTURE_PREFIX",NULL},
 {L"TOPSPIN_CAREER_TRACE",NULL}, {L"TOPSPIN_BLACK_WATCH_PREFIX",NULL},
 {L"RECOMP_POINT_CAPTURE_PREFIX",NULL}, {L"TOPSPIN_REPLAY_SAMPLE_PREFIX",NULL},
 {L"RECOMP_HAIR_CAPTURE_PREFIX",NULL}, {L"TOPSPIN_CROWD_CAPTURE_PREFIX",NULL},
 {L"TOPSPIN_PHYSICS_TRACE",NULL}, {L"TOPSPIN_RENDER_TRACE",NULL},
 {L"TOPSPIN_INTERVAL_EVENTS",NULL}, {L"TOPSPIN_TIMING_TRACE",NULL},
 {L"TOPSPIN_CPU_PROFILE",NULL}, {L"TOPSPIN_MENU_INPUT_TRACE",NULL},
 {L"TOPSPIN_SCHEDULER_TRACE",NULL}
};
static int trace_paths(const wchar_t *state,int portable)
{
 wchar_t raw[32768],validated[32768];
 for(size_t i=0;i<sizeof outputs/sizeof outputs[0];i++){
  DWORD n=GetEnvironmentVariableW(outputs[i].name,raw,32768);
  if(n>=32768)return 0;
  if(!n)continue;
  if(portable&&!topspin_portable_path(validated,32768,state,raw,NULL,1))return 0;
  outputs[i].base=_wcsdup(portable?validated:raw);
  if(!outputs[i].base)return 0;
 }
 return 1;
}
/* Match the Linux supervisor. Each worker opens its own output, so the
 * next Menu cannot truncate the evidence from Career or Player Creator. */
static int trace_worker(unsigned generation,int image,int portable)
{
 wchar_t file[32768];
 for(size_t i=0;i<sizeof outputs/sizeof outputs[0];i++){
  const TraceOutput *trace=outputs+i;
  if(!trace->base)continue;
  int csv=!wcscmp(trace->name,L"TOPSPIN_FRAME_CSV");
  if(generation||csv||!wcscmp(trace->name,L"TOPSPIN_CAPTURE_PREFIX")){
   int n=swprintf(file,32768,L"%ls.%06u-%ls%ls",trace->base,generation,keys[image],csv?L".csv":L"");
   if(n<0||n>=32768)return 0;
  }else wcscpy(file,trace->base);
  if((portable&&!safe_location(file,0,1))||!SetEnvironmentVariableW(trace->name,file))return 0;
 }
 return 1;
}

static int setup(const wchar_t *root)
{
 if(managed)return error(L"Game files or resources are missing. Run Easy Setup again.");
 wchar_t executable[32768],cmd[65536];
 if(!path(executable,32768,root,L"portable-runtime/MaxSpin-Setup.exe")||!regular(executable)||!safe_location(executable,0,0))
  return error(L"Install the complete Max Spin package with its bundled ISO setup application.");
 int n=swprintf(cmd,65536,L"\"%ls\" --setup",executable);if(n<=0||n>=65536)return error(L"Setup path is too long");
 STARTUPINFOW startup={.cb=sizeof startup};PROCESS_INFORMATION child={0};
 if(!CreateProcessW(executable,cmd,NULL,NULL,FALSE,CREATE_UNICODE_ENVIRONMENT,NULL,root,&startup,&child))
  return error(L"Cannot open the bundled ISO setup application. Install the complete Max Spin package.");
 CloseHandle(child.hThread);CloseHandle(child.hProcess);return 0;
}
/* Keep the program selected by the launcher alive for the complete command.
 * The GUI subsystem has no console. Forward its inherited progress pipes. */
static int run_portable(const wchar_t *root,int argc,wchar_t **argv)
{
 wchar_t executable[32768],cmd[32768];
 if(!path(executable,32768,root,L"portable-runtime/MaxSpin-Setup.exe")||
    !regular(executable)||!safe_location(executable,0,0))
  return error(L"Missing Max Spin runtime. Extract the entire Windows package.");
 argv[0]=executable;
 if(!topspin_windows_character_command(cmd,32768,(unsigned)argc,(const wchar_t *const *)argv))
  return error(L"The command is too long. Select a shorter library path.");
 STARTUPINFOW startup={.cb=sizeof startup,.dwFlags=STARTF_USESTDHANDLES,
  .hStdInput=GetStdHandle(STD_INPUT_HANDLE),.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE),
  .hStdError=GetStdHandle(STD_ERROR_HANDLE)};
 PROCESS_INFORMATION child={0};
 if(!CreateProcessW(executable,cmd,NULL,NULL,TRUE,CREATE_UNICODE_ENVIRONMENT|CREATE_NO_WINDOW,
                    NULL,root,&startup,&child))return error(L"Could not start the bundled Max Spin runtime.");
 CloseHandle(child.hThread);
 DWORD code=1;
 if(WaitForSingleObject(child.hProcess,INFINITE)!=WAIT_OBJECT_0||!GetExitCodeProcess(child.hProcess,&code))
  code=error(L"Cannot determine the result of the Max Spin command.");
 CloseHandle(child.hProcess);
 return (int)code;
}
static int destination(const unsigned char*page){char field[521];size_t i;for(i=0;i<520&&page[8+i];i++){if(page[8+i]<32||page[8+i]>127)return -1;field[i]=(char)page[8+i];}if(!i||i==520)return -1;field[i]=0;const char*name=field;if(!_strnicmp(name,"\\Device\\CdRom0;",15))name+=15;else if(!_strnicmp(name,"\\Device\\CdRom0\\",15))name+=15;else if(!_strnicmp(name,"d:\\",3))name+=3;if(strpbrk(name,"\\/:;"))return -1;wchar_t wide[521];if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,wide,521))return -1;for(int k=0;k<9;k++)if(!_wcsicmp(wide,files[k]))return k;return -1;}
static int page_read(const wchar_t*p,unsigned char*out){HANDLE f=page_open(p,GENERIC_READ,FILE_SHARE_READ,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT);if(f==INVALID_HANDLE_VALUE)return 0;LARGE_INTEGER length;BY_HANDLE_FILE_INFORMATION info;DWORD got=0;int ok=GetFileInformationByHandle(f,&info)&&!(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&GetFileSizeEx(f,&length)&&length.QuadPart==4096&&ReadFile(f,out,4096,&got,NULL)&&got==4096;CloseHandle(f);return ok;}
static int page_write(const wchar_t*p,const unsigned char*page){HANDLE f=page_open(p,GENERIC_WRITE,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL);if(f==INVALID_HANDLE_VALUE)return 0;DWORD n=0;int ok=WriteFile(f,page,4096,&n,NULL)&&n==4096&&FlushFileBuffers(f);CloseHandle(f);return ok;}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR command,int show){
 (void)previous;(void)command;int argc;wchar_t**argv=CommandLineToArgvW(GetCommandLineW(),&argc);wchar_t assets[32768]={0},saves[32768]={0},root[32768],resources[32768]={0},graphics[32768]={0},characters[32768]={0},sessions[32768],temporary[32768],input[32768],output[32768],event_name[96];int image=1;
 DWORD module_length=GetModuleFileNameW(NULL,root,32768);if(!module_length||module_length>=32768)return error(L"Cannot locate Max Spin");
 wchar_t*slash=wcsrchr(root,L'\\');if(!slash)return error(L"Cannot locate Max Spin");*slash=0;
 wchar_t normalized_root[32768];if(!topspin_portable_normalize(normalized_root,32768,root))return error(L"Invalid installation directory");wcscpy(root,normalized_root);
 if(!argv||argc<1)return error(L"Cannot read the Max Spin command line.");
 wchar_t marker[32768],inherited_root[32768],data[32768];path(marker,32768,root,L"portable-install.json");
 DWORD inherited_length=GetEnvironmentVariableW(L"MAX_SPIN_PORTABLE_ROOT",inherited_root,32768);
 int portable=GetFileAttributesW(marker)!=INVALID_FILE_ATTRIBUTES||inherited_length!=0;
 if(inherited_length){if(inherited_length>=32768||!topspin_portable_normalize(normalized_root,32768,inherited_root)||_wcsicmp(normalized_root,root))return error(L"Portable installation root does not match MaxSpin.exe.");}
 if(!safe_location(root,1,0))return error(L"Installation directory contains an unsafe link or alias.");
 if(argc>1&&(!wcscmp(argv[1],L"--prepare")||!wcscmp(argv[1],L"--play")||
             !wcscmp(argv[1],L"--game")||!wcsncmp(argv[1],L"--game=",7))){
  managed=1;
  int code=run_portable(root,argc,argv);
  LocalFree(argv);
  return code;
 }
 DWORD data_length=GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA",inherited_root,32768);
 managed=data_length&&inherited_length;
 if(managed&&(data_length>=32768||!topspin_portable_normalize(data,32768,inherited_root)||
             !safe_location(data,1,0)||!_wcsicmp(data,root)))
  return error(L"Invalid RecompLauncher data directory.");
 const wchar_t *state=managed?data:root;
 for(int i=1;i<argc;i++){if(i+1<argc&&!wcscmp(argv[i],L"--assets"))wcsncpy(assets,argv[++i],32767);else if(i+1<argc&&!wcscmp(argv[i],L"--saves"))wcsncpy(saves,argv[++i],32767);else if(i+1<argc&&!wcscmp(argv[i],L"--resources"))wcsncpy(resources,argv[++i],32767);else if(i+1<argc&&!wcscmp(argv[i],L"--characters"))wcsncpy(characters,argv[++i],32767);else if(i+1<argc&&!wcscmp(argv[i],L"--graphics"))wcsncpy(graphics,argv[++i],32767);else if(i+1<argc&&!wcscmp(argv[i],L"--image")){i++;image=-1;for(int k=0;k<9;k++)if(!wcscmp(argv[i],keys[k]))image=k;if(image<0)return error(L"Unknown image");}else return error(L"Usage: MaxSpin.exe --assets game-folder [--saves save-folder] [--image menu] [--resources cache-folder] [--graphics graphics.ini] [--characters package-folder]");}LocalFree(argv);
 /* Resolve every default relative to the executable, including development
  * launches. A completed portable install also restricts explicit overrides. */
 wchar_t resolved[32768];
#define RESOLVE(value,leaf) do{if(!topspin_portable_path(resolved,32768,state,value,leaf,portable))return error(L"Portable paths must remain inside the Max Spin data folder.");wcscpy(value,resolved);if(!safe_location(value,wcscmp(leaf,L"Settings/graphics.ini")!=0,0))return error(L"A Max Spin path contains an unsafe link or alias.");}while(0)
 RESOLVE(assets,L"assets");RESOLVE(saves,L"Saves");RESOLVE(resources,L"native-linux/cache");RESOLVE(characters,L"characters");RESOLVE(graphics,L"Settings/graphics.ini");
#undef RESOLVE
 if(!topspin_portable_path(sessions,32768,state,NULL,managed?L"cache/Sessions":L"Cache/Sessions",1)||
    !topspin_portable_path(temporary,32768,state,NULL,managed?L"cache/Temp":L"Cache/Temp",1)||
    !safe_location(sessions,1,0)||!safe_location(temporary,1,0))return error(L"Cannot resolve portable temporary folders.");
 /* Missing private data opens the ISO wizard; never request an extracted XBE. */
 for(int k=0;k<9;k++){wchar_t p[32768];if(!path(p,32768,assets,files[k])||!regular(p))return setup(root);}
 for(int k=0;k<9;k++){wchar_t p[32768],name[64];swprintf(name,64,L"topspin_%ls.exe",keys[k]);if(!path(p,32768,root,name)||!regular(p))return error(L"Install the complete Max Spin package with all nine image workers.");}
 wchar_t resource_path[32768],probe[32768];
 const wchar_t*resource_dirs[]={L"menu-pc-v5",L"sprite-ui-v1-menu",L"controller-prompts-v4-extended9-hud-v1/menu"};
 const wchar_t*resource_env[]={L"TOPSPIN_MENU_PC_DIR",L"TOPSPIN_SPRITE_UI_CACHE",L"TOPSPIN_PROMPTS_ROOT"};
 for(int k=0;k<3;k++){path(resource_path,32768,resources,resource_dirs[k]);path(probe,32768,resource_path,k==2?L"manifest.txt":L"manifest.json");if(!regular(probe))return setup(root);if(k==2)path(resource_path,32768,resources,L"controller-prompts-v4-extended9-hud-v1");SetEnvironmentVariableW(resource_env[k],resource_path);}
 if(!path(resource_path,32768,resources,L"ui-layout-v1")||!topspin_windows_ui_layout_validate(assets,resource_path))return setup(root);
 SetEnvironmentVariableW(L"TOPSPIN_UI_LAYOUT_DIR",resource_path);
 if(!safe_location(saves,1,1)||!safe_location(graphics,0,1)||!safe_location(sessions,1,1)||!safe_location(temporary,1,1))return error(L"Cannot create portable save, settings or session directories.");
 SetEnvironmentVariableW(L"TEMP",temporary);SetEnvironmentVariableW(L"TMP",temporary);SetEnvironmentVariableW(L"PYTHONDONTWRITEBYTECODE",L"1");
 if(portable){
  const wchar_t *cache_keys[]={L"LOCALAPPDATA",L"APPDATA",L"RECOMP_SHADER_CACHE"};
  const wchar_t *cache_leaves[]={L"Cache/LocalAppData",L"Cache/Config",L"Cache/Shaders"};
  for(unsigned k=0;k<3;k++)if(!topspin_portable_path(resolved,32768,state,NULL,cache_leaves[k],1)||!safe_location(resolved,1,1)||!SetEnvironmentVariableW(cache_keys[k],resolved))return error(L"Cannot configure portable runtime caches.");
  if(!SetEnvironmentVariableW(L"MAX_SPIN_PORTABLE_ROOT",root))return error(L"Cannot configure portable installation root.");
 }
 SetEnvironmentVariableW(L"TOPSPIN_GRAPHICS_INI",graphics);SetEnvironmentVariableW(L"TOPSPIN_CAREER_SAVE_VERSION",L"1");SetEnvironmentVariableW(L"TOPSPIN_CREATOR_MATERIAL_COHERENCE",L"1");SetEnvironmentVariableW(L"RECOMP_SYNTHETIC_PHYSICAL_NAMESPACE",L"1");
 wchar_t session[32768];int session_length=swprintf(session,32768,L"%ls/MaxSpin-%lu-%llu",sessions,(unsigned long)GetCurrentProcessId(),(unsigned long long)GetTickCount64());if(session_length<=0||session_length>=32768||!CreateDirectoryW(session,NULL))return error(L"Cannot create private session directory");
 /* Athlete validation pins the session directory without write sharing.
  * NTFS needs write sharing on the direct parent of a rename destination.
  * Give the launch pages their own sibling of the frozen roster. */
 wchar_t pages[32768];
 if(!path(pages,32768,session,L"handoff")||
    !path(input,32768,pages,L"launch-in.bin")||!path(output,32768,pages,L"launch-out.bin")||
    !CreateDirectoryW(pages,NULL)){
  RemoveDirectoryW(session);
  return error(L"Cannot create private mode transfer directory.");
 }
 int result=0,preserve_session=0;HANDLE log=INVALID_HANDLE_VALUE;
#define SESSION_ERROR(text) do{result=error(text);goto cleanup;}while(0)
 HANDLE clock_page=NULL;
 uint64_t *times=NULL,previous_queue=0;
 wchar_t frozen[32768],family_path[32768],family[32]=L"auto";path(frozen,32768,session,L"render-startup.ini");path(family_path,32768,session,L"controller-family");
 HANDLE source=CreateFileW(graphics,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);unsigned char preferences[4096];DWORD preference_bytes=0;if(source!=INVALID_HANDLE_VALUE){LARGE_INTEGER bytes;BY_HANDLE_FILE_INFORMATION info;if(!GetFileInformationByHandle(source,&info)||(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||!GetFileSizeEx(source,&bytes)||bytes.QuadPart>4096||!ReadFile(source,preferences,(DWORD)bytes.QuadPart,&preference_bytes,NULL)||preference_bytes!=bytes.QuadPart){CloseHandle(source);SESSION_ERROR(L"Cannot freeze graphics preferences");}CloseHandle(source);}HANDLE frozen_file=CreateFileW(frozen,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);DWORD frozen_bytes;if(frozen_file==INVALID_HANDLE_VALUE)SESSION_ERROR(L"Cannot freeze graphics preferences");int frozen_ok=WriteFile(frozen_file,preferences,preference_bytes,&frozen_bytes,NULL)&&frozen_bytes==preference_bytes;CloseHandle(frozen_file);if(!frozen_ok)SESSION_ERROR(L"Cannot freeze graphics preferences");SetEnvironmentVariableW(L"TOPSPIN_SESSION_RENDER_INI",frozen);
 if(GetEnvironmentVariableW(L"TOPSPIN_CONTROLLER_FAMILY",family,32)>=32)SESSION_ERROR(L"Invalid controller family");if(!wcscmp(family,L"switch"))wcscpy(family,L"nintendo");if(wcscmp(family,L"auto")&&wcscmp(family,L"xbox")&&wcscmp(family,L"playstation")&&wcscmp(family,L"nintendo"))SESSION_ERROR(L"Invalid controller family");char family_text[32];int family_bytes=WideCharToMultiByte(CP_UTF8,0,family,-1,family_text,31,NULL,NULL)-1;family_text[family_bytes++]='\n';HANDLE family_file=CreateFileW(family_path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);DWORD family_written;if(family_file==INVALID_HANDLE_VALUE)SESSION_ERROR(L"Cannot create controller preference");int family_ok=WriteFile(family_file,family_text,(DWORD)family_bytes,&family_written,NULL)&&family_written==(DWORD)family_bytes;CloseHandle(family_file);if(!family_ok)SESSION_ERROR(L"Cannot create controller preference");SetEnvironmentVariableW(L"TOPSPIN_CONTROLLER_SESSION_FILE",family_path);
 wchar_t character_message[2048],layout_patches[32768];
 if(!path(layout_patches,32768,resources,L"ui-layout-v1/patches"))SESSION_ERROR(L"Invalid layout path.");
 int character_ok=topspin_windows_exhibition_begin(root,assets,characters,session,character_message,2048,layout_patches);
 if(managed){
  HANDLE process=GetCurrentProcess();
  if(!DuplicateHandle(process,GetStdHandle(STD_ERROR_HANDLE),process,&log,0,TRUE,DUPLICATE_SAME_ACCESS))
   SESSION_ERROR(L"Cannot inherit the launcher log.");
  log=session_log_begin(&session_log,log);
 }else{
  log=standalone_log(root,saves,portable);
  if(log==INVALID_HANDLE_VALUE)SESSION_ERROR(L"Cannot create MaxSpin.log. Check folder access and close any other copy.");
  log=session_log_begin(&session_log,log);
  /* The managed frontend writes this line itself. */
  log_text(log,"Max Spin " MAXSPIN_VERSION "\r\n");
 }
 if(character_message[0]&&log!=INVALID_HANDLE_VALUE){char diagnostic[8192];int bytes=WideCharToMultiByte(CP_UTF8,0,character_message,-1,diagnostic,sizeof diagnostic,NULL,NULL);DWORD written;if(bytes>1){WriteFile(log,diagnostic,(DWORD)bytes-1,&written,NULL);WriteFile(log,"\r\n",2,&written,NULL);}}
 if(!character_ok)SESSION_ERROR(character_message);
 const int review=review_enabled(L"TOPSPIN_REVIEW_ROUTE");
 const int review_1080=review&&review_enabled(L"TOPSPIN_REVIEW_1080");
 unsigned game_starts=0;
 if(review&&review_conflict(log))SESSION_ERROR(L"Remove conflicting diagnostics before owner review. See MaxSpin.log.");
 if(!review)SetEnvironmentVariableW(L"TOPSPIN_REVIEW_LEG",NULL);
 swprintf(event_name,96,L"Local\\MaxSpinQuit-%lu",(unsigned long)GetCurrentProcessId());quit_event=CreateEventW(NULL,TRUE,FALSE,event_name);if(!quit_event)SESSION_ERROR(L"Cannot create window control");SetEnvironmentVariableW(L"MAX_SPIN_QUIT_EVENT",event_name);SetEnvironmentVariableW(L"TOPSPIN_LAUNCH_PAGE_OUT",output);
 if(!create_owner(instance,show,preferences,preference_bytes))SESSION_ERROR(L"Cannot create the game window. Check graphics.ini and the display size.");
 if(!trace_paths(state,portable))SESSION_ERROR(L"Diagnostic paths must be valid and stay inside the portable data folder.");
 /* Sequential workers inherit one anonymous pair of timestamps. Neither
  * launch pages nor the frozen preferences contain session diagnostics. */
 SECURITY_ATTRIBUTES inherit_clock={sizeof inherit_clock,NULL,TRUE};
 clock_page=CreateFileMappingW(INVALID_HANDLE_VALUE,&inherit_clock,PAGE_READWRITE,0,16,NULL);
 if(clock_page)times=MapViewOfFile(clock_page,FILE_MAP_WRITE,0,0,16);
 wchar_t channel[32];
 swprintf(channel,32,L"%llu",(unsigned long long)(uintptr_t)clock_page);
 SetEnvironmentVariableW(L"TOPSPIN_HANDOFF_CLOCK",times?channel:NULL);
 if(!session_picture_open())log_text(log,"[WINDOW] no page for the last image; black between modes\r\n");
 int has_input=0;for(unsigned transitions=0;!closing;transitions++){
  if(!trace_worker(transitions,image,portable)){result=error(L"Cannot set diagnostic output for the next mode.");break;}
  wchar_t exe[32768],name[64],original[32768],cmd[65536];swprintf(name,64,L"topspin_%ls.exe",keys[image]);if(!path(exe,32768,root,name)||!path(original,32768,assets,files[image])){result=error(L"Game path too long");break;}
  int n=swprintf(cmd,65536,L"\"%ls\" \"%ls\" \"%ls\" \"%ls\"",exe,assets,original,saves);if(n<0||n>=65536){result=error(L"Game path too long");break;}
  if(!page_remove(output)&&GetLastError()!=ERROR_FILE_NOT_FOUND){
   result=error(L"Cannot clear the previous mode request. Check access to the session folder.");break;
  }
  if(!SetEnvironmentVariableW(L"TOPSPIN_LAUNCH_PAGE_IN",has_input?input:NULL)&&
     (has_input||GetLastError()!=ERROR_ENVVAR_NOT_FOUND)){
   result=error(L"Cannot prepare the next mode.");break;
  }
  HANDLE family_read=CreateFileW(family_path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);DWORD family_got=0;if(family_read==INVALID_HANDLE_VALUE||!ReadFile(family_read,family_text,31,&family_got,NULL)||family_got<2||family_text[family_got-1]!='\n'){if(family_read!=INVALID_HANDLE_VALUE)CloseHandle(family_read);result=error(L"Invalid controller session");break;}CloseHandle(family_read);family_text[family_got-1]=0;if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,family_text,-1,family,32)){result=1;break;}SetEnvironmentVariableW(L"TOPSPIN_CONTROLLER_FAMILY",family);
  wchar_t number[16];
  swprintf(number,16,L"%u",transitions+1);
  SetEnvironmentVariableW(L"TOPSPIN_WORKER_GENERATION",number);
  if(times)times[0]=times[1]=0;
  STARTUPINFOW startup={.cb=sizeof startup};
  if(log!=INVALID_HANDLE_VALUE){
   startup.dwFlags=STARTF_USESTDHANDLES;
   startup.hStdOutput=log;startup.hStdError=log;startup.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
  }
  PROCESS_INFORMATION child={0};
  unsigned leg=0;
  RECT restore={0},small={0};
  wchar_t *environment=NULL;
  if(review){
   if(image==2 && game_starts<(review_1080?4u:3u))leg=game_starts+1;
   if(leg==4){
    if(!review_client(preferences,preference_bytes,&restore,&small)){
     log_text(log,"[LAUNCH] review 1080 rejected reason=desktop-or-settings\r\n");
     leg=0;
    }else if(!review_bounds(&small)){
     if(!review_bounds(&restore))SESSION_ERROR(L"Cannot restore the fullscreen owner.");
     log_text(log,"[LAUNCH] review 1080 rejected reason=client-size\r\n");
     leg=0;
    }
   }
   environment=review_environment(leg);
   if(!environment){
    if(leg==4)(void)review_bounds(&restore);
    SESSION_ERROR(L"Cannot prepare the owner review worker.");
   }
  }
  uint64_t spawn=monotonic_ns();
  BOOL started=CreateProcessW(exe,cmd,NULL,NULL,log!=INVALID_HANDLE_VALUE,CREATE_UNICODE_ENVIRONMENT|CREATE_NO_WINDOW,
                              environment,managed?NULL:root,&startup,&child);
  free(environment);
  if(!started){
   if(leg==4)(void)review_bounds(&restore);
   result=error(L"Cannot start game worker. Check that runtime libraries are installed.");break;
  }
  CloseHandle(child.hThread);
  session_picture_started(child.hProcess,transitions+1);
  if(review){
   if(image==2)++game_starts;
   char line[192];
   snprintf(line,sizeof line,"[LAUNCH] review gen=%u image=%ls leg=%u game_starts=%u rate=%s height=%s\r\n",
            transitions+1,keys[image],leg,game_starts,leg==3?"original":"saved",leg==4?"1080":"saved");
   log_text(log,line);
  }
  /* Without a close request this waits without a limit. After one, messages
   * that keep arriving cannot postpone the deadline or hide the worker's exit. */
  ULONGLONG deadline=0;int more=0;
  for(;;){
   if(close_deadline){deadline=close_deadline;if(!time_left(deadline))break;}
   /* A full batch can leave messages that a plain wait no longer reports. */
   DWORD wait=MsgWaitForMultipleObjectsEx(1,&child.hProcess,deadline?time_left(deadline):INFINITE,QS_ALLINPUT,more?MWMO_INPUTAVAILABLE:0);
   if(wait==WAIT_OBJECT_0||wait==WAIT_TIMEOUT)break;
   if(wait!=WAIT_OBJECT_0+1){result=1;SetEvent(quit_event);if(!deadline)deadline=GetTickCount64()+WORKER_CLOSE_MS;break;}
   MSG message;unsigned batch=0;
   while(batch<64&&(!close_deadline||time_left(close_deadline))&&PeekMessageW(&message,NULL,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);batch++;}
   more=batch==64;
  }
  /* The worker was asked to close. End it only when that did not work. */
  if(deadline&&WaitForSingleObject(child.hProcess,time_left(deadline))==WAIT_TIMEOUT){
   log_text(log,"[LAUNCH] the game did not close in 10 seconds; ending it\r\n");
   TerminateProcess(child.hProcess,1);
  }
  /* A message-wait failure can leave the worker running. Its frozen files
   * remain owned until process completion is confirmed independently. */
  if(WaitForSingleObject(child.hProcess,deadline?5000:INFINITE)!=WAIT_OBJECT_0){session_picture_ended(window);preserve_session=1;result=error(L"Cannot confirm that the game worker stopped. Temporary session files have been preserved.");CloseHandle(child.hProcess);break;}
  session_picture_ended(window);
  DWORD status=1;GetExitCodeProcess(child.hProcess,&status);CloseHandle(child.hProcess);
  log_handoff(log,transitions+1,image,spawn,previous_queue,times?times[0]:0,times?times[1]:0);
  previous_queue=times?times[1]:0;
  if(leg==4&&!review_bounds(&restore)&&!closing)
   SESSION_ERROR(L"Cannot restore the fullscreen owner after the 1080 review.");
  if(status){char line[96];snprintf(line,sizeof line,"[LAUNCH] %ls exited with status %lu\r\n",keys[image],(unsigned long)status);log_text(log,line);}
  if(closing)break;if(status){
   if(status==TOPSPIN_VULKAN_STARTUP_ERROR){
    error(L"Could not start Vulkan. Max Spin needs a discrete or integrated GPU with Vulkan 1.1 or newer. Check the graphics driver and MaxSpin.log.");
    result=TOPSPIN_VULKAN_STARTUP_ERROR;
    break;
   }
   result=error(status==TOPSPIN_HANDOFF_IO_ERROR?
    L"Cannot transfer the next mode. Check free space and access to the session folder.":
    managed||portable?L"The game worker stopped. Check MaxSpin.log in Logs.":L"The game worker stopped. Check MaxSpin.log in the save folder.");
   if(managed)result=(int)status;
   break;
  }
  if(GetFileAttributesW(output)==INVALID_FILE_ATTRIBUTES){
   DWORD reason=GetLastError();if(reason==ERROR_FILE_NOT_FOUND||reason==ERROR_PATH_NOT_FOUND)break;
  }
  unsigned char page[4096];if(!page_read(output,page)||(image=destination(page))<0||!page_write(input,page)){result=error(L"The game returned an invalid launch request.");break;}has_input=1;
 }
cleanup:
 if(times)UnmapViewOfFile(times);
 if(clock_page)CloseHandle(clock_page);
 session_picture_close();
 for(size_t i=0;i<sizeof outputs/sizeof outputs[0];i++)free(outputs[i].base);
 session_log_end(&session_log);if(window)DestroyWindow(window);if(quit_event)CloseHandle(quit_event);
 if(!preserve_session){topspin_windows_characters_end(session);page_remove(input);page_remove(output);RemoveDirectoryW(pages);DeleteFileW(frozen);DeleteFileW(family_path);RemoveDirectoryW(session);}
#undef SESSION_ERROR
 return result;
}

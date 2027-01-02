#include "sprite_ui_admission.h"
/* Top Spin Xbox native Linux probe. Own integration: djultra64.
 * SDL/Vulkan and hardware integration follows DefJamFFNY-recomp (MIT).
 * A visible window is required: there is no automatic headless fallback.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* Include first among SDK headers. The tagged command API exports the
 * frame tag and the idle/cost helpers together. The earlier command stub
 * still needs the standalone tag declarations for host registration. */
#include "kernel/pc_commands.h"
#include "kernel/pc_match_commands.h"
#ifdef TOPSPIN_MATCH_SCENE
#include "match_scene.h"
static const uint32_t *match_batch_view(uint32_t at,uint32_t *limit)
{
    return topspin_scene_can_snapshot() ? pc_commands_view(at,limit) : NULL;
}
#endif
#ifdef PC_FRAME_TAG_VERSION
#define TOPSPIN_TAGGED_EXECUTOR 1
#include "kernel/pc_between_options.h"
#else
#include "kernel/pc_frame_tag.h"
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include "host_windows.h"
#include "display_dpi.h"
#endif
#include <unistd.h>
#include "host.h"
#include "host_shutdown.h"
#include "foreign_window.h"
#if TOPSPIN_FRAMEWORK_VIDEO_PROFILE == 2
#include "xdk_overlay_plane.h"
#endif
#include "window_canvas.h"
#include "pc_frame_queue.h"
#ifdef TOPSPIN_SCENE_RATE
#include "scene_rate_hooks.h"
#endif
#ifdef TOPSPIN_TRAINING_PAN
#include "training_pan.h"
#endif
#include "pc_music.h"
#include "menu_pc_sha256.h"
#include "window_geometry.h"
static int foreign_window;
static const char *video_driver;
static volatile sig_atomic_t parent_quit_requested;
static void request_parent_quit(int signal_number) {
    (void)signal_number;parent_quit_requested=1;
}
#include "cpu_probe.h"
#include "controls.h"
#include "frame_capture.h"
#include "black_frame_watch.h"
#include "render_config.h"
#ifdef TOPSPIN_SCENE_LIFECYCLE_OBSERVER
#include "scene_gpu_bridge.h"
#endif
#include "timing_trace.h"
#include "scheduler_lateness_trace.h"
#include "game_frame_wait.h"
#include "host_timing.h"
#include "present_timing_csv.h"
#include "physics_trace.h"
#include "render_trace.h"
#include "career_trace.h"
#ifndef _WIN32
#include "kernel_save_posix.h"
#endif
#ifdef TOPSPIN_PRIVATE_APPEARANCE_OBSERVER
#include "creator_appearance_import.h"
#include "creator_input_observer.h"
#include "playercreator_material_read_trace.h"
#include "material_coherence_startup.h"
#endif
#ifdef TOPSPIN_REPLAY_SAMPLER_OBSERVER
#include "replay_sample_capture.h"
#endif
#ifdef TOPSPIN_NATIVE_INPUT
#include "menu_input_actions.h"
#include "rumble_host.h"
#include "usb/usb_gamepad.h"
#endif
#ifdef TOPSPIN_NATIVE_PORTS_ADAPTER
#include "port_host.h"
#endif
#ifdef TOPSPIN_MENU_INPUT_OBSERVER
#include "menu_input_trace.h"
#endif
#ifdef TOPSPIN_MENU_HOST
#include "menu_disk_trace.h"
#include "menu_pc_entries.h"
#include "sprite_ui_graphics.h"
#include "menu_movie_capture.h"
static int menu_pc_enabled;
#endif
#ifdef TOPSPIN_PROMPT_IMAGE
#include "menu_prompt_runtime.h"
#endif
#include "image_handoff.h"
#ifdef _WIN32
#include "material_save_transaction.h"
#endif
#include "input/input_host.h"
#include "kernel/kernel.h"
#include "kernel/xbox_memory_layout.h"
#include "kernel/nv2a_flip.h"
#include "kernel/pc_display.h"
#include "kernel/pc_geometry.h"
#include "kernel/pc_texture_bindings.h"
#include "kernel/pc_material_state.h"
#include "d3d8_xbox.h"
#include "d3d8_vk.h"
#include "pc_vulkan.h"
#include "d3d8_vk_rt.h"
#include "d3d8_combiners.h"
#include "nv2a_pgraph_d3d11.h"
#include "apu.h"
#include "usb/ohci.h"

typedef void (*recomp_func_t)(void);
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern MCPXAPUState *g_apu_state;
extern void xbe_entry_point(void);
extern int recomp_dispatch_init(void);
extern void xbox_PinToGuestCore(void);
extern void guest_turn_interrupts_disable(void), guest_turn_interrupts_enable(void);
extern void guest_turn_set_code(const void *,size_t);
#ifndef _WIN32
extern const char __start_guest_code[],__stop_guest_code[];
#endif
extern bool apu_hook_handle_mmio(void *, uintptr_t, uint32_t, int);
extern void ac97_bm_init(ptrdiff_t);
extern int ac97_bm_owns_address(uint32_t), ac97_bm_handle_mmio(void *, uint32_t);
extern void nv2a_regs_init(ptrdiff_t);
static int host_timer_ready;
extern int nv2a_regs_owns_address(uint32_t), nv2a_regs_handle_mmio(void *, uint32_t);

static SDL_Window *window;
#ifdef _WIN32
/* A foreign HWND is never wrapped by SDL. Resolve the owning GDI source
 * to exactly one active physical target. Clones can have different rates. */
static void active_refresh(HMONITOR monitor,unsigned *num,unsigned *den) {
    MONITORINFOEXW info={.cbSize=sizeof info};
    UINT32 np=0,nm=0;
    if(!monitor || GetSystemMetrics(SM_REMOTESESSION) ||
       !GetMonitorInfoW(monitor,(MONITORINFO *)&info) ||
       GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&np,&nm)!=ERROR_SUCCESS ||
       !np || !nm || np>256 || nm>1024) return;
    DISPLAYCONFIG_PATH_INFO *paths=calloc(np,sizeof *paths);
    DISPLAYCONFIG_MODE_INFO *modes=calloc(nm,sizeof *modes);
    if(paths && modes && QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&np,paths,&nm,modes,NULL)==ERROR_SUCCESS) {
        unsigned matches=0;
        for(UINT32 i=0;i<np;++i) {
            DISPLAYCONFIG_PATH_INFO *p=paths+i;
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name={0};
            name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            name.header.size=sizeof name;
            name.header.adapterId=p->sourceInfo.adapterId;
            name.header.id=p->sourceInfo.id;
            if(DisplayConfigGetDeviceInfo(&name.header)!=ERROR_SUCCESS ||
               _wcsicmp(info.szDevice,name.viewGdiDeviceName)) continue;
            ++matches;
            DISPLAYCONFIG_PATH_TARGET_INFO *target=&p->targetInfo;
            if(!target->targetAvailable ||
               target->outputTechnology==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_VIRTUAL ||
               target->outputTechnology==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_MIRACAST ||
               target->outputTechnology==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER ||
               !target->refreshRate.Numerator || !target->refreshRate.Denominator) continue;
            *num=target->refreshRate.Numerator;
            *den=target->refreshRate.Denominator;
        }
        if(matches!=1) *num=*den=0;
    }
    free(modes);
    free(paths);
}
#endif

static void display_info(int width,int height,uintptr_t parent,int refresh) {
    static uintptr_t previous;
    static int old_w=-1,old_h=-1;
    static unsigned old_num,old_den,changes;
    uintptr_t display=0;
    unsigned num=0,den=0;
    const char *source="unknown";
    pc_frame_visible(width>0 && height>0);
    pc_vk_display_visible(width>0 && height>0);
#ifdef _WIN32
    if(parent) {
        HMONITOR monitor=MonitorFromWindow((HWND)parent,MONITOR_DEFAULTTONULL);
        display=(uintptr_t)monitor;
        if(!refresh && display==previous && old_w==width && old_h==height) return;
        active_refresh(monitor,&num,&den);
        if(den) source="win32-active-path";
    } else
#else
    (void)parent;
    (void)refresh;
#endif
    if(window) {
        SDL_DisplayID id=SDL_GetDisplayForWindow(window);
        display=id;
        const SDL_DisplayMode *mode=id ? SDL_GetCurrentDisplayMode(id) : NULL;
        const char *name=id ? SDL_GetDisplayName(id) : NULL;
        if(mode && name && video_driver && strcmp(video_driver,"dummy") &&
           strcmp(video_driver,"offscreen") && !getenv("GAMESCOPE_WAYLAND_DISPLAY") &&
           !SDL_strcasestr(name,"virtual") && !SDL_strcasestr(name,"headless") &&
           !SDL_strcasestr(name,"dummy") && mode->refresh_rate_numerator>0 &&
           mode->refresh_rate_denominator>0) {
            num=(unsigned)mode->refresh_rate_numerator;
            den=(unsigned)mode->refresh_rate_denominator;
            source="sdl-mode";
        }
    }
    if(display==previous && old_w==width && old_h==height && old_num==num && old_den==den) return;
    pc_vk_display_mode(num,den,display);
    previous=display;
    old_w=width; old_h=height; old_num=num; old_den=den;
    char rate[32]="unknown";
    if(den) snprintf(rate,sizeof rate,"%u/%u",num,den);
    if(++changes<=64)
        fprintf(stderr,"[DISPLAY] mode=%s drawable=%dx%d refresh=%s source=%s clock=60 change=%u\n",
                TOPSPIN_XBE_NAME,width,height,rate,source,changes);
}

/* 0 while the worker is running. Pass errors to the owning thread so it
 * can stop input and close the current traces before exiting. */
static atomic_int worker_error;
static _Atomic uint64_t drawable_extent;
static void publish_drawable(int w,int h) {
    /* The renderer must never see a width and a height from different events. */
    uint64_t pixels = w>0 && h>0 ? ((uint64_t)w << 32) | (uint32_t)h : 0;
    atomic_store(&drawable_extent,pixels);
}
static const char *game_dir, *xbe_path, *save_dir;
static atomic_uint_fast64_t frames;
static atomic_uint_fast64_t queued_frames, skipped_frames;
static atomic_int host_window_presented;
static uint32_t surface_event;
static FILE *frame_csv;
static uint64_t previous_present_ns;
static atomic_int dump_requested;
_Static_assert(ATOMIC_INT_LOCK_FREE==2,"Diagnostic signal needs lock-free atomic int");
extern void nv2a_pb_request_dump_next(void);
static void request_batch_dump(int sig) {
    (void)sig;
    atomic_store_explicit(&dump_requested,1,memory_order_relaxed);
}
typedef struct {
    void *instance, *surface;
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    int done, result;
} SurfaceRequest;

void host_fatal(const char *message) { fprintf(stderr, "[HOST] %s\n", message); }
/* The Vulkan backend uploads coherent host RAM through its own mapped-buffer
 * flushes. Publish guest stores here; never execute privileged host WBINVD. */
void recomp_cache_writeback(void) { atomic_thread_fence(memory_order_seq_cst); }
/* Ends the process with its log written, while all threads still run. */
static void stop_process(int status) {
#ifdef _WIN32
    topspin_windows_log_flush();
#else
    fflush(stderr);
#endif
    _exit(status);
}
recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }
void recomp_icall_fail_log(uint32_t va) {
    fprintf(stderr,"[ICALL] unresolved guest target %08x esp=%08x\n",va,g_esp);
    if(g_esp>=0x10000 && g_esp<0x04000000u)
        fprintf(stderr,"[ICALL] guest return=%08x ecx=%08x edx=%08x\n",
                *(const uint32_t*)((uintptr_t)g_xbox_mem_offset+g_esp),g_ecx,g_edx);
#ifdef _WIN32
    topspin_windows_backtrace();
#else
    void *trace[20]; int count=backtrace(trace,20);
    backtrace_symbols_fd(trace,count,STDERR_FILENO);
#endif
    stop_process(126);
}
void recomp_icall_not_code_log(uint32_t va) {
    fprintf(stderr,"[ICALL] target outside guest code %08x\n",va);
    recomp_icall_fail_log(va);
}
void recomp_unimpl(const char *text, uint32_t va) {
    if(topspin_cpu_probe_instruction(text,va,(uint8_t*)g_xbox_mem_offset)) return;
    if(!strcmp(text,"cli")) { guest_turn_interrupts_disable(); return; }
    if(!strcmp(text,"sti")) { guest_turn_interrupts_enable(); return; }
    fprintf(stderr,"[UNIMPLEMENTED] guest %08x: %s; stopping instead of ignoring it\n",va,text);
    stop_process(125);
}

static int handle_fault(uintptr_t host,void *context) {
    uint64_t delta = host - (uintptr_t)g_xbox_mem_offset;
    if (g_xbox_mem_offset && delta <= UINT32_MAX) {
        uint32_t va = (uint32_t)delta;
        if (va >= 0xFE800000u && va < 0xFE880000u &&
            apu_hook_handle_mmio(context,host,va,0)) return 1;
        if (xbox_OhciOwnsAddress(va) && xbox_OhciHandleMmio(context,va)) return 1;
        if (ac97_bm_owns_address(va) && ac97_bm_handle_mmio(context,va)) return 1;
        if (nv2a_regs_owns_address(va) && nv2a_regs_handle_mmio(context,va)) return 1;
    }
#ifdef _WIN32
    /* Linux reports from fault_handler, after its watchdog is armed. */
    fprintf(stderr,"[FAULT] host=%p guest=%08llx pc=%llx esp=%08x eax=%08x ecx=%08x edx=%08x\n",
            (void*)host,(unsigned long long)delta,(unsigned long long)HOST_PC(context),
            g_esp,g_eax,g_ecx,g_edx);
    uintptr_t module=(uintptr_t)GetModuleHandleW(NULL);
    fprintf(stderr,"[FAULT] image=%s module=%p pc_offset=%llx\n",TOPSPIN_XBE_NAME,(void*)module,
            (unsigned long long)((uintptr_t)HOST_PC(context)-module));
    topspin_windows_log_flush();
#endif
    return 0;
}
#ifdef _WIN32
static LONG CALLBACK fault_handler(EXCEPTION_POINTERS *exception) {
    if(exception->ExceptionRecord->ExceptionCode!=EXCEPTION_ACCESS_VIOLATION ||
       exception->ExceptionRecord->NumberParameters<2) return EXCEPTION_CONTINUE_SEARCH;
    return handle_fault((uintptr_t)exception->ExceptionRecord->ExceptionInformation[1],exception->ContextRecord)
        ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
#else
/* Stack-only text for the fatal path. Another thread can hold the stdio,
 * heap or loader lock when a fault stops this one. */
static size_t fault_text(char *line,size_t used,size_t size,const char *text) {
    while(*text&&used<size) line[used++]=*text++;
    return used;
}
static size_t fault_hex(char *line,size_t used,size_t size,uint64_t value,unsigned digits) {
    while(digits<16&&value>>(4*digits)) digits++;
    while(digits&&used<size) line[used++]="0123456789abcdef"[(value>>(4*--digits))&15u];
    return used;
}
static void report_fault(uintptr_t host,void *context) {
    char line[320]; size_t used=0,sent=0;
#define FAULT_FIELD(name,value,digits) \
    used=fault_hex(line,fault_text(line,used,sizeof(line),name),sizeof(line),(value),(digits))
    FAULT_FIELD("[FAULT] host=0x",host,1);
    FAULT_FIELD(" guest=",(uint64_t)host-(uintptr_t)g_xbox_mem_offset,8);
    FAULT_FIELD(" pc=",HOST_PC(context),1);
    FAULT_FIELD(" esp=",g_esp,8); FAULT_FIELD(" eax=",g_eax,8);
    FAULT_FIELD(" ecx=",g_ecx,8); FAULT_FIELD(" edx=",g_edx,8);
#undef FAULT_FIELD
    used=fault_text(line,used,sizeof(line),"\n[FAULT] image=" TOPSPIN_XBE_NAME "\n");
    while(sent<used) {
        ssize_t wrote=write(STDERR_FILENO,line+sent,used-sent);
        if(wrote<0 && errno==EINTR) continue;
        if(wrote<=0) break;
        sent+=(size_t)wrote;
    }
}
static void fault_handler(int sig,siginfo_t *info,void *context) {
    if(handle_fault((uintptr_t)info->si_addr,context)) return;
    /* The process is ending. Arm the watchdog before any output, so nothing
     * below can keep it alive. SIG_IGN first discards an older pending alarm;
     * the launcher may have left SIGALRM blocked or ignored. */
    struct sigaction action={0}; sigset_t set;
    sigemptyset(&action.sa_mask);
    action.sa_handler=SIG_IGN; sigaction(SIGALRM,&action,NULL);
    alarm(3);
    action.sa_handler=SIG_DFL; sigaction(SIGALRM,&action,NULL);
    sigemptyset(&set); sigaddset(&set,SIGALRM);
    pthread_sigmask(SIG_UNBLOCK,&set,NULL);
    report_fault((uintptr_t)info->si_addr,context);
    /* Best effort: a damaged stack or a held loader lock can stop this. */
    void *trace[32]; int count=backtrace(trace,32);
    backtrace_symbols_fd(trace,count,STDERR_FILENO);
    _exit(128+sig);
}
#endif

static int create_surface(void *instance, void *surface, void *unused) {
    (void)unused;
    SurfaceRequest request={.instance=instance,.surface=surface,
        .mutex=PTHREAD_MUTEX_INITIALIZER,.condition=PTHREAD_COND_INITIALIZER};
    SDL_Event event={0}; event.type=surface_event; event.user.data1=&request;
    pthread_mutex_lock(&request.mutex);
    if(!SDL_PushEvent(&event)) { pthread_mutex_unlock(&request.mutex); return 0; }
    while(!request.done) pthread_cond_wait(&request.condition,&request.mutex);
    pthread_mutex_unlock(&request.mutex);
    pthread_mutex_destroy(&request.mutex); pthread_cond_destroy(&request.condition);
    return request.result;
}
static void drawable_size(int *w,int *h,void *unused) {
    (void)unused;
    uint64_t pixels=atomic_load(&drawable_extent);
    *w=(int)(pixels>>32); *h=(int)(uint32_t)pixels;
}
static int select_render_surface(const PgraphRenderSurface *surface) {
    if(!surface) return d3d8_vk_rt_select(NULL);
    D3D8VkTarget target={surface->color,surface->zeta,surface->width,surface->height,
        surface->color_pitch,surface->zeta_pitch,surface->format,
        surface->clip_x,surface->clip_y,surface->clip_width,surface->clip_height,
        surface->extent_is_minimum};
    return d3d8_vk_rt_select(&target);
}
static int bind_texture_alias(unsigned stage,uint32_t guest_addr,uint32_t width,
                              uint32_t height,uint32_t format,uint32_t pitch) {
    return d3d8_vk_rt_bind_pitched(stage,guest_addr,width,height,format,pitch);
}
static void set_polygon_offset(int enabled,float factor,float units) {
    d3d8_vk_set_polygon_offset(enabled,factor,units);
}
static void set_shadow_func(uint32_t func) {
    d3d8_combiners_set_shadow_func(func);
    static int trace=-1;
    static unsigned shown;
    if(trace<0) trace=getenv("TOPSPIN_SHADOW_TRACE")!=NULL;
    if(trace && shown++<8)
        fprintf(stderr,"[SHADOW] guest depth function=%u (raw NV097 1E6C)\n",func);
}
static void set_texture_shader_control(uint32_t dotmapping,uint32_t otherstageinput) {
    d3d8_combiners_set_texture_shader_control(dotmapping,otherstageinput);
    static int trace=-1;
    static unsigned shown;
    if(trace<0) trace=getenv("TOPSPIN_SHADOW_TRACE")!=NULL;
    if(trace && shown++<4)
        fprintf(stderr,"[TEXTURE-SHADER] guest dotmapping=%08X otherstageinput=%08X\n",
            dotmapping,otherstageinput);
}
static void set_texture_control(unsigned stage,uint32_t control,uint32_t key,int key_known) {
    d3d8_combiners_set_texture_control(stage,control,key,key_known);
}
/* The title draws into surfaces of its own and each finished one is copied to
 * the canvas, which keeps the last of them. An image to be left out is not
 * copied, so that one is presented again at the same time and in its place. */
static int canvas_kept, repeating;
static void stage_present_surface(uint32_t color) {
    repeating=pc_frame_take_hold() && canvas_kept;
    pc_vk_stage_display(repeating ? 0 : color);
}
static void select_present_surface(uint32_t color) {
    static unsigned misses;
    if(repeating) {
        repeating=0;
        if(pc_vk_select_display(0)>0) { pc_frame_held(); return; }
    }
    int selected=pc_vk_select_display(color);
    canvas_kept=selected>0 && color;
    if(selected<=0) {
        if(++misses<=4 || misses%300==0)
            fprintf(stderr,"[PRESENT] display allocation %08x unavailable (result=%d count=%u), using main canvas\n",
                    color,selected,misses);
        pc_vk_select_display(0);
    }
}
static uint32_t guest_swap_count(void) {
    if(strcmp(TOPSPIN_XBE_NAME,"TopSpin(Game).xbe")) return 0;
    uint32_t device=*(volatile uint32_t*)((uintptr_t)g_xbox_mem_offset+0x1b9438u);
    if(device<0x10000u || device>0x04000000u-0x3000u) return 0;
    /* D3D_Swap increments this at 1B6400; GetSwapCount returns it at 1B647B. */
    return *(volatile uint32_t*)((uintptr_t)g_xbox_mem_offset+device+0x2468u);
}
static uint32_t guest_present_interval(void) {
    if(strcmp(TOPSPIN_XBE_NAME,"TopSpin(Game).xbe")) return 0;
    return *(volatile uint32_t*)((uintptr_t)g_xbox_mem_offset+0x1b939cu);
}
static void trace_miniport(uint64_t total_frames) {
    static int enabled=-1;
    if(enabled<0) enabled=getenv("TOPSPIN_MINIPORT_TRACE")!=NULL;
    if(!enabled || !total_frames || strcmp(TOPSPIN_XBE_NAME,"TopSpin(Game).xbe")) return;
    const uint32_t device=*(volatile uint32_t*)((uintptr_t)g_xbox_mem_offset+0x1b9438u);
    if(device<0x10000u || device>0x04000000u-0x3000u) return;
    const volatile uint32_t *mini=(const volatile uint32_t*)((uintptr_t)g_xbox_mem_offset+device+0x1c18u);
    fprintf(stderr,"[MINIPORT] frames=%llu swaps=%u vblank=%u consumer=%u producer=%u "
        "slots={%u,%u,%08x},{%u,%u,%08x} PCRTC=%x/%x PMC-enable=%x\n",
        (unsigned long long)total_frames,guest_swap_count(),mini[0x1c0/4],mini[0x1bc/4],mini[0x1cc/4],
        mini[0x174/4],mini[0x178/4],mini[0x17c/4],
        mini[0x180/4],mini[0x184/4],mini[0x188/4],
        xbox_Nv2aRegRead(0xfd600100u),xbox_Nv2aRegRead(0xfd600140u),
        xbox_Nv2aRegRead(0xfd000140u));
}
/* Only the render owner consumes events. At exit close admission first,
 * then take over only when no present/drain is in progress. In particular
 * the SDL thread must never wait for an executor requesting a surface. */
static pthread_mutex_t present_lock = PTHREAD_MUTEX_INITIALIZER;
enum { FRAME_RUNNING, FRAME_CLOSING, FRAME_REPORTED };
static atomic_int frame_closing;
static uint32_t worker_number(const char *key);

/* A supervisor-owned anonymous page, never part of the launch page or
 * save data. The parent reads these two words only after process exit. */
static void publish_endpoints(const uint64_t times[2]) {
    uint32_t channel=worker_number("TOPSPIN_HANDOFF_CLOCK");
    if(!channel) return;
#ifdef _WIN32
    void *view=MapViewOfFile((HANDLE)(uintptr_t)channel,FILE_MAP_WRITE,0,0,16);
    if(view) {
        memcpy(view,times,16);
        UnmapViewOfFile(view);
    }
#else
    int fd=(int)channel;
    struct stat info;
    const int required=F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL;
    int seals=fcntl(fd,F_GET_SEALS);
    if(fd>2 && seals>=0 && (seals&required)==required && !fstat(fd,&info) &&
       S_ISREG(info.st_mode) && !info.st_nlink && info.st_size==16) {
        ssize_t written=pwrite(fd,times,16,0);
        (void)written;
    }
#endif
}

static uint64_t title_present;          /* number of the title's last picture */

/* The clock only moves for as long as the renderer asks for it. */
static void follow_display(void) {
    PcDisplayClock clock;
    PcVkClockTarget target;
    pc_display_clock(&clock);
    if(clock.ticks && pc_vk_pace(clock.moved_ns,clock.spent_ns,&target))
        pc_display_steer(target.shift_ns,target.generation,target.expires_ns);
    else pc_display_hold();
}

/* One of the title's images in the counts of the host, once it is known what
 * became of it. For one that is kept that is later than its present. */
typedef struct {
    uint64_t frame, exec_ns, fence_ns;
    uint32_t interval, shaders, pipelines, swaps, asked;
} HostImage;
static HostImage kept_image;
static void count_image(const HostImage *i, uint64_t now, PcVkResult result) {
    pc_frame_stats_present(TOPSPIN_XBE_NAME,now,i->interval?i->interval:(i->asked&7u),
                           i->exec_ns,i->fence_ns,i->shaders,i->pipelines,
                           result==PC_VK_QUEUED || result==PC_VK_OFFSCREEN);
    if(result==PC_VK_QUEUED){
        atomic_fetch_add(&queued_frames,1);
        atomic_store(&host_window_presented,1);
    }else if(result==PC_VK_SKIPPED){
        atomic_fetch_add(&skipped_frames,1);
    }
    /* Frame IDs retain their simulation order. A gap in the window CSV
     * represents a missed image, never an extra successful presentation. */
    if(frame_csv && (result==PC_VK_QUEUED || result==PC_VK_OFFSCREEN)){
        topspin_present_csv_row(frame_csv,i->frame,now,previous_present_ns?now-previous_present_ns:0,
                                i->swaps,i->asked);
        previous_present_ns=now;
    }
    topspin_timing_trace_present(now,i->frame,i->swaps,UINT64_MAX);
}
static void count_kept(const PcVkFrameEvent *e) {
    if(!kept_image.frame) return;
    const uint64_t now=SDL_GetTicksNS(), clock=pc_frame_clock_ns();
    count_image(&kept_image,now-(clock>e->time_ns ? clock-e->time_ns : 0),(PcVkResult)e->result);
    kept_image.frame=0;
}

static void drain_frame_events(void) {
    PcVkFrameEvent events[16];
    uint64_t lost=0;
    unsigned n;
    do {
        n=pc_vk_frame_events(events,16,&lost);
        for(unsigned i=0;i<n;++i) {
            pc_frame_gpu_event(events+i);
            if(events[i].later) count_kept(events+i);
        }
    } while(n==16);
    pc_frame_drain_done(lost);
}

/* Windows destroys this mode's view with the process. Leave its last image,
 * or black, in the window that the next mode will use. The render owner must
 * be out of present for an image. Without a next mode there is nothing to do. */
static void keep_last_image(int readable) {
#ifdef _WIN32
    if(!foreign_window || !topspin_image_handoff_saved()) return;
    if(topspin_windows_hold_image(readable ? pc_vk_last_picture : NULL,"the renderer was busy")) return;
    /* A thread is still inside the driver. The launch page is complete and the
     * log is all that is left, so do not run the driver's own exit code. */
    topspin_windows_log_flush();
    TerminateProcess(GetCurrentProcess(),0);
#else
    (void)readable;
#endif
}

static void report_frame_stats(int leaving) {
    int state=FRAME_RUNNING;
    if(!atomic_compare_exchange_strong(&frame_closing,&state,FRAME_CLOSING)) {
        /* Firmware exit and window close can race to terminate the process.
         * Let the first caller publish the endpoints, with a bounded grace
         * period in case the owner is blocked in the driver. */
        uint64_t start=SDL_GetTicks();
        while(atomic_load(&frame_closing)!=FRAME_REPORTED && SDL_GetTicks()-start<250)
            SDL_Delay(1);
        return;
    }
    uint64_t shutdown=pc_frame_clock_ns();
    pc_vk_shutdown();
#ifdef TOPSPIN_MATCH_SCENE
    topspin_scene_delivery_report();
    pc_display_report();
    pc_commands_batch_report();
#endif
    uint64_t vk_done=pc_frame_clock_ns();
    for(unsigned retry=0; pthread_mutex_trylock(&present_lock); ++retry) {
        if(retry==50) {
            fputs("[FRAME-PACING] shutdown=owner-busy\n",stderr);
            if(leaving) keep_last_image(0);
            atomic_store(&frame_closing,FRAME_REPORTED);
            return;
        }
        SDL_Delay(1);
    }
    drain_frame_events();
    if(kept_image.frame) {
        /* The last of a replay was still to come. */
        pc_frame_kept_lost();
        count_image(&kept_image,SDL_GetTicksNS(),PC_VK_SKIPPED);
        kept_image.frame=0;
    }
    /* Admission is closed. No further present can mutate the final totals. */
    pthread_mutex_unlock(&present_lock);
    PcFrameTagCounts counts;
    pc_frame_tag_counts(&counts);
    fprintf(stderr,"[FRAME-PACING] marks=%llu overflow=%llu unknown=%llu mixed=%llu ambiguous=%llu\n",
            (unsigned long long)counts.marks,(unsigned long long)counts.overflow,
            (unsigned long long)counts.unknown,(unsigned long long)counts.mixed,
            (unsigned long long)counts.ambiguous);
    pc_frame_stats_report(TOPSPIN_XBE_NAME);
    PcDisplayClock clock;
    pc_display_clock(&clock);
    if(clock.ticks) {
        const char *scanout=getenv("RECOMP_SCANOUT"), *steer=getenv("RECOMP_SCANOUT_CLOCK");
        fprintf(stderr,"[DISPLAY-CLOCK] mode=%s epoch=%llu ticks=%llu elapsed_ms=%.3f ticks_per_s=%.3f"
                " last_ns=%llu skipped=%llu skipped_ms=%.3f phase_ms=%.3f moved_ms=%.3f spent_ms=%.3f"
                " scanout=%s steer_requested=%d\n",TOPSPIN_XBE_NAME,(unsigned long long)clock.epoch,
                (unsigned long long)clock.ticks,(double)clock.elapsed_ns/1e6,
                clock.elapsed_ns ? (double)(clock.ticks-1)*1e9/(double)clock.elapsed_ns : 0,
                (unsigned long long)clock.last_ns,(unsigned long long)clock.skipped,(double)clock.skipped_ns/1e6,
                (double)clock.phase_ns/1e6,(double)clock.moved_ns/1e6,(double)clock.spent_ns/1e6,
                scanout?scanout:"default",steer && !strcmp(steer,"1"));
    }
    uint64_t times[2];
    pc_frame_worker_finish(shutdown,vk_done,times);
    publish_endpoints(times);
    if(leaving) keep_last_image(1);
    atomic_store(&frame_closing,FRAME_REPORTED);
}
/* The title itself ends this image. Every other end closes the game. */
static void report_leaving(void) { report_frame_stats(1); }

static void present(void) {
    uint8_t rgb[768];
    if (topspin_take_display_curve(rgb)) pc_vk_set_display_curve(rgb);
#if TOPSPIN_FRAMEWORK_VIDEO_PROFILE == 2
    topspin_overlay_before_present();
#endif
    /* Execute the runtime dump request on its GPU executor, not in the signal
     * handler or SDL thread. A reference dump changes this one frame's cost. */
    if(atomic_exchange_explicit(&dump_requested,0,memory_order_relaxed))
        nv2a_pb_request_dump_next();
    PcVkFrame canvas;
    pthread_mutex_lock(&present_lock);
    if(atomic_load(&frame_closing)) { pthread_mutex_unlock(&present_lock); return; }
    title_present=pc_frame_take_present();
    pc_vk_identify_present(title_present);
    PcVkResult result=pc_vk_present(&canvas);
    if(result==PC_VK_QUEUED) follow_display();
    else pc_display_hold();
    uint64_t now=SDL_GetTicksNS();
    uint64_t exec_ns=PC_FRAME_NS_UNKNOWN,fence_ns=PC_FRAME_NS_UNKNOWN;
    uint32_t interval=0, shaders=0, pipelines=0;
    if(result!=PC_VK_FAILED) {
        interval=nv2a_pb_frame_timing(&exec_ns);
        fence_ns=pc_vk_frame_timing(&shaders,&pipelines);
    }
    pc_frame_post_return(now,exec_ns,shaders,pipelines,result);
    drain_frame_events();
    if(result==PC_VK_FAILED) {
        pthread_mutex_unlock(&present_lock);
        if(!pc_vk_stopping()) fputs("[PRESENT] Vulkan frame failed\n",stderr);
        return;
    }
    uint64_t frame=atomic_fetch_add(&frames,1)+1;
    const HostImage image={.frame=frame,.exec_ns=exec_ns,.fence_ns=fence_ns,.interval=interval,.shaders=shaders,
                           .pipelines=pipelines,.swaps=guest_swap_count(),.asked=guest_present_interval()};
    /* Shutdown consumes a kept image and finalizes these same counters. */
    if(result==PC_VK_KEPT) kept_image=image;
    else count_image(&image,now,result);
    pthread_mutex_unlock(&present_lock);
    topspin_frame_capture_after_present(&canvas,now,frame);
    if(topspin_black_frame_watch_after_present(&canvas,now,frame)){
        extern void nv2a_pb_dump_present_history(uint64_t,uint64_t);
        nv2a_pb_dump_present_history(frame,now);
        nv2a_pb_request_dump_next();
    }
}

/* A picture between two of the title's. It has no number and is in no count of
 * the title's frames, but in those of the window and the display. */
static int present_between(int now) {
    if(repeating || !canvas_kept || atomic_load(&frame_closing)) return 0;
    if(!now) return 1;
    /* It is not worth a wait: the title's next image could come late. */
    if(pthread_mutex_trylock(&present_lock)) return -1;
    if(atomic_load(&frame_closing)) { pthread_mutex_unlock(&present_lock); return 0; }
    pc_vk_identify_between(title_present);
    const PcVkResult result=pc_vk_present_between(NULL);
    pthread_mutex_unlock(&present_lock);
    return result==PC_VK_QUEUED || result==PC_VK_OFFSCREEN;
}

#if TOPSPIN_FRAMEWORK_VIDEO_PROFILE == 2
static void present_idle_movie(void) {
    /* Only the idle service bypasses the tagged PGRAPH callback. */
#ifdef TOPSPIN_TAGGED_EXECUTOR
    nv2a_pb_idle_present();
#endif
    present();
}
#endif

/* These addresses were matched against the identical 50 original bytes in
 * each image, then translated through that image's section table. The bridge
 * still validates all 50 bytes before accepting any instruction. */
typedef struct {const char *name; uint32_t probe,device,image;} ImageProfile;
static const ImageProfile *image_profile(void) {
    static const ImageProfile probes[]={
        {"default.xbe",0x000b5e75,0x000674d8,PC_IMAGE_BOOT},
        {"TopSpin(Menu).xbe",0x001a8595,0x00166058,PC_IMAGE_MENU},
        {"TopSpin(Game).xbe",0x001d3d75,0x001b9438,PC_IMAGE_GAME},
        {"TopSpin(Career).xbe",0x0019130a,0x00157638,PC_IMAGE_CAREER},
        {"TopSpin(Training).xbe",0x001dfe95,0x001c5548,PC_IMAGE_TRAINING},
        {"TopSpin(PlayerCreator).xbe",0x001a29f5,0x00168c68,PC_IMAGE_PLAYER_CREATOR},
        {"TopSpin(Shop).xbe",0x0018d7ca,0x00153b08,PC_IMAGE_SHOP},
        {"TopSpin(Online).xbe",0x002a9b15,0x0026fa18,PC_IMAGE_ONLINE},
        {"TopSpin(Stop).xbe",0x0006fe01,0x000601c8,PC_IMAGE_STOP}
    };
    for(unsigned i=0;i<sizeof(probes)/sizeof(*probes);i++)
        if(!strcmp(TOPSPIN_XBE_NAME,probes[i].name)) return &probes[i];
    return NULL;
}

static uint32_t worker_number(const char *key) {
    const char *value=getenv(key);
    if(!value || !*value || strspn(value,"0123456789")!=strlen(value)) return 0;
    unsigned long long n=strtoull(value,NULL,10);
    return n<=UINT32_MAX ? (uint32_t)n : 0;
}

static void device_failure(const char *operation,int32_t result,void *user) {
    (void)user;
    /* The render thread can hold runtime locks. Avoid re-entering the device
     * or publishing a partially completed save after a terminal GPU failure. */
    fprintf(stderr,"[HOST] Vulkan stopped in %s (result %d), image %s\n",
            operation,(int)result,TOPSPIN_XBE_NAME);
    stop_process(124);
}

static void start_compatibility_hub(void) {
    xbox_HostInputOnPadSlot(xbox_UsbSetPadCount);
    xbox_UsbSetPadCount(xbox_HostInputPlayerCount());
    xbox_OhciInit();
}

static void *run_guest(void *unused) {
    (void)unused;
    FILE *file=fopen(xbe_path,"rb");
    if(!file) { perror(xbe_path); atomic_store(&worker_error,2); return NULL; }
    fseek(file,0,SEEK_END); long length=ftell(file); rewind(file);
    void *bytes=length>0?malloc((size_t)length):NULL;
    if(!bytes || fread(bytes,1,(size_t)length,file)!=(size_t)length) {
        host_fatal("Cannot read the complete XBE"); fclose(file); free(bytes);
        atomic_store(&worker_error,2); return NULL;
    }
    fclose(file);
    fprintf(stderr,"[HOST] Loading %s (%ld bytes)\n",xbe_path,length);
    const ImageProfile *profile=image_profile();
    int private_port=0;
#if defined(TOPSPIN_MATCH_SCENE) && defined(TOPSPIN_PC_COMMANDS) && defined(TOPSPIN_NATIVE_INPUT)
    const char *submit=getenv("TOPSPIN_NATIVE_SUBMIT");
    if (profile && topspin_scene_can_snapshot() && !(submit && *submit=='0') &&
        menu_pc_sha_is(bytes,(size_t)length,TOPSPIN_INPUT_SHA256)) {
        pc_port_enable();
        pc_match_timeline(topspin_scene_timeline);
        private_port=1;
        fputs("[PC-PORT] private cursors and completion timeline enabled\n",stderr);
    }
#endif
    if(profile) {
        /* Three independently matched XDK fence/get-reference functions per
         * image agree on this device global and the +2C/+30 layout. See
         * tools/image_profiles.py. Register before starting the GPU worker. */
        if (!private_port) {
            xbox_Nv2aMirrorFence(profile->device,0x2cu,0x30u);
            xbox_Nv2aSetFencePatternShift(0);
        }
        const char *flip_sync=getenv("TOPSPIN_FLIP_SYNC");
        nv2a_flip_enable(!(flip_sync && !strcmp(flip_sync,"0")));
    }
    if(!xbox_MemoryLayoutInit(bytes,(size_t)length)) {
        host_fatal("Guest memory initialization failed"); free(bytes);
        atomic_store(&worker_error,2); return NULL;
    }
#ifdef TOPSPIN_NATIVE_INPUT
    const int pc_input = topspin_native_input_init(bytes,(size_t)length);
    /* The direct reader already verified this image. Verify independently
     * when no controller transport is active or input diagnostics are on. */
    const int pc_image = profile &&
        (pc_input || menu_pc_sha_is(bytes,(size_t)length,TOPSPIN_INPUT_SHA256));
#ifdef TOPSPIN_MUSIC_WRAPPER
    pc_music_init(pc_image);
#endif
#ifdef TOPSPIN_SCENE_RATE
    topspin_scene_rate_init(pc_image,topspin_render_cinematic_fps());
#endif
    const int pc_queue = topspin_frame_queue_init(pc_image && nv2a_flip_enabled());
    const int pc_tick = pc_queue && topspin_display_init(profile->device);
#if defined(TOPSPIN_MATCH_SCENE) && defined(TOPSPIN_PC_COMMANDS)
    const char *requests=getenv("TOPSPIN_NATIVE_FRAME_REQUESTS");
    if (private_port && pc_tick && !(requests && !strcmp(requests,"0"))) {
        pc_flip_private();
        pc_display_attach(topspin_frame_pump);
        pc_match_notifications(pc_display_post);
    }
#endif
    fprintf(stderr,"[DISPLAY] %s queue=%s clock=%s\n", TOPSPIN_XBE_NAME,
            pc_queue ? "PC" : "compatibility", pc_tick ? "PC" : "compatibility");
    usb_gamepad_set_native_reads(pc_input);
    const int pc_rumble = topspin_native_rumble_init(pc_input);
    fprintf(stderr, "[INPUT] %s vibration=%s\n", TOPSPIN_XBE_NAME, pc_rumble ? "PC" : "compatibility");
    fprintf(stderr, "[INPUT] %s reader=%s\n", TOPSPIN_XBE_NAME, pc_input ? "PC" : "compatibility");
#ifdef TOPSPIN_NATIVE_PORTS_ADAPTER
    const int pc_ports = topspin_native_ports_init(bytes,(size_t)length,pc_input,pc_rumble);
    fprintf(stderr, "[INPUT] %s ports=%s\n", TOPSPIN_XBE_NAME, pc_ports ? "PC" : "compatibility");
#endif
#endif
#ifdef TOPSPIN_MENU_HOST
    topspin_menu_disk_trace_init(bytes,(size_t)length);
    topspin_career_trace_menu_init(bytes, (size_t)length);
#endif
    free(bytes);
    g_xbox_mem_offset=xbox_GetMemoryOffset();
    fprintf(stderr,"[CPU] Validated D3DX ID/MMX probe bridge at %08x: %s\n",
            profile?profile->probe:0,topspin_cpu_probe_validate_at(
                (uint8_t*)g_xbox_mem_offset,profile?profile->probe:0)?
                "enabled":"unrecognized; disabled");
    g_apu_state=mcpx_apu_init_standalone((uint8_t*)g_xbox_mem_offset);
#ifdef TOPSPIN_NATIVE_PORTS_ADAPTER
    topspin_controller_transport(start_compatibility_hub);
#else
    start_compatibility_hub();
#endif
    xbox_SetAc97PageOwner(ac97_bm_owns_address);
    ac97_bm_init(g_xbox_mem_offset);
    nv2a_regs_init(g_xbox_mem_offset);
#if defined(TOPSPIN_NATIVE_INPUT) && defined(TOPSPIN_PC_COMMANDS)
    const int pc_submit = pc_image && (private_port || nv2a_regs_owns_address(0xfd100410u)) &&
        pc_commands_start(xbox_Nv2aRegRead, host_timer_ready);
    fprintf(stderr, "[DISPLAY] %s command submission=%s\n", TOPSPIN_XBE_NAME,
            pc_submit ? "PC" : "compatibility");
#ifdef TOPSPIN_MATCH_SCENE
    if (pc_submit && topspin_scene_can_snapshot() && pc_commands_tagging() &&
        pc_commands_enable_batches((const void *)((uintptr_t)g_xbox_mem_offset+0x80000000u))) {
        pc_match_batch_source(match_batch_view);
        if (private_port) pc_match_packet_source(pc_commands_copy);
    }
#endif
    if (pc_image && pc_geometry_install(pc_geometry_execute))
        fprintf(stderr, "[DISPLAY] %s PC geometry spans available\n", TOPSPIN_XBE_NAME);
    if (pc_image && pc_textures_install(pc_textures_execute))
        fprintf(stderr, "[DISPLAY] %s PC texture bindings available\n", TOPSPIN_XBE_NAME);
    if (pc_image && pc_material_state_install(pc_material_state_execute))
        fprintf(stderr, "[DISPLAY] %s PC material state available\n", TOPSPIN_XBE_NAME);
#endif
    /* Layout coordinates stay fixed. The configured raster and output
     * dimensions are resolved independently by the PC renderer. */
    pthread_mutex_lock(&present_lock);
    if(atomic_load(&frame_closing)) { pthread_mutex_unlock(&present_lock); return NULL; }
#if defined(TOPSPIN_NATIVE_INPUT) && defined(TOPSPIN_PC_COMMANDS) && defined(TOPSPIN_TAGGED_EXECUTOR)
    /* Training publishes individually marked pictures. It never borrows a
     * replay slot or guesses a pan from unmarked work in a lesson. */
    const int pc_route = pc_image && pc_queue && pc_tick && pc_submit && pc_commands_tagging();
    const int match_between = pc_route && profile->image==PC_IMAGE_GAME;
    int pc_between = match_between;
#ifdef TOPSPIN_TRAINING_PAN
    pc_between = topspin_training_init(pc_route && profile->image==PC_IMAGE_TRAINING ?
                                       pc_between_requested().mode : 0);
#endif
    pc_vk_between_pairs(match_between && pc_between_requested().replays);
#endif
    PcVkResult startup=pc_vk_set_raster_fit(topspin_render_fit)
        ? topspin_open_window_canvas(foreign_window,video_driver) : PC_VK_FAILED;
    if(startup==PC_VK_QUEUED) {
        /* The first independent Wayland commit has no guest presentation. */
        pc_frame_post_return(SDL_GetTicksNS(),PC_FRAME_NS_UNKNOWN,0,0,startup);
        drain_frame_events();
    }
    pthread_mutex_unlock(&present_lock);
    if(startup==PC_VK_FAILED) {
        host_fatal("Vulkan canvas initialization failed.");
        atomic_store(&worker_error,TOPSPIN_VULKAN_STARTUP_ERROR);
        return NULL;
    }
    if(startup==PC_VK_QUEUED)
        atomic_store(&host_window_presented,1);
    pgraph_d3d11_init(); pgraph_d3d11_set_frame_end_callback(present);
#if defined(TOPSPIN_NATIVE_INPUT) && defined(TOPSPIN_PC_COMMANDS) && defined(TOPSPIN_TAGGED_EXECUTOR)
    if(pc_between) pgraph_d3d11_set_between_callback(present_between);
#endif
#if TOPSPIN_FRAMEWORK_VIDEO_PROFILE == 2
    if (!topspin_overlay_start(present_idle_movie))
        fputs("[VIDEO] video composition unavailable, continuing without the intro plane\n",stderr);
#endif
    xbox_kernel_init(); xbox_path_init(game_dir,save_dir);
    if(!topspin_image_handoff_init()) {
        host_fatal("Invalid image handoff configuration");
        atomic_store(&worker_error,2); return NULL;
    }
    xbox_SetPreExitCallback(report_leaving);
    xbox_kernel_bridge_init();
    g_esp=XBOX_STACK_TOP;
    if(!recomp_dispatch_init()) host_fatal("Flat dispatch unavailable; using generated fallback");
    xbox_WatchdogStart(); xbox_PinToGuestCore();
    fprintf(stderr,"[HOST] Entering %s with a 1280x720 logical canvas\n",TOPSPIN_XBE_NAME);
    xbe_entry_point();
    host_fatal("Guest entry point returned"); atomic_store(&worker_error,2); return NULL;
}

/* Flush diagnostic output on both a user quit and a failed worker. The
 * supervisor must receive the failure before it can start another image. */
static void host_stop(int status) {
    report_frame_stats(0);
#ifdef TOPSPIN_TAGGED_EXECUTOR
    /* _exit bypasses both firmware return and normal executor teardown. */
    nv2a_pb_cost_report();
#endif
    topspin_host_input_shutdown();
    uint64_t elapsed=SDL_GetTicksNS();
    topspin_timing_trace_poll(elapsed,1);
    if(topspin_scheduler_lateness_active()) (void)topspin_scheduler_lateness_poll(elapsed,1);
    topspin_physics_trace_poll(elapsed,1);
    topspin_render_trace_poll(elapsed,1);
    topspin_career_trace_poll();
#ifdef TOPSPIN_MENU_HOST
    topspin_menu_movie_capture_poll();
#endif
#ifdef TOPSPIN_MENU_INPUT_OBSERVER
    topspin_menu_input_trace_poll();
#endif
#ifdef TOPSPIN_REPLAY_SAMPLER_OBSERVER
    topspin_replay_sample_capture_poll(elapsed,1);
#endif
    if(frame_csv) fflush(frame_csv);
    stop_process(status);
}
static void host_quit(void) { host_stop(0); }

#ifdef _WIN32
int wmain(int argc,wchar_t **wide_argv) {
    maxspin_display_dpi();
    char **argv=topspin_windows_utf8_argv(argc,wide_argv);if(!argv)return 2;
#else
int main(int argc,char **argv) {
#endif
#ifdef TOPSPIN_MATCH_SCENE
    /* Setup asks the actual Game executable to populate the driver's cache.
     * No guest, audio, input, display surface or saved game is opened. */
    if (argc==2 && !strcmp(argv[1],"--prewarm-court")) {
        pc_vk_select_match();
        if (!pc_vk_match_stats(NULL)) return 3;
        /* Canvas setup loads the recipes. The registered exit handler
         * flushes the validated device-specific cache before returning. */
        return pc_vk_open_canvas(64,64) ? 0 : 4;
    }
#endif
    /* Read-only startup query for the persistent owner. Before SDL, GPU,
     * guest memory, assets or saves; stdout has one machine-readable object. */
    if(argc==2 && !strcmp(argv[1],"--query-video-size")) {
        if(!topspin_configure_render_scale()) return 2;
        unsigned width,height;topspin_render_output_size(&width,&height);
        printf("{\"width\":%u,\"height\":%u}\n",width,height);return 0;
    }
    if(argc!=4) { fprintf(stderr,"Usage: %s game-directory image.xbe save-directory\n",argv[0]); return 2; }
    if (!strcmp(TOPSPIN_XBE_NAME,"TopSpin(Game).xbe")) {
        pc_vk_select_match();
        if (pc_vk_match_stats(NULL)) {
            pc_match_fifo_install(pc_match_execute);
#ifdef TOPSPIN_MATCH_SCENE
            topspin_scene_start();
            topspin_scene_delivery();
#endif
        }
    }
    pc_vk_clock_connect(pc_display_generation);
    uint64_t worker_start=pc_frame_clock_ns();
    game_dir=argv[1]; xbe_path=argv[2]; save_dir=argv[3];
    const char *name=strrchr(xbe_path,'/');
#ifdef _WIN32
    const char *backslash=strrchr(xbe_path,'\\');if(backslash&&(!name||backslash>name))name=backslash;
#endif
    name=name?name+1:xbe_path;
    if(strcmp(name,TOPSPIN_XBE_NAME)) {
        fprintf(stderr,"This binary requires %s; received %s\n",TOPSPIN_XBE_NAME,name);
        return 2;
    }
#ifdef _WIN32
    topspin_windows_buffer_log();
#else
    setvbuf(stdout,NULL,_IOLBF,0); setvbuf(stderr,NULL,_IOLBF,0);
#endif
#ifndef _WIN32
    if(!xbox_posix_save_configure(save_dir)) {
        host_fatal("Cannot select Max Spin saves. Check UserData/.4d530035.current and its generation.");
        return 2;
    }
    TopspinForeignWindow parent_window={0};char parent_error[192];
    if(!topspin_foreign_window_parse(getenv("TOPSPIN_PARENT_X11_WINDOW"),getenv("SDL_VIDEODRIVER"),
                                   getenv("SDL_VIDEO_DRIVER"),&parent_window,parent_error,sizeof parent_error)) {
        host_fatal(parent_error);return 2;
    }
    foreign_window=parent_window.enabled;
    if(foreign_window) {
        struct sigaction quit_action={0};quit_action.sa_handler=request_parent_quit;
        sigemptyset(&quit_action.sa_mask);
        if(sigaction(SIGTERM,&quit_action,NULL)||sigaction(SIGINT,&quit_action,NULL)) {
            host_fatal("Cannot install parent window shutdown signal");return 2;
        }
    }
#else
    uintptr_t parent_hwnd=topspin_windows_parent_window();
    foreign_window=parent_hwnd!=0;
#endif
#if defined(_WIN32) && !defined(TOPSPIN_PRIVATE_APPEARANCE_OBSERVER)
    const char *career=getenv("TOPSPIN_CAREER_SAVE_VERSION");
    if(career&&!strcmp(career,"1")&&!mc_save_transaction_configure(save_dir)){host_fatal("Cannot initialize private saves");return 2;}
#endif
    const char *driver_timing=getenv("TOPSPIN_DRIVER_PRESENT_TIMING");
    if(!topspin_present_csv_init(driver_timing&&!strcmp(driver_timing,"1"))) return 2;
    const char *csv_path=getenv("TOPSPIN_FRAME_CSV");
    if(csv_path && *csv_path) {
        frame_csv=fopen(csv_path,"w");
        if(!frame_csv) { perror(csv_path); return 2; }
        topspin_present_csv_header(frame_csv);
    }
#ifdef _WIN32
    if(!topspin_windows_register_guest_code())return 2;
#else
    guest_turn_set_code(__start_guest_code,(size_t)(__stop_guest_code-__start_guest_code));
#endif
    const char *defaults[]={"RECOMP_PB_EXEC","RECOMP_VBLANK","RECOMP_USB","RECOMP_AC97_READY","RECOMP_RGBA_TARGETS","RECOMP_GUEST_AA1"
#ifdef _WIN32
        ,"RECOMP_TITLE_KEVENTS","RECOMP_CONTIG_RECLAIM","RECOMP_GUEST_TARGETS",
        "RECOMP_NO_FENCE_CATCHUP","RECOMP_NO_FENCE_FOLLOW","RECOMP_PAD_HOST"
#endif
    };
    for(unsigned i=0;i<sizeof(defaults)/sizeof(*defaults);i++) setenv(defaults[i],"1",0);
#ifdef _WIN32
    setenv("RECOMP_WATCHDOG_SECS","0",0);
    setenv("RECOMP_RUNTIME_QUIET",getenv("TOPSPIN_MANUAL_DIAGNOSTICS")&&!strcmp(getenv("TOPSPIN_MANUAL_DIAGNOSTICS"),"1")?"0":"1",0);
#endif
#ifndef _WIN32
    /* The first call loads the unwinder. Do it here, not inside a fault. */
    void *warm_up[1]; (void)backtrace(warm_up,1);
    struct sigaction sa={0}; sa.sa_sigaction=fault_handler; sa.sa_flags=SA_SIGINFO; sigemptyset(&sa.sa_mask);
    sigaddset(&sa.sa_mask,SIGUSR2);
    sigaction(SIGSEGV,&sa,NULL); sigaction(SIGBUS,&sa,NULL);
    const char *batch_dump=getenv("RECOMP_PB_BATCH_DUMP");
    if(batch_dump && !strcmp(batch_dump,"shot")) {
        struct sigaction debug_sa={0};
        debug_sa.sa_handler=request_batch_dump; sigemptyset(&debug_sa.sa_mask);
        sigaction(SIGUSR1,&debug_sa,NULL);
    }
#else
    if(!AddVectoredExceptionHandler(1,fault_handler)){host_fatal("Cannot install device exception handler");return 2;}
#endif
    if(!topspin_configure_render_scale()) return 2;
    if(!topspin_configure_game_frame_wait(TOPSPIN_XBE_NAME)) return 2;
    host_timer_ready = topspin_configure_host_timing();
    if(!host_timer_ready) fputs("[HOST] 1 ms timer resolution unavailable; pacing waits may be coarse\n",stderr);
    if(!topspin_timing_trace_init()) return 2;
    if(getenv("TOPSPIN_SCHEDULER_TRACE")&&!topspin_scheduler_lateness_init(SDL_GetTicksNS())) return 2;
    if(!topspin_physics_trace_init()) return 2;
    if(!topspin_render_trace_init()) return 2;
#ifdef TOPSPIN_SCENE_LIFECYCLE_OBSERVER
    if(!topspin_scene_gpu_init()) {
        fputs("Scene lifecycle snapshot requires explicit lifecycle and executor configuration\n",stderr);return 2;
    }
#endif
    if(!topspin_career_trace_init()) return 2;
#ifdef TOPSPIN_PRIVATE_APPEARANCE_OBSERVER
    (void)topspin_creator_input_observer_configure();
    if(!topspin_creator_appearance_configure(save_dir)) {
        fputs("Private appearance configuration rejected; no guest startup\n",stderr);return 2;
    }
    if(!topspin_creator_material_coherence_configure(save_dir)) {
        fputs("Creator coherence configuration rejected; no guest startup\n",stderr);return 2;
    }
    if(!topspin_creator_material_read_configure(topspin_creator_material_gpu_capture)) {
        fputs("Creator material read diagnostic rejected; no guest startup\n",stderr);return 2;
    }
#endif
#ifdef TOPSPIN_REPLAY_SAMPLER_OBSERVER
    if(!topspin_replay_sample_capture_init()) return 2;
#endif
#ifdef TOPSPIN_MENU_HOST
    const char *pc_directory=getenv("TOPSPIN_MENU_PC_DIR");
    const char *graphics_ini=getenv("TOPSPIN_GRAPHICS_INI");
    if((pc_directory&&*pc_directory)||(graphics_ini&&*graphics_ini)) {
        if(!pc_directory||!*pc_directory||!graphics_ini||!*graphics_ini
           ||!topspin_menu_pc_configure(pc_directory)) {
            host_fatal("PC Menu requires valid TOPSPIN_MENU_PC_DIR and explicit TOPSPIN_GRAPHICS_INI"); return 2;
        }
        unsigned render_width,render_height;topspin_render_output_size(&render_width,&render_height);
        if(!topspin_menu_graphics_configure(graphics_ini,topspin_render_graphics_ready,NULL,
               render_height,topspin_render_antialiasing(),topspin_sprite_ui_filter_current())) {
            host_fatal("Invalid running graphics resolution");return 2;
        }
        menu_pc_enabled=1;
        fputs("[MENU-PC] native RUI graphics screen configured; preferences apply after restart\n",stderr);
    }
#endif
#ifdef TOPSPIN_PROMPT_IMAGE
    const char *sprite_cache=getenv("TOPSPIN_SPRITE_UI_CACHE");
    if(!strcmp(TOPSPIN_PROMPT_IMAGE,"menu")&&sprite_cache&&*sprite_cache
       &&!topspin_sprite_ui_initialize(TOPSPIN_PROMPT_IMAGE)) {
        host_fatal("Cannot authenticate private sprite UI cache");return 2;
    }
    char prompt_path[1024];
    const char *prompt_root=getenv("TOPSPIN_PROMPTS_ROOT");
    const char *prompt_directory=getenv("TOPSPIN_MENU_PROMPTS_DIR");
    if(prompt_root&&*prompt_root) {
        int written=snprintf(prompt_path,sizeof prompt_path,"%s/%s",prompt_root,TOPSPIN_PROMPT_IMAGE);
        if(written<0||(size_t)written>=sizeof prompt_path) {host_fatal("Controller prompt cache path too long");return 2;}
        prompt_directory=prompt_path;
    }
    if(prompt_directory && *prompt_directory) {
        if(!topspin_menu_prompts_configure_image(TOPSPIN_PROMPT_IMAGE,prompt_directory,NULL)) {
            host_fatal("Cannot initialize the requested private controller prompt resources"); return 2;
        }
        fprintf(stderr,"[RUI-PROMPTS] image=%s private resources configured; physical-family draw verification pending\n",TOPSPIN_PROMPT_IMAGE);
    }
#endif
    if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS|SDL_INIT_GAMEPAD)) { host_fatal(SDL_GetError()); return 1; }
    video_driver=SDL_GetCurrentVideoDriver();
    int window_w,window_h;
    if(foreign_window) {
#ifndef _WIN32
        if(!video_driver||strcmp(video_driver,"x11")) {host_fatal("Parent window attach requires the active SDL x11 driver");SDL_Quit();return 1;}
        SDL_PropertiesID properties=SDL_CreateProperties();
        if(!properties) {host_fatal(SDL_GetError());SDL_Quit();return 1;}
        int properties_ok=SDL_SetNumberProperty(properties,SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER,(Sint64)parent_window.xid)
                         &&SDL_SetBooleanProperty(properties,SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN,true);
        if(properties_ok) window=SDL_CreateWindowWithProperties(properties);
        SDL_DestroyProperties(properties);
        if(!window) {host_fatal(SDL_GetError());SDL_Quit();return 1;}
        /* SDL asks for the focus before its event selection reaches the server.
         * A focus change before the first flush would never be reported, and SDL
         * drops pad buttons while it believes the window is unfocused. */
        (void)SDL_SyncWindow(window);
        if(!(SDL_GetWindowFlags(window)&SDL_WINDOW_EXTERNAL)
           ||SDL_GetNumberProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_X11_WINDOW_NUMBER,0)!=(Sint64)parent_window.xid
           ||!SDL_GetWindowSizeInPixels(window,&window_w,&window_h)||window_w<=0||window_h<=0) {
            host_fatal("Parent window attach did not return the requested external X11 drawable");SDL_Quit();return 1;
        }
        fprintf(stderr,"[WINDOW] attached parent X11 window=%u drawable=%dx%d; parent owns geometry/focus/lifetime\n",parent_window.xid,window_w,window_h);
#else
        if(!topspin_windows_attach_drawable(parent_hwnd,&window_w,&window_h))return 1;
        /* Parent owns HWND lifetime; never let SDL subclass it across processes. */
#endif
    } else {
        unsigned requested_w,requested_h;
        topspin_render_output_size(&requested_w,&requested_h);
        window_w=(int)requested_w;
        window_h=(int)requested_h;
        int fullscreen=topspin_graphics_session_window_mode()==TOPSPIN_WINDOW_FULLSCREEN;
        SDL_Rect usable;
        if(!fullscreen && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(),&usable))
            topspin_fit_window(window_w,window_h,usable.w,usable.h,0,0,&window_w,&window_h);
        SDL_WindowFlags flags=SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE;
        if(fullscreen) flags|=SDL_WINDOW_FULLSCREEN;
        window=SDL_CreateWindow("Max Spin",window_w,window_h,flags);
        if(!window) {host_fatal(SDL_GetError());SDL_Quit();return 1;}
        if(!fullscreen && !SDL_SetWindowAspectRatio(window,16.0f/9.0f,16.0f/9.0f))
            fprintf(stderr,"[WINDOW] aspect constraint unavailable: %s\n",SDL_GetError());
        if(SDL_GetWindowSizeInPixels(window,&window_w,&window_h))
            fprintf(stderr,"[WINDOW] drawable %dx%d; configured output %ux%u\n",
                    window_w,window_h,requested_w,requested_h);
        if(!video_driver || strcmp(video_driver,"wayland")) SDL_RaiseWindow(window);
    }
    publish_drawable(window_w,window_h);
#ifdef _WIN32
    display_info(window_w,window_h,parent_hwnd,1);
#else
    display_info(window_w,window_h,0,1);
#endif
    surface_event=SDL_RegisterEvents(1);
    if(surface_event==(uint32_t)-1) { host_fatal(SDL_GetError()); SDL_Quit(); return 1; }
#ifndef _WIN32
    uint32_t count=0;
    const char *const *extensions=SDL_Vulkan_GetInstanceExtensions(&count);
    if(!extensions) { host_fatal(SDL_GetError()); SDL_Quit(); return TOPSPIN_VULKAN_STARTUP_ERROR; }
    D3D8VkHost host={0}; host.instance_extensions=extensions; host.instance_extension_count=count;
    host.create_surface=create_surface; host.drawable_size=drawable_size;
#else
    D3D8VkHost host={0};topspin_windows_vulkan_host(&host,parent_hwnd);
    if(!foreign_window) {
        HWND hwnd=(HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,NULL);
        topspin_windows_vulkan_host(&host,(uintptr_t)hwnd);
    }
#endif
    host.device_error=device_failure;
    d3d8_vk_set_host(&host);
    pgraph_d3d11_set_surface_callback(select_render_surface);
    pgraph_d3d11_set_texture_alias_callback(bind_texture_alias);
    pgraph_d3d11_set_polygon_offset_callback(set_polygon_offset);
    pgraph_d3d11_set_shadow_func_callback(set_shadow_func);
    pgraph_d3d11_set_texture_shader_control_callback(set_texture_shader_control);
    pgraph_d3d11_set_texture_control_callback(set_texture_control);
    pgraph_d3d11_set_stage_surface_callback(stage_present_surface);
    pgraph_d3d11_set_present_surface_callback(select_present_surface);
    pgraph_d3d11_set_diagnostic_readback_callback(d3d8_vk_rt_readback);
    if(sxui_available()&&!topspin_sprite_ui_register_backend()){host_fatal("Cannot configure executor-owned sprite filtering");return 2;}
    const ImageProfile *profile=image_profile();
    const char *review=getenv("TOPSPIN_REVIEW_ROUTE");
    PcFrameWorker worker={worker_number("TOPSPIN_WORKER_GENERATION"),
                          profile ? profile->image : PC_IMAGE_UNKNOWN,0};
    if(review && !strcmp(review,"1") && worker.image==PC_IMAGE_GAME)
        worker.leg=worker_number("TOPSPIN_REVIEW_LEG");
    pc_frame_worker_start(TOPSPIN_XBE_NAME,worker.generation,worker.leg,worker_start);
    const PcFrameCallbacks *frame_callbacks=pc_frame_host_callbacks();
#ifdef TOPSPIN_TAGGED_EXECUTOR
    PcFrameCallbacks configured;
    if(frame_callbacks) {
        configured=*frame_callbacks;
#ifdef TOPSPIN_SCENE_RATE
        if(worker.image==PC_IMAGE_GAME) {
            configured.pan_source=PC_FRAME_PAN_MATCH;
            configured.replay_ball=topspin_motion_ball;
        }
#endif
#ifdef TOPSPIN_TRAINING_PAN
        if(worker.image==PC_IMAGE_TRAINING) configured.pan_source=PC_FRAME_PAN_TRAINING;
#endif
        frame_callbacks=&configured;
    }
#endif
    if(!pc_frame_tag_register(frame_callbacks,&worker))
        fputs("[FRAME-PACING] registration=failed\n",stderr);
    topspin_controls_start();
    pthread_attr_t attr; pthread_attr_init(&attr); pthread_attr_setstacksize(&attr,8u*1024u*1024u);
    pthread_t guest;
    if(pthread_create(&guest,&attr,run_guest,NULL)) { host_fatal("Cannot start guest thread"); return 1; }
    pthread_attr_destroy(&attr);
    uint64_t last=SDL_GetTicks(),previous=0,previous_queued=0,previous_skipped=0;
    int raised=0;
    for(;;) {
        int error=atomic_load(&worker_error);
        if(error) host_stop(error);
#ifdef _WIN32
        if(topspin_windows_poll_input())host_quit();
        int mode_changed=0;
#else
        if(foreign_window&&parent_quit_requested) host_quit();
#endif
        SDL_Event event;
        while(SDL_PollEvent(&event)) {
#ifdef _WIN32
            if(event.type==SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
               event.type==SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED ||
               event.type==SDL_EVENT_DISPLAY_ADDED || event.type==SDL_EVENT_DISPLAY_REMOVED)
            {
                mode_changed=1;
                pc_vk_display_changed();
            }
#endif
            if(event.type==SDL_EVENT_DID_ENTER_FOREGROUND) pc_display_resume();
            if(event.type==SDL_EVENT_WILL_ENTER_BACKGROUND) pc_vk_display_visible(0);
            if(event.type==SDL_EVENT_QUIT) {
                host_quit();
            }
            /* Original game UI owns all navigation, including Graphics Options. */
            topspin_controls_event(&event);
            if(event.type==surface_event) {
                SurfaceRequest *request=event.user.data1;
                pthread_mutex_lock(&request->mutex);
                request->result=SDL_Vulkan_CreateSurface(window,(VkInstance)request->instance,NULL,
                                                         (VkSurfaceKHR*)request->surface);
                request->done=1; pthread_cond_signal(&request->condition);
                pthread_mutex_unlock(&request->mutex);
            }
            if(window && (event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                          event.type==SDL_EVENT_WINDOW_DISPLAY_CHANGED ||
                          event.type==SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
                          event.type==SDL_EVENT_WINDOW_HIDDEN ||
                          event.type==SDL_EVENT_WINDOW_SHOWN ||
                          event.type==SDL_EVENT_DID_ENTER_FOREGROUND ||
                          event.type==SDL_EVENT_WINDOW_MINIMIZED ||
                          event.type==SDL_EVENT_WINDOW_RESTORED ||
                          event.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN ||
                          event.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN ||
                          event.type==SDL_EVENT_WINDOW_MAXIMIZED)) {
                pc_vk_display_changed();
                if((SDL_GetWindowFlags(window)&(SDL_WINDOW_MINIMIZED|SDL_WINDOW_HIDDEN)) ||
                   !SDL_GetWindowSizeInPixels(window,&window_w,&window_h)) window_w=window_h=0;
                publish_drawable(window_w,window_h);
                display_info(window_w,window_h,0,1);
            }
        }
#ifdef _WIN32
        /* Coalesce mode notifications. A stable parent needs no periodic
         * driver query on the thread that services controller input. */
        if(parent_hwnd) {
            host.drawable_size(&window_w,&window_h,NULL);
            display_info(window_w,window_h,parent_hwnd,mode_changed);
            if(atomic_load(&host_window_presented)) topspin_windows_show_drawable();
        }
#endif
        topspin_controls_finish_events();
        pc_frame_poll_report();
#ifdef TOPSPIN_MENU_HOST
        if(menu_pc_enabled) {
            TopspinMenuPcRequest request=topspin_menu_pc_take_host_request();
            if(request==TOPSPIN_MENU_PC_QUIT) host_quit();
        }
#endif
        uint64_t now=SDL_GetTicks();
        topspin_timing_trace_poll(SDL_GetTicksNS(),0);
        if(topspin_scheduler_lateness_active()) (void)topspin_scheduler_lateness_poll(SDL_GetTicksNS(),0);
        topspin_physics_trace_poll(SDL_GetTicksNS(),0);
        topspin_render_trace_poll(SDL_GetTicksNS(),0);
        topspin_career_trace_poll();
#ifdef TOPSPIN_MENU_HOST
        topspin_menu_movie_capture_poll();
#endif
#ifdef TOPSPIN_MENU_INPUT_OBSERVER
        topspin_menu_input_trace_poll();
#endif
#ifdef TOPSPIN_REPLAY_SAMPLER_OBSERVER
        topspin_replay_sample_capture_poll(SDL_GetTicksNS(),0);
#endif
        if(!foreign_window&&!raised && video_driver && !strcmp(video_driver,"wayland")
           && atomic_load(&host_window_presented)) { SDL_RaiseWindow(window); raised=1; }
        if(now-last>=2000) {
            if(frame_csv) fflush(frame_csv);
            uint64_t total=atomic_load(&frames);
            trace_miniport(total);
            uint64_t queued=atomic_load(&queued_frames),skipped=atomic_load(&skipped_frames);
            fprintf(stderr,"[PRESENT] %.2f presents/s queued, %.2f rendered/s, %llu skipped\n",
                    (queued-previous_queued)*1000.0/(now-last),(total-previous)*1000.0/(now-last),
                    (unsigned long long)(skipped-previous_skipped));
            previous_queued=queued;previous_skipped=skipped;
            previous=total; last=now;
        }
        SDL_Delay(5);
    }
}

/* One synthetic producer uses the production host wait and either a hidden
 * window or timestamp queries on the GPU. The GPU sample includes commands
 * between the upload and draw markers. Neither mode measures scanout. djultra64. */
#include "kernel/pc_frame_clock.h"
#include "../src/host_timing.h"
#ifdef _WIN32
static LONGLONG g_vblank_wait_deadline;
#include "kernel/pc_deadline_wait.h"
#else
#include "platform/win32_compat.h"
#include "kernel/timer_wait_budget.h"
#endif

static uint64_t pacing_now(void)
{
    LARGE_INTEGER t;
    if(!QueryPerformanceCounter(&t) || t.QuadPart<0) exit(2);
    return (uint64_t)t.QuadPart;
}

static int compare_ticks(const void *a,const void *b)
{
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}

static void pacing_report(const char *label,uint64_t *ticks,unsigned count,uint64_t frequency)
{
    qsort(ticks,count,sizeof *ticks,compare_ticks);
    double scale=1000.0/(double)frequency;
    printf("%s ms p50=%.3f p95=%.3f p99=%.3f max=%.3f\n",label,
           ticks[(count*50-1)/100]*scale,ticks[(count*95-1)/100]*scale,
           ticks[(count*99-1)/100]*scale,ticks[count-1]*scale);
}

static int sample_pacing(int windowed)
{
    enum { width=2560,height=1440,warmup=30,samples=240 };
    PcFrameClock clock;
    LARGE_INTEGER f;
    D3D8VkHost host={0};
    env_set("RECOMP_HEADLESS",windowed?"":"1");
    env_set("RECOMP_TIMER_DEADLINE_WAIT","1");
    if(!topspin_configure_host_timing() || !QueryPerformanceFrequency(&f) ||
       !pc_frame_clock_init(&clock,(uint64_t)f.QuadPart,60) || (windowed && !SDL_Init(SDL_INIT_VIDEO)))
        return 2;
    if(windowed) {
        SDL_Window *window=SDL_CreateWindow("Synthetic 60 Hz presentation",width,height,
                            SDL_WINDOW_HIDDEN|SDL_WINDOW_BORDERLESS|SDL_WINDOW_VULKAN);
        if(!window) {fprintf(stderr,"pacing window: %s\n",SDL_GetError());return 2;}
        SDL_SyncWindow(window);
        host.instance_extensions=SDL_Vulkan_GetInstanceExtensions(&host.instance_extension_count);
        host.create_surface=make_surface;
        host.drawable_size=drawable_size;
        host.user=window;
        d3d8_vk_set_host(&host);
        d3d8_present_enable_scaling(1);
        d3d8_present_set_aspect(1,16,9);
    }
    if(!pc_vk_set_raster(width,height,640,480) || !pc_vk_open_canvas(1280,720)) return 2;
    PcVkMaterial material={.color_mask=15,.depth_func=4,.cull=1,.operation=1,.src=2,.dst=1};
    if(!pc_vk_set_material(&material)) return 2;
    HANDLE event=CreateEventW(NULL,FALSE,FALSE,NULL);
    if(!event) return 2;
    const uint64_t frequency=(uint64_t)f.QuadPart;
    uint64_t intervals[samples],late[samples],work[samples],before_present[samples];
    uint64_t gpu_ns[samples];
    if(!windowed) {
        int rc=gpu_timer_open();
        if(rc) return rc;
    }
    uint64_t due=pacing_now(),previous=0,first=0,serial=0;
    unsigned stalls=0;
    for(int frame=-warmup;frame<samples;++frame) {
        if(windowed) SDL_PumpEvents();
        uint64_t start;
        while((start=pacing_now())<due) {
#ifdef _WIN32
            g_vblank_wait_deadline=(LONGLONG)due;
            DWORD waited=kernel_timer_wait(event);
#else
            DWORD waited=w32_WaitForEventNanoseconds(event,topspin_timer_wait_budget(start,due,frequency));
#endif
            if(waited!=WAIT_TIMEOUT) {fprintf(stderr,"deadline wait %u\n",(unsigned)waited);return 2;}
        }
        uint64_t slip=start-due;
        due=pc_frame_clock_next(&clock,start,due);
        float x=(float)((frame+warmup)*7%1100);
        PcVkScreenVertex v[4]={{.x=x,.y=280},{.x=x+128,.y=280},
                               {.x=x+128,.y=408},{.x=x,.y=408}};
        for(unsigned i=0;i<4;++i) {v[i].w=v[i].fog=1;v[i].color=0xffceff40;}
        PcVkFrame receipt;
        uint64_t draw_start=windowed?SDL_GetTicksNS():0;
        if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff103870,1,0) ||
           !pc_vk_draw_screen(PC_VK_QUADS,v,4,1) ||
           pc_vk_present(&receipt)!=(windowed?PC_VK_QUEUED:PC_VK_OFFSCREEN) || receipt.serial!=serial+1 ||
           receipt.width!=width || receipt.height!=height) {
            fprintf(stderr,"pacing draw or queue failed at frame %d\n",frame);
            return 1;
        }
        serial=receipt.serial;
        uint64_t end=pacing_now();
        if(!windowed) {
            uint64_t elapsed;
            if(!gpu_timer_read(&elapsed)) {
                fprintf(stderr,"Missing timestamp for frame %d\n",frame);
                return 1;
            }
            if(frame>=0) gpu_ns[frame]=elapsed;
            if(frame==samples-1) {
                PcVkPixels pixels;
                gpu_timer_free();
                if(!pc_vk_read_rgba(&receipt,&pixels) || !pixels.rgba ||
                   pixels.pitch < width * 4u) return 1;
                unsigned left=(unsigned)x*2;
                const uint8_t *row=pixels.rgba+640u*pixels.pitch;
                const uint8_t *fore=row+4*(left+64), *back=row+4*(left+288);
                if(fore[1]<240 || back[1]>=100 || !memcmp(fore,back,4)) {
                    fputs("Missing foreground pixels in measured frame\n",stderr);
                    return 1;
                }
            }
        }
        if(frame==-1) first=end;
        if(frame>=0) {
            if(windowed) {
                if(delivery.entered_ns<draw_start) return 2;
                before_present[frame]=delivery.entered_ns-draw_start;
            }
            intervals[frame]=end-previous;
            late[frame]=slip;
            work[frame]=end-start;
            if(intervals[frame]>clock.period+clock.period/2) ++stalls;
        }
        previous=end;
    }
    CloseHandle(event);
    printf("%u %s intervals after %u warmup at %ux%u, %.3f/s, intervals above 25 ms=%u\n",
           samples,windowed?"queued":"offscreen",warmup,width,height,(double)frequency*samples/(previous-first),stalls);
    pacing_report(windowed?"queue interval":"completed frame interval",intervals,samples,frequency);
    pacing_report("producer lateness",late,samples,frequency);
    if(windowed)
        pacing_report("draw to present request",before_present,samples,UINT64_C(1000000000));
    else
        pacing_report("GPU upload and draw",gpu_ns,samples,UINT64_C(1000000000));
    pacing_report(windowed?"draw and queue":"host draw to fence",work,samples,frequency);
    return 0;
}

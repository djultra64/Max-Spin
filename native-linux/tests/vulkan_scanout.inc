/* When images reach a real display, and the clock that follows it. Needs a
 * visible window on a display at a multiple of 60 Hz. Every 200 images the
 * producer stops for a moment, which can leave an image too many in the
 * driver. Prints "unsupported" where the driver cannot tell. djultra64. */
static int sample_scanout(int steered)
{
    enum { width=1280,height=720,rounds=6,images=200,quiet=60 };
    PcFrameClock clock;
    LARGE_INTEGER f;
    static char lines[1<<16];
    /* Without a buffer every line of the log is a stall of its own. That
     * is worth a try too: many stalls, close together. */
    if(!getenv("TEST_SLOW_LOG")) setvbuf(stderr,lines,_IOFBF,sizeof lines);
    D3D8VkHost host={0};
    env_set("RECOMP_HEADLESS","");
    env_set("RECOMP_TIMER_DEADLINE_WAIT","1");
    env_set("RECOMP_SCANOUT_CLOCK",steered?"1":"0");
    if(!topspin_configure_host_timing() || !QueryPerformanceFrequency(&f) ||
       !pc_frame_clock_init(&clock,(uint64_t)f.QuadPart,60) || !SDL_Init(SDL_INIT_VIDEO)) return 2;
    SDL_Window *window=SDL_CreateWindow("Display times",width,height,SDL_WINDOW_BORDERLESS|SDL_WINDOW_VULKAN);
    if(!window) {fprintf(stderr,"display window: %s\n",SDL_GetError());return 2;}
    SDL_SyncWindow(window);
    host.instance_extensions=SDL_Vulkan_GetInstanceExtensions(&host.instance_extension_count);
    host.create_surface=make_surface;
    host.drawable_size=drawable_size;
    host.user=window;
    d3d8_vk_set_host(&host);
    d3d8_present_enable_scaling(1);
    d3d8_present_set_aspect(1,16,9);
    if(!pc_vk_set_raster(width,height,640,480) || !pc_vk_open_canvas(1280,720)) return 2;
    PcVkMaterial material={.color_mask=15,.depth_func=4,.cull=1,.operation=1,.src=2,.dst=1};
    if(!pc_vk_set_material(&material)) return 2;
    const double ns=1e9/(double)f.QuadPart;
    uint64_t due=pacing_now(),id=0;
    unsigned shown=0,unseen=0,deep=0,judged=0;
    double delay[rounds]={0};
    static uint64_t queued[rounds*images+1];
    for(int round=0;round<rounds;++round) {
        unsigned counted=0;
        for(int i=0;i<images;++i) {
            SDL_PumpEvents();
            while(pacing_now()<due) SDL_DelayNS(200000);
            if(!i) SDL_DelayNS((Uint64)(20000000+round*2700000));
            uint64_t now=pacing_now();
            due=pc_frame_clock_next(&clock,now,due)+pc_frame_clock_steer(&clock);
            const float x=(float)(i*7%1100);
            PcVkScreenVertex v[4]={{.x=x,.y=280},{.x=x+128,.y=280},{.x=x+128,.y=408},{.x=x,.y=408}};
            for(unsigned k=0;k<4;++k) {v[k].w=v[k].fog=1;v[k].color=0xffceff40;}
            PcVkFrame receipt;
            pc_vk_identify_present(++id);
            pc_frame_shift_wanted=(int64_t)((double)pc_vk_pace((int64_t)((double)pc_frame_shift*ns))/ns);
            if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff103870,1,0) || !pc_vk_draw_screen(PC_VK_QUADS,v,4,1) ||
               pc_vk_present(&receipt)!=PC_VK_QUEUED) return 1;
            PcVkFrameEvent events[32];
            const unsigned n=pc_vk_frame_events(events,32,NULL);
            for(unsigned k=0;k<n;++k) {
                const PcVkFrameEvent *e=events+k;
                if(!e->present_id || e->present_id>id) continue;
                if(e->kind==PC_VK_EVENT_QUEUED) queued[e->present_id]=e->time_ns;
                if(e->kind==PC_VK_EVENT_UNSEEN) ++unseen;
                if(e->kind!=PC_VK_EVENT_DISPLAYED) continue;
                if(e->time_ns<queued[e->present_id] || e->time_ns>queued[e->present_id]+UINT64_C(100000000)) return 1;
                ++shown;
                if(i<images-quiet) continue;
                ++judged;
                deep+=e->waited_ns>UINT64_C(12000000);
                delay[round]+=(double)(e->time_ns-queued[e->present_id])/1e6;
                ++counted;
            }
        }
        if(counted) delay[round]/=counted;
    }
    printf("%u images, shown %u, replaced %u, waiting too long %u of %u, delay after each stop",
           (unsigned)id,shown,unseen,deep,judged);
    for(int round=0;round<rounds;++round) printf(" %.1f",delay[round]);
    printf(" ms, clock moved %.1f ms\n",(double)pc_frame_shift*ns/1e6);
    if(!shown) {puts("unsupported");return 0;}
    if(shown+unseen+16<id) return 1;
    return steered && deep>judged/20 ? 1 : 0;
}

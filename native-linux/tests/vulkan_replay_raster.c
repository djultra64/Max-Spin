/* Shared Vulkan raster and presentation checks with synthetic draws only.
 * One case per process: the production backend creates one device. djultra64. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d3d8_xbox.h"
#include "d3d8_present.h"
#include "d3d8_vk.h"
#include "d3d8_vk_rt.h"
#include "pc_vulkan.h"
#include "../src/frame_capture.h"
#include "../src/canvas_limits.h"
#include "../src/black_frame_watch.h"
#include "kernel/nv2a_executor_job.h"
#include "kernel/resource_epoch_api.h"
#include "kernel/resource_provenance.h"

#ifdef REPLAY_RASTER_WSI
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#endif

/* No Xbox address space, executor or guest resource is loaded. */
int xbox_ContiguousEpoch(uint32_t address, uint32_t bytes, uint32_t *base,
                         uint32_t *size, uint64_t *epoch)
{ (void)address; (void)bytes; (void)base; (void)size; (void)epoch; return 0; }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *out) { (void)out; return 0; }
int nv2a_executor_is_owner(void) { return 0; }
void nv2a_pb_dump_present_history(uint64_t frame, uint64_t time)
{ (void)frame; (void)time; }
int rjp_configure(int (*owner)(void)) { (void)owner; return 0; }
int rjp_enabled(void) { return 0; }
int rjp_coverage_begin(void) { return 0; }
void rjp_coverage_unknown(void) { }
void rjp_gpu_written(uint32_t a, uint32_t b, uint64_t e) { (void)a; (void)b; (void)e; }
int rjp_cpu_classify(uint32_t a, uint32_t b, uint64_t e) { (void)a; (void)b; (void)e; return 0; }
int rjp_write_native_rgba(uint32_t addr, uint64_t epoch, uint64_t allocation, uint64_t contents,
                          uint32_t width, uint32_t height, uint32_t pitch)
{ (void)addr; (void)epoch; (void)allocation; (void)contents; (void)width; (void)height; (void)pitch; return 0; }
int rjp_query(const RjpQuery *q, RjpProof *p) { (void)q; (void)p; return 0; }
int rjp_forget_allocation(uint64_t identity) { (void)identity; return 0; }
int rjp_query_diagnostic(const RjpQuery *q, RjpQueryDiagnostic *d) { (void)q; (void)d; return 0; }

enum { SCENE = 0x80100000u, AA1_PASS = 0x81000000u, MENU = 0x82000000u };
enum { BLACK = 0x000000, RED = 0xff0000, GREEN = 0x00ff00, BLUE = 0x0000ff, WHITE = 0xffffff };

typedef struct {
    const char *name;
    unsigned numerator, denominator;
    unsigned raster_width, raster_height;
} RasterMode;

static const RasterMode modes[] = {
    { "guest720", 1, 1, 1280, 720 },
    { "guest900", 5, 4, 1600, 900 },
    { "guest1080", 3, 2, 1920, 1080 },
    { "ssaa720", 2, 1, 2560, 1440 },
    { "ssaa900", 5, 2, 3200, 1800 },
    { "ssaa1080", 3, 1, 3840, 2160 },
    { "guest2160", 3, 1, 3840, 2160 },
    { "guest1440", 1440, 720, 2560, 1440 },
    { "guest1800", 1800, 720, 3200, 1800 },
    { "ssaa1440", 4, 1, 5120, 2880 },
    { "ssaa1800", 5, 1, 6400, 3600 },
    { "ssaa2160", 6, 1, 7680, 4320 },
};

static IDirect3DDevice8 *device;
static unsigned failures;
static const char *test_budget = "512";

#define CHECK(condition, ...) do { \
    if (!(condition)) { fprintf(stderr, "FAIL: "); fprintf(stderr, __VA_ARGS__); \
        fputc('\n', stderr); ++failures; } \
} while (0)

static void env_set(const char *name, const char *value)
{
#ifdef _WIN32
    if (_putenv_s(name, value)) exit(2);
#else
    if (value[0] ? setenv(name, value, 1) : unsetenv(name)) exit(2);
#endif
}

static int start_device(const RasterMode *mode)
{
    D3DPRESENT_PARAMETERS pp = {0};
    IDirect3D8 *factory;
    env_set("RECOMP_GUEST_AA1", "1");
    env_set("RECOMP_SHADER_CACHE", "0");
    env_set("RECOMP_RT_BUDGET_MB", test_budget);
    CHECK(!pc_vk_set_raster(0, 720, 640, 480) && !pc_vk_set_raster(1280,720,0,480),
          "reject incomplete raster configuration");
    if (!pc_vk_set_raster(mode->raster_width, mode->raster_height, 640, 480)) return 0;
    factory = xbox_Direct3DCreate8(0);
    pp.BackBufferWidth = 1280;
    pp.BackBufferHeight = 720;
    if (!factory || FAILED(factory->lpVtbl->CreateDevice(factory, 0, 0, NULL, 0, &pp, &device)))
        return 0;
    device->lpVtbl->SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
    CHECK(!pc_vk_set_raster(1280, 720, 0, 0), "cannot change a live raster");
    device->lpVtbl->SetRenderState(device, D3DRS_ZENABLE, 0);
    device->lpVtbl->SetRenderState(device, D3DRS_COLORWRITEENABLE, 0xf);
    return 1;
}

static D3D8VkTarget surface(uint32_t address, unsigned width, unsigned height, int aa1)
{
    return (D3D8VkTarget){ .color = address, .width = width, .height = height,
        .color_pitch = width * (aa1 ? 8 : 4), .format = aa1 ? 0x1128 : 0x0128,
        .clip_width = width, .clip_height = height, .extent_is_minimum = 1 };
}

typedef struct { float x, y, z, rhw; uint32_t color; float u, v; } Vertex;

static void quad(float left, float top, float right, float bottom, unsigned color)
{
    uint32_t argb = 0xff000000u | color;
    Vertex verts[] = {
        { left, top, 0, 1, argb, 0, 0 }, { right, top, 0, 1, argb, 0, 0 },
        { left, bottom, 0, 1, argb, 0, 0 }, { right, top, 0, 1, argb, 0, 0 },
        { right, bottom, 0, 1, argb, 0, 0 }, { left, bottom, 0, 1, argb, 0, 0 },
    };
    CHECK(SUCCEEDED(device->lpVtbl->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 2, verts,
                                                    sizeof verts[0])), "draw");
}

static void clear(unsigned color, const D3DRECT *rect)
{
    CHECK(SUCCEEDED(device->lpVtbl->Clear(device, rect != NULL, rect, D3DCLEAR_TARGET,
                                          0xff000000u | color, 1.0f, 0)), "clear");
}

static void present(uint32_t address)
{
    CHECK(d3d8_vk_rt_present(address) == 1, "present selection %08x", address);
    CHECK(SUCCEEDED(device->lpVtbl->Present(device, NULL, NULL, NULL, NULL)), "present");
}

static void readback_order(void)
{
    D3D8VkTarget target=surface(SCENE,128,64,0);
    uint8_t tile[128*64*4];
    PcVkFrame frame;
    PcVkPixels pixels;
    CHECK(d3d8_vk_rt_select(&target)==1,"select diagnostic target");
    clear(GREEN,NULL);
    CHECK(d3d8_vk_rt_present(SCENE)==1 && pc_vk_present(&frame)==PC_VK_OFFSCREEN,
          "present diagnostic target");
    for (int i=0;i<2;++i) {
        CHECK(d3d8_vk_rt_readback(SCENE,tile,128*4)==1 &&
              !memcmp(tile,"\x00\xff\x00\xff",4),"diagnostic RT read %d",i);
        CHECK(pc_vk_read_rgba(&frame,&pixels) && pixels.rgba &&
              !memcmp(pixels.rgba,"\x00\xff\x00\xff",4),
              "canvas receipt after diagnostic RT read %d",i);
    }
    clear(BLUE,NULL);
    CHECK(d3d8_vk_rt_readback(SCENE,tile,128*4)==1,"read pending draw");
    CHECK(!pc_vk_read_rgba(&frame,&pixels) && !pixels.rgba,
          "RT read of a newer draw revived an older receipt");
}

static int native_canvas(void)
{
    PcVkFrame first, last;
    PcVkPixels view;
    CHECK(pc_vk_present(&first) == PC_VK_FAILED && !first.serial, "unopened canvas");
    CHECK(!pc_vk_open_canvas(0,720), "invalid logical size");
    CHECK(d3d8_vk_set_guest_raster_scale(2,1), "set 1440p density");
    if (!pc_vk_open_canvas(1280,720)) return 2;
    CHECK(!pc_vk_open_canvas(1920,1080), "unexpected device size change");
    device = xbox_GetD3DDevice(); /* only the compatibility producer uses this */
    if (!device) return 2;
    clear(GREEN, NULL);
    CHECK(pc_vk_present(&first)==PC_VK_OFFSCREEN && first.width==2560 && first.height==1440,
          "offscreen result at 1440p");
    CHECK(pc_vk_read_rgba(&first, &view) && view.pitch == 2560*4 && view.rgba &&
          !memcmp(view.rgba, "\x00\xff\x00\xff",4), "native readback");
    IDirect3DSurface8 *surface = NULL;
    D3DLOCKED_RECT legacy = {0};
    if (FAILED(device->lpVtbl->GetBackBuffer(device,0,0,&surface)) || !surface ||
        FAILED(surface->lpVtbl->LockRect(surface,&legacy,NULL,D3DLOCK_READONLY))) return 2;
    CHECK(pc_vk_read_rgba(&first,&view) && view.pitch==(unsigned)legacy.Pitch &&
          !memcmp(view.rgba,legacy.pBits,view.pitch*first.height), "native/legacy pixel equality");
    clear(BLUE, NULL);
    CHECK(!pc_vk_read_rgba(&first,&view) && !view.rgba, "read during a newer draw");
    CHECK(pc_vk_present(&last)==PC_VK_OFFSCREEN && last.serial==first.serial+1, "second frame");
    CHECK(!pc_vk_read_rgba(&first,&view) && !view.rgba, "stale read");
    CHECK(pc_vk_read_rgba(&last,&view) && !memcmp(view.rgba,"\x00\x00\xff\xff",4), "new pixels");
    CHECK(!memcmp(legacy.pBits,"\x00\xff\x00\xff",4), "owned lock pixels changed");
    surface->lpVtbl->UnlockRect(surface);
    surface->lpVtbl->Release(surface);
    if (getenv("MAXSPIN_VERIFY_CAPTURE")) {
        topspin_frame_capture_after_present(&last,100,2);
        CHECK(!topspin_black_frame_watch_after_present(&last,100,2), "early black transition");
        clear(BLACK, NULL);
        CHECK(pc_vk_present(&last)==PC_VK_OFFSCREEN &&
              topspin_black_frame_watch_after_present(&last,200,3), "missing black transition");
        clear(RED, NULL);
        CHECK(pc_vk_present(&last)==PC_VK_OFFSCREEN &&
              !topspin_black_frame_watch_after_present(&last,300,4), "extra black transition");
    }
    readback_order();
    return failures != 0;
}

static void extent(const char *phase, uint32_t address, unsigned gw, unsigned gh,
                   unsigned pw, unsigned ph)
{
    D3D8VkRasterExtent e = {0};
    CHECK(d3d8_vk_rt_extent(address, &e) == 1, "%s extent query", phase);
    printf("%s alias=%ux%u raster=%ux%u\n", phase,
           e.guest_width, e.guest_height, e.raster_width, e.raster_height);
    CHECK(e.guest_width == gw && e.guest_height == gh && e.raster_width == pw && e.raster_height == ph,
          "%s wanted alias %ux%u and raster %ux%u", phase, gw, gh, pw, ph);
}

typedef struct { unsigned x, y, color; } Pixel;

static void canvas(const char *phase, const RasterMode *mode, const Pixel *probes, size_t count)
{
    IDirect3DSurface8 *back = NULL;
    D3DSURFACE_DESC desc = {0};
    D3DLOCKED_RECT view = {0};
    CHECK(SUCCEEDED(device->lpVtbl->GetBackBuffer(device, 0, 0, &back)) && back,
          "%s get composed image", phase);
    if (!back) return;
    CHECK(SUCCEEDED(back->lpVtbl->GetDesc(back, &desc)), "%s get dimensions", phase);
    CHECK(desc.Width == mode->raster_width && desc.Height == mode->raster_height,
          "%s composition %ux%u wanted %ux%u", phase, (unsigned)desc.Width, (unsigned)desc.Height,
          mode->raster_width, mode->raster_height);
    if (FAILED(back->lpVtbl->LockRect(back, &view, NULL, 0))) {
        CHECK(0, "%s read composed GPU pixels", phase);
    } else {
        for (size_t i = 0; i < count; ++i) {
            const Pixel *p = &probes[i];
            if (p->x >= desc.Width || p->y >= desc.Height || view.Pitch < 4 * (int)desc.Width) {
                CHECK(0, "%s invalid probe or pitch", phase);
                break;
            }
            const uint8_t *v = (const uint8_t *)view.pBits + (size_t)p->y * view.Pitch + 4 * p->x;
            unsigned color = (unsigned)v[0] << 16 | (unsigned)v[1] << 8 | v[2];
            CHECK(color == p->color, "%s (%u,%u) got #%06x wanted #%06x",
                  phase, p->x, p->y, color, p->color);
        }
        back->lpVtbl->UnlockRect(back);
    }
    back->lpVtbl->Release(back);
    printf("%s composed=%ux%u probes=%zu\n", phase, (unsigned)desc.Width, (unsigned)desc.Height, count);
}

static void scenes(const RasterMode *mode)
{
    unsigned w = mode->raster_width, h = mode->raster_height;
    D3D8VkTarget scene = surface(SCENE, 1280, 720, 0);
    D3D8VkTarget camera = scene;
    D3D8VkTarget aa1 = surface(AA1_PASS, 640, 480, 1);
    D3D8VkTarget menu = surface(MENU, 1280, 720, 1);
    CHECK(d3d8_vk_rt_select(&scene) == 1, "select scene");
    extent("match-like", SCENE, 1280, 720, w, h);
    clear(BLUE, NULL);
    quad(320, 180, 960, 540, GREEN);
    present(SCENE);
    canvas("match-like", mode, (Pixel[]){ {4, 4, BLUE}, {w / 2, h / 2, GREEN},
                                            {w - 5, h - 5, BLUE} }, 3);

    camera.clip_x = 160;
    camera.clip_y = 90;
    camera.clip_width = 960;
    camera.clip_height = 540;
    camera.width = camera.clip_x + camera.clip_width;
    camera.height = camera.clip_y + camera.clip_height;
    CHECK(d3d8_vk_rt_select(&camera) == 1, "select a smaller camera clip on the same allocation");
    extent("replay-like clipped camera", SCENE, 1280, 720, w, h);
    quad(0, 0, 1280, 720, RED);
    /* A camera clip can arrive before the complete pass. The partial image
     * must already have the final density when it is migrated. */
    D3D8VkTarget partial = aa1;
    partial.height = partial.clip_height = 240;
    CHECK(d3d8_vk_rt_select(&partial) == 1, "select first half of AA1 pass");
    extent("first 240 lines AA1", AA1_PASS, 1280, 240, w, h / 2);
    clear(BLUE, NULL);
    CHECK(d3d8_vk_rt_select(&aa1) == 1, "select separate 640x480 AA1 pass");
    extent("640x480 AA1 pass", AA1_PASS, 1280, 480, w, h);
    D3DRECT bottom = {0, 240, 640, 480};
    clear(GREEN, &bottom);
    quad(160, 120, 480, 360, WHITE);
    /* Render a line exactly one physical pixel tall. A 480-line image
     * enlarged by the compositor cannot preserve both boundaries. */
    unsigned row = h/6;
    quad(80, row*480.0f/h, 560, (row+1)*480.0f/h, RED);
    present(SCENE);
    canvas("replay-like display while AA1 pass is active", mode,
           (Pixel[]){ {4, 4, BLUE}, {w/8 - 1, h/2, BLUE}, {w/8 + 1, h/2, RED},
                      {w/2, h/8 - 2, BLUE}, {w/2, h/8 + 2, RED}, {w - 5, h - 5, BLUE} }, 6);

    present(AA1_PASS);
    canvas("explicit 640x480 AA1 composition", mode,
           (Pixel[]){ {4, 4, BLUE}, {w/2, h/2, WHITE}, {w - 5, h - 5, GREEN},
                      {4, h/2-1, BLUE}, {4, h/2, GREEN},
                      {w/2, row-1, BLUE}, {w/2, row, RED}, {w/2, row+1, BLUE} }, 8);
    const unsigned pitch = 1280*4 + 16;
    uint8_t *copy = malloc((size_t)pitch*480);
    if (!copy) exit(2);
    memset(copy, 0xaa, (size_t)pitch*480);
    CHECK(d3d8_vk_rt_readback(AA1_PASS, copy, pitch) == 1, "AA1 guest readback");
    CHECK(copy[239*pitch+2] == 255 && copy[240*pitch+1] == 255,
          "AA1 readback lost a logical row");
    for (unsigned y = 0; y < 480; ++y)
        for (unsigned i = 1280*4; i < pitch; ++i)
            CHECK(copy[y*pitch+i] == 0xaa, "AA1 readback overwrote padding");
    free(copy);

    CHECK(d3d8_vk_rt_select(&menu) == 1, "select 720p AA1 menu-like pass");
    extent("720p AA1 menu-like pass", MENU, 2560, 720, w * 2, h);
    clear(RED, NULL);
    quad(320, 180, 960, 540, WHITE);
    present(MENU);
    canvas("720p AA1 menu-like display", mode,
           (Pixel[]){ {4, 4, RED}, {w/2, h/2, WHITE}, {w - 5, h - 5, RED} }, 3);

    CHECK(d3d8_vk_rt_select(&scene) == 1, "restore full camera");
    clear(BLACK, NULL);
    quad(0, 0, 1280, 720, GREEN);
    if (mode->numerator == 3 && mode->denominator == 1) {
        /* At 3x a 1/3 logical-pixel stripe covers exactly one raster column. */
        quad(64, 100, 64 + 1.0f / 3.0f, 300, WHITE);
    }
    present(SCENE);
    canvas("restored full camera", mode,
           (Pixel[]){ {4, 4, GREEN}, {w - 5, h - 5, GREEN} }, 2);
    if (mode->numerator == 3 && mode->denominator == 1)
        canvas("one physical column of detail", mode,
               (Pixel[]){ {191, 450, GREEN}, {192, 450, WHITE}, {193, 450, GREEN} }, 3);
}

static void fractional_clip(const RasterMode *mode)
{
    D3D8VkTarget target = surface(SCENE, 362, 160, 0);
    D3DRECT rect = {181, 0, 362, 160};
    CHECK(d3d8_vk_rt_select(&target) == 1, "select 362x160 surface");
    extent("odd raster width", SCENE, 362, 160, 453, 200);
    clear(RED, NULL);
    clear(BLUE, &rect);
    present(SCENE);
    canvas("right-half clear", mode, (Pixel[]){ {799, 450, RED}, {810, 450, BLUE} }, 2);

    target.clip_x = 181;
    target.clip_width = 181;
    CHECK(d3d8_vk_rt_select(&target) == 1, "select the same right-half drawing clip");
    quad(0, 0, 362, 160, GREEN);
    present(SCENE);
    canvas("same edge after scissored draw", mode,
           (Pixel[]){ {799, 450, RED}, {810, 450, GREEN} }, 2);
}

#ifdef REPLAY_RASTER_WSI
static int make_surface(void *instance, void *surface, void *window)
{
    return SDL_Vulkan_CreateSurface(window, (VkInstance)instance, NULL, surface);
}

static void drawable_size(int *w, int *h, void *window)
{
    if (!SDL_GetWindowSizeInPixels(window, w, h)) *w = *h = 0;
}

#include "vulkan_window_changes.inc"
#include "vulkan_pacing.inc"
#include "vulkan_scanout.inc"
/* Limit a real device's reported framebuffer bounds. The primary canvas
 * alone fits before the wider menu allocation is selected. */
static unsigned test_max_width, test_max_height;
VKAPI_ATTR void VKAPI_CALL __real_vkGetPhysicalDeviceProperties(
    VkPhysicalDevice gpu, VkPhysicalDeviceProperties *properties);
VKAPI_ATTR void VKAPI_CALL __wrap_vkGetPhysicalDeviceProperties(
    VkPhysicalDevice gpu, VkPhysicalDeviceProperties *properties)
{
    __real_vkGetPhysicalDeviceProperties(gpu, properties);
    if (test_max_width && properties->limits.maxFramebufferWidth > test_max_width)
        properties->limits.maxFramebufferWidth = test_max_width;
    if (test_max_height && properties->limits.maxFramebufferHeight > test_max_height)
        properties->limits.maxFramebufferHeight = test_max_height;
}

static unsigned requested_height, sample_factor, negotiations;
static int limited_fit(const PcVkRasterCaps *caps, uint32_t *w, uint32_t *h)
{
    ++negotiations;
    CHECK(*h == requested_height*sample_factor && *w == *h/9u*16u,
          "negotiation lost the initial request");
    return topspin_canvas_fit(topspin_canvas_modes(caps), requested_height, &sample_factor, w, h);
}

static int limited_device(int mode)
{
    sample_factor = mode == 1 || mode == 4 ? 2 : 1;
    const RasterMode *requested = &modes[sample_factor == 2 ? 5 : 6];
    const RasterMode *expected = &modes[mode == 2 ? 1 : mode == 4 ? 5 : 2];
    requested_height = requested->raster_height/sample_factor;
    test_max_width = mode == 3 ? 2559 : mode == 4 ? 7680 : mode == 2 ? 8192 : 4096;
    test_max_height = mode == 2 ? 1000 : 4096;
    if (mode == 5 || mode == 6) {
        test_max_width = 8192;
        test_budget = mode == 5 ? "128" : "16";
    }
    CHECK(pc_vk_set_raster_fit(limited_fit), "register device policy");
    int opened = start_device(requested);
    CHECK(negotiations == 1, "device policy must run exactly once");
    if (mode == 3 || mode == 6) {
        CHECK(!opened && !pc_vk_ready(), "device cannot support the minimum surface set");
        return failures != 0;
    }
    CHECK(!pc_vk_set_raster_fit(NULL), "cannot change the policy after startup");
    CHECK(sample_factor == (mode == 4 ? 2u : 1u), "unexpected supersampling");
    CHECK(opened, "requested %s should fit after choosing a supported mode", requested->name);
    if (!opened) return 1;
    D3D8VkTarget menu = surface(MENU, 1280, 720, 1);
    if (mode == 5) { menu.zeta = 0x80B90000u; menu.zeta_pitch = menu.color_pitch; }
    int selected = d3d8_vk_rt_select(&menu);
    CHECK(selected == 1, "double-width menu must fit after opening %s", requested->name);
    if (selected != 1) return 1;
    extent("negotiated menu", MENU, 2560, 720, expected->raster_width*2, expected->raster_height);
    clear(RED, NULL);
    quad(320, 180, 960, 540, WHITE);
    if (mode == 5) {
        /* Same dimensions and shared depth as the five logged passes.
         * No intervening present means all five must fit simultaneously. */
        D3D8VkTarget extra[] = {surface(0x8080C000u,1280,720,0),surface(0x80104000u,640,480,1),
                                surface(0x806E4000u,1280,720,0),surface(0x80A68000u,1280,720,0)};
        for (unsigned i=0; i<4; ++i) {
            if (i) {
                extra[i].zeta = i==1 ? 0x80488000u : 0x80104000u;
                extra[i].zeta_pitch = extra[i].color_pitch;
            }
            CHECK(d3d8_vk_rt_select(&extra[i]) == 1, "pass %u exceeds the selected budget", i);
        }
    }
    present(MENU);
    canvas("negotiated display", expected,
           (Pixel[]){ {4, 4, RED}, {expected->raster_width/2, expected->raster_height/2, WHITE} }, 2);
    return failures != 0;
}
static int overlay_active(void *user) { (void)user; return 1; }
static void overlay_draw(const D3D8VkOverlayFrame *frame, void *user)
{ (void)frame; (void)user; }

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static unsigned bmp_pixel(FILE *file, unsigned w, unsigned x, unsigned y)
{
    uint8_t bgra[4];
    if (fseek(file, 54 + 4L * (w * y + x), SEEK_SET) || fread(bgra, 1, 4, file) != 4) {
        CHECK(0, "read GPU image (%u,%u)", x, y);
        return 0xffffffffu;
    }
    return (unsigned)bgra[2] << 16 | (unsigned)bgra[1] << 8 | bgra[0];
}

static void bmp_check(FILE *file, unsigned width, const Pixel *probes, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const Pixel *p = &probes[i];
        unsigned color = bmp_pixel(file, width, p->x, p->y);
        CHECK(color == p->color, "swap image (%u,%u) got #%06x wanted #%06x",
              p->x, p->y, color, p->color);
    }
}

static int window_case(const char *name)
{
    int tiny = !strcmp(name, "window-tiny");
    int declared_4x3 = !strcmp(name, "window-4x3");
    int fit = !strcmp(name, "window-fit");
    int ssaa = !strcmp(name, "window-ssaa");
    int width = tiny ? 1 : declared_4x3 ? 320 : ssaa ? 1280 : 321;
    int height = tiny ? 91 : declared_4x3 ? 240 : ssaa ? 720 : 300;
    const char *shot = "replay-raster-synthetic.bmp";
    int w = 0, h = 0;
    D3D8VkHost host = {0};
    D3D8VkOverlay overlay = { overlay_active, overlay_draw, NULL };
    SDL_Window *window;
    uint8_t header[54];
    FILE *file;

    remove(shot);
    env_set("RECOMP_HEADLESS", "");
    env_set("RECOMP_WINDOW_SHOT", shot);
    env_set("RECOMP_WINDOW_SHOT_FRAME", "1");
    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !(window = SDL_CreateWindow("Synthetic Vulkan raster test", width, height,
                                    SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_VULKAN))) {
        fprintf(stderr, "SDL Vulkan window: %s\n", SDL_GetError());
        return 2;
    }
    SDL_SyncWindow(window);
    drawable_size(&w, &h, window);
    if (w != width || h != height) {
        fprintf(stderr, "synthetic drawable is %dx%d, requested %dx%d\n", w, h, width, height);
        return 2;
    }
    host.instance_extensions = SDL_Vulkan_GetInstanceExtensions(&host.instance_extension_count);
    host.create_surface = make_surface;
    host.drawable_size = drawable_size;
    host.user = window;
    d3d8_vk_set_host(&host);
    d3d8_vk_set_overlay(&overlay);
    d3d8_present_enable_scaling(1);
    d3d8_present_set_aspect(1, declared_4x3 ? 4 : 16, declared_4x3 ? 3 : 9);
    d3d8_present_set_linear_filter(ssaa || fit);
    if (!start_device(ssaa || fit ? &modes[3] : &modes[0])) return 2;

    if (declared_4x3) {
        D3D8VkTarget aa1 = surface(AA1_PASS, 640, 480, 1);
        CHECK(d3d8_vk_rt_select(&aa1) == 1, "select declared 4:3 input");
        clear(BLACK, NULL);
        quad(240, 160, 400, 320, WHITE);
        present(AA1_PASS);
    } else if (ssaa) {
        D3D8VkTarget scene = surface(SCENE, 1280, 720, 0);
        CHECK(d3d8_vk_rt_select(&scene) == 1, "select SSAA scene");
        clear(RED, NULL);
        quad(64, 100, 64.5f, 300, GREEN);
        extent("SSAA source for 720p window", SCENE, 1280, 720, 2560, 1440);
        present(SCENE);
    } else {
        clear(GREEN, NULL);
        if (!tiny) {
            D3DRECT stripe = {640, 200, 641, 400};
            clear(RED, &stripe);
        }
        present(0);
    }
    file = fopen(shot, "rb");
    if (!file) {
        fprintf(stderr, "no swap image captured\n");
        return 2;
    }
    if (fread(header, 1, sizeof header, file) != sizeof header || header[0] != 'B' ||
        header[1] != 'M' || le32(header + 10) != 54 || le32(header + 18) != (unsigned)width ||
        le32(header + 22) != (uint32_t)-height || le32(header + 28) != 32) {
        fprintf(stderr, "unexpected swap image header\n");
        fclose(file);
        return 2;
    }
    printf("%s swap image=%dx%d\n", name, width, height);
    if (tiny) {
        bmp_check(file, w, (Pixel[]){ {0, 44, BLACK}, {0, 45, GREEN}, {0, 46, BLACK} }, 3);
    } else if (declared_4x3) {
        bmp_check(file, w, (Pixel[]){ {119, 120, BLACK}, {121, 120, WHITE}, {199, 120, WHITE},
                                      {201, 120, BLACK}, {160, 79, BLACK}, {160, 81, WHITE},
                                      {160, 159, WHITE}, {160, 161, BLACK} }, 8);
    } else if (ssaa) {
        unsigned mix = bmp_pixel(file, w, 64, 200);
        unsigned red = mix >> 16 & 255, green = mix >> 8 & 255;
        CHECK(red > 0 && red < 255 && green > 0 && green < 255 && !(mix & 255) &&
              abs((int)red - (int)green) <= 1,
              "SSAA half-pixel resolve gave #%06x instead of a red/green blend", mix);
        printf("SSAA half-pixel resolve #%06x\n", mix);
        bmp_check(file, w, (Pixel[]){ {63, 200, RED}, {65, 200, RED} }, 2);
    } else {
        /* Centre pixel covers 2560/321 columns, including two red columns.
         * A single linear sample would give equal red and green. */
        unsigned mix = bmp_pixel(file, w, 160, 149);
        CHECK(abs((int)(mix >> 16 & 255) - 64) <= 2 &&
              abs((int)(mix >> 8 & 255) - 191) <= 2 && !(mix & 255),
              "fractional reduction gave #%06x instead of quarter red", mix);
        bmp_check(file, w, (Pixel[]){ {160, 58, BLACK}, {160, 59, GREEN}, {160, 239, GREEN},
                                      {160, 240, BLACK}, {1, 150, GREEN}, {319, 150, GREEN} }, 6);
    }
    fclose(file);
    remove(shot);
    return failures != 0;
}
#endif

int main(int argc, char **argv)
{
    pc_vk_select_match();
#ifdef REPLAY_RASTER_WSI
    if (argc == 2 && !strcmp(argv[1], "limit-width")) return limited_device(0);
    if (argc == 2 && !strcmp(argv[1], "limit-ssaa")) return limited_device(1);
    if (argc == 2 && !strcmp(argv[1], "limit-height")) return limited_device(2);
    if (argc == 2 && !strcmp(argv[1], "limit-unsupported")) return limited_device(3);
    if (argc == 2 && !strcmp(argv[1], "limit-same")) return limited_device(4);
    if (argc == 2 && !strcmp(argv[1], "limit-budget")) return limited_device(5);
    if (argc == 2 && !strcmp(argv[1], "limit-minimum")) return limited_device(6);
    if (argc == 2 && !strcmp(argv[1], "window-changes")) return window_changes(0,0);
    if (argc == 2 && !strcmp(argv[1], "window-kept")) return window_kept();
    if (argc == 2 && !strcmp(argv[1], "window-filter")) return window_filter();
    if (argc == 2 && !strcmp(argv[1], "window-init-loss")) return window_changes(1,0);
    if (argc == 2 && !strcmp(argv[1], "window-host-wait")) return window_changes(0,1);
    if (argc == 2 && !strcmp(argv[1], "window-pacing")) return sample_pacing(1);
    if (argc == 2 && !strcmp(argv[1], "gpu-pacing")) return sample_pacing(0);
    /* As the game runs. Steering the clock is an experiment: that one runs only
     * where the caller opts in to it as in the game, and is no part of the
     * tests that have to pass. */
    if (argc == 2 && !strcmp(argv[1], "window-scanout")) return sample_scanout(0,0);
    if (argc == 2 && !strcmp(argv[1], "window-scanout-covered")) return sample_scanout(0,1);
    if (argc == 2 && !strcmp(argv[1], "window-scanout-steered")) {
        const char *asked = getenv("RECOMP_SCANOUT_CLOCK");
        if (asked && !strcmp(asked, "1")) return sample_scanout(1,0);
        puts("experimental: only with RECOMP_SCANOUT_CLOCK=1");
        return 77;
    }
    if (argc == 2 && (!strcmp(argv[1], "window-fit") || !strcmp(argv[1], "window-tiny") ||
                      !strcmp(argv[1], "window-4x3") || !strcmp(argv[1], "window-ssaa")))
        return window_case(argv[1]);
#endif
    env_set("RECOMP_HEADLESS", "1");
    if (argc == 2 && !strcmp(argv[1], "native-canvas")) return native_canvas();
    if (argc == 2 && !strcmp(argv[1], "fractional-clip")) {
        if (!start_device(&modes[1])) return 2;
        fractional_clip(&modes[1]);
        return failures != 0;
    }
    if (argc == 2) {
        for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
            if (strcmp(argv[1], modes[i].name)) continue;
            if (modes[i].raster_height > 2160) test_budget = "2048";
            if (!start_device(&modes[i])) return 2;
            scenes(&modes[i]);
            return failures != 0;
        }
    }
    fprintf(stderr, "usage: %s guest720|guest900|guest1080|ssaa720|ssaa900|ssaa1080|guest1440|guest1800|guest2160|ssaa1440|ssaa1800|ssaa2160|fractional-clip|native-canvas"
#ifdef REPLAY_RASTER_WSI
            "|window-fit|window-tiny|window-4x3|window-ssaa|window-changes|window-pacing|gpu-pacing"
            "|window-kept|window-filter"
            "|window-init-loss|window-host-wait|window-scanout|window-scanout-covered|window-scanout-steered"
#endif
            "\n", argv[0]);
    return 2;
}

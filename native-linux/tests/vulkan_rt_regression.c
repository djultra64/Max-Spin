/* Render-target, ring and aliasing regressions for the shared Vulkan D3D8
 * backend (Linux and Windows). Headless: the real backend on a real GPU, no
 * game, window or assets; only the kernel services are stubbed here. Every
 * case runs in its own process, so a crash counts as that case failing.
 *
 *   vulkan_rt_regression          run every case
 *   vulkan_rt_regression <case>   run one case
 *
 * Linux: sh native-linux/tests/run_vulkan_rt_regression.sh
 * Own work: djultra64. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "d3d8_xbox.h"
#include "d3d8_combiners.h"
#include "d3d8_vk.h"
#include "d3d8_vk_rt.h"
#include "pc_vulkan.h"
#include "kernel/pc_frame_tag.h"
#include "pc_fixed_shaders.h"
#include "kernel/resource_provenance.h"
#include "kernel/resource_epoch_api.h"
#include "kernel/nv2a_executor_job.h"

#ifndef D3D_OK
#define D3D_OK ((HRESULT)0)
#endif

/* ── Kernel services ───────────────────────────────────────────────────── */

/* Contiguous allocations as xbox_ContiguousEpoch reports them. With no block
 * registered an address is untracked, as with heap reclaim switched off. */
static struct { uint32_t base, size; uint64_t epoch; int live; } g_block[64];
static unsigned g_blocks;

static void block_set(uint32_t base, uint32_t size, uint64_t epoch, int live)
{
    unsigned i;
    for (i = 0; i < g_blocks && g_block[i].base != base; i++) { }
    if (i == g_blocks) {
        if (g_blocks == sizeof g_block / sizeof g_block[0]) exit(3);
        g_blocks++;
    }
    g_block[i].base = base; g_block[i].size = size;
    g_block[i].epoch = epoch; g_block[i].live = live;
}

int xbox_ContiguousEpoch(uint32_t address, uint32_t bytes, uint32_t *base,
                         uint32_t *size, uint64_t *epoch)
{
    for (unsigned i = 0; i < g_blocks; i++)
        if (g_block[i].live && address >= g_block[i].base
            && (uint64_t)address + bytes <= (uint64_t)g_block[i].base + g_block[i].size) {
            *base = g_block[i].base; *size = g_block[i].size; *epoch = g_block[i].epoch;
            return 1;
        }
    return 0;
}
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *out) { (void)out; return 0; }
int nv2a_executor_is_owner(void) { return 0; }
int rjp_configure(int (*owner)(void)) { (void)owner; return 0; }
int rjp_enabled(void) { return 0; }
int rjp_coverage_begin(void) { return 0; }
void rjp_coverage_unknown(void) { }
void rjp_gpu_written(uint32_t a, uint32_t b, uint64_t e) { (void)a; (void)b; (void)e; }
int rjp_cpu_classify(uint32_t a, uint32_t b, uint64_t e) { (void)a; (void)b; (void)e; return 0; }
int rjp_write_native_rgba(uint32_t color, uint64_t epoch, uint64_t allocation, uint64_t contents,
                          uint32_t width, uint32_t height, uint32_t pitch)
{ (void)color; (void)epoch; (void)allocation; (void)contents; (void)width; (void)height; (void)pitch; return 0; }
int rjp_query(const RjpQuery *q, RjpProof *p) { (void)q; (void)p; return 0; }
int rjp_forget_allocation(uint64_t identity) { (void)identity; return 0; }
int rjp_query_diagnostic(const RjpQuery *q, RjpQueryDiagnostic *d) { (void)q; (void)d; return 0; }

/* ── Helpers ───────────────────────────────────────────────────────────── */

typedef struct { float x, y, z, rhw; uint32_t color; float u, v; } Vtx;
static IDirect3DDevice8 *g_dev;
static int g_failed;

#define CHECK(cond, ...) do { if (!(cond)) { printf("  FAIL: "); printf(__VA_ARGS__); \
    printf("\n"); g_failed = 1; } } while (0)

static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

/* num/den raster density, as render_config.c requests it for 720p * num/den. */
static unsigned g_canvas_width = 1280, g_canvas_height = 720;
static int device(unsigned num, unsigned den)
{
    D3DPRESENT_PARAMETERS pp;
    IDirect3D8 *d3d;
    const char *test_cache=getenv("MAXSPIN_TEST_PIPELINE_CACHE");
    set_env("RECOMP_SHADER_CACHE",test_cache && *test_cache ? test_cache : "0");
    set_env("RECOMP_GUEST_AA1", "1");
    if (num != den && !d3d8_vk_set_guest_raster_scale(num, den)) return 0;
    d3d = xbox_Direct3DCreate8(0);
    memset(&pp, 0, sizeof pp);
    pp.BackBufferWidth = g_canvas_width; pp.BackBufferHeight = g_canvas_height;
    if (!d3d || FAILED(d3d->lpVtbl->CreateDevice(d3d, 0, 0, NULL, 0, &pp, &g_dev))) return 0;
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 0);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_COLORWRITEENABLE, 0xF);
    return 1;
}

/* A surface as route_guest_surface passes it: pitches in bytes, a full clip. */
static D3D8VkTarget surface(uint32_t color, uint32_t zeta, uint32_t w, uint32_t h, uint32_t format)
{
    D3D8VkTarget t;
    uint32_t backing = w * ((format & 0xffffu) == 0x1128u ? 2u : 1u);
    memset(&t, 0, sizeof t);
    t.color = color; t.zeta = zeta; t.width = w; t.height = h;
    t.color_pitch = backing * 4u; t.zeta_pitch = zeta ? backing * 4u : 0;
    t.format = format; t.clip_width = w; t.clip_height = h;
    return t;
}

static int select_surface(D3D8VkTarget t) { return d3d8_vk_rt_select(&t); }

static HRESULT quad(float x0, float y0, float x1, float y1, float z, uint32_t c,
                    float u0, float v0, float u1, float v1)
{
    Vtx q[6] = {
        { x0, y0, z, 1, c, u0, v0 }, { x1, y0, z, 1, c, u1, v0 }, { x0, y1, z, 1, c, u0, v1 },
        { x1, y0, z, 1, c, u1, v0 }, { x1, y1, z, 1, c, u1, v1 }, { x0, y1, z, 1, c, u0, v1 },
    };
    return g_dev->lpVtbl->DrawPrimitiveUP(g_dev, D3DPT_TRIANGLELIST, 2, q, sizeof q[0]);
}

static void clear(uint32_t argb)
{
    g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET, argb, 1.0f, 0);
}

static void present(void) { g_dev->lpVtbl->Present(g_dev, NULL, NULL, NULL, NULL); }

static uint8_t *read_surface(uint32_t color, uint32_t w, uint32_t h)
{
    uint8_t *p = calloc((size_t)w * h, 4);
    if (!p || d3d8_vk_rt_readback(color, p, w * 4u) != 1) { free(p); return NULL; }
    return p;
}

static uint32_t rgb_at(const uint8_t *p, uint32_t w, uint32_t x, uint32_t y)
{
    const uint8_t *q = p + ((size_t)y * w + x) * 4u;
    return (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
}

#define CHECK_PIXEL(p, w, x, y, want) do { uint32_t got_ = rgb_at(p, w, x, y); \
    CHECK(got_ == (want), "pixel %u,%u is %06X, expected %06X", (unsigned)(x), (unsigned)(y), \
          (unsigned)got_, (unsigned)(want)); } while (0)

/* Final combiner D = one register, G = its alpha; stage 2 optionally samples. */
static void combiner(unsigned reg, int stage2)
{
    DWORD zero[8] = { 0 };
    d3d8_combiners_set_nv2a(zero, zero, zero, zero, zero, zero, 1,
                            reg, (0x10u | reg) << 8, 0, 0, stage2 ? 1u << 10 : 0);
}

/* ── Cases ─────────────────────────────────────────────────────────────── */

static void basic_surface_and_alias(void)
{
    uint8_t *p;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(surface(0x80100000u, 0x80400000u, 256, 256, 0x128)) == 1, "select");
    clear(0xFFFF0000u);
    CHECK(quad(0, 0, 128, 256, 0, 0xFF00FF00u, 0, 0, 1, 1) == D3D_OK, "draw");
    CHECK(select_surface(surface(0x80800000u, 0x80C00000u, 256, 256, 0x128)) == 1, "second select");
    CHECK(d3d8_vk_rt_bind(0, 0x80100000u, 256, 256, D3DFMT_LIN_A8R8G8B8) == 1, "alias bind");
    p = read_surface(0x80100000u, 256, 256);
    CHECK(p != NULL, "readback");
    if (p) { CHECK_PIXEL(p, 256, 10, 10, 0x00FF00u); CHECK_PIXEL(p, 256, 200, 10, 0xFF0000u); }
    free(p);
}

/* The surfaces the game logs name, at 2160p internal (3x). */
static void budget_observed_surfaces_2160p(void)
{
    D3D8VkTarget set[] = {
        surface(0x80104000u, 0x80B90000u, 1280, 720, 0x1128),
        surface(0x8080C000u, 0,           1280, 720, 0x128),
        surface(0x80104000u, 0x80488000u,  640, 480, 0x1128),
        surface(0x806E4000u, 0x80104000u, 1280, 720, 0x128),
        surface(0x80A68000u, 0x80104000u, 1280, 720, 0x128),
    };
    if (!device(2160, 720)) { CHECK(0, "no Vulkan device"); return; }
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) {
        set[i].extent_is_minimum = 1;
        int r = d3d8_vk_rt_select(&set[i]);
        CHECK(r == 1, "surface %u (color %08X) returned %d", i, set[i].color, r);
    }
}

/* Many distinct targets over frames: superseded ones must be reclaimed, the
 * presented one must survive. */
static void budget_reclaims_old_targets(void)
{
    uint8_t *p;
    set_env("RECOMP_RT_BUDGET_MB", "32");
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(surface(0x80100000u, 0x80500000u, 1280, 720, 0x128)) == 1, "first select");
    clear(0xFFFF0000u);
    CHECK(d3d8_vk_rt_present(0x80100000u) == 1, "present select");
    present();
    for (unsigned i = 0; i < 40; i++) {
        int r = select_surface(surface(0x81000000u + i * 0x00800000u,
                                       0xA0000000u + i * 0x00400000u, 1280, 720, 0x128));
        CHECK(r == 1, "target %u returned %d", i, r);
        if (r != 1) break;
        clear(0xFF00FF00u);
        present();
    }
    p = read_surface(0x80100000u, 1280, 720);
    CHECK(p != NULL, "presented surface lost");
    if (p) CHECK_PIXEL(p, 1280, 640, 360, 0xFF0000u);
    free(p);
}

/* Targets whose guest memory was freed are reclaimable at once. */
static void budget_reclaims_freed_targets(void)
{
    set_env("RECOMP_RT_BUDGET_MB", "32");
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    for (unsigned i = 0; i < 40; i++) {
        uint32_t color = 0x81000000u + i * 0x00800000u;
        block_set(color, 0x00800000u, i + 1, 1);
        int r = select_surface(surface(color, color + 0x00400000u, 1280, 720, 0x128));
        CHECK(r == 1, "target %u returned %d", i, r);
        if (r != 1) break;
        clear(0xFF00FF00u);
        CHECK(d3d8_vk_rt_select(NULL) == 1, "back to main");
        block_set(color, 0x00800000u, i + 1, 0);
    }
}

/* A surface first used through a small clip and then through a larger one is
 * one guest surface: its pixels and depth carry over. */
static void growth_keeps_color_and_depth(void)
{
    uint8_t *p;
    D3D8VkTarget small = surface(0x80100000u, 0x80500000u, 640, 480, 0x128), large = small;
    small.width = 320; small.height = 240; small.clip_width = 320; small.clip_height = 240;
    small.extent_is_minimum = large.extent_is_minimum = 1;
    if (!device(1440, 720)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(d3d8_vk_rt_select(&small) == 1, "small select");
    g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFF0000u, 0.5f, 0);
    CHECK(d3d8_vk_rt_select(&large) == 1, "grown select");
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZWRITEENABLE, 1);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    quad(0, 0, 320, 240, 0.75f, 0xFF00FF00u, 0, 0, 1, 1); /* behind: rejected */
    quad(0, 0, 50, 50, 0.25f, 0xFF0000FFu, 0, 0, 1, 1);   /* in front */
    p = read_surface(0x80100000u, 640, 480);
    CHECK(p != NULL, "readback");
    if (p) {
        CHECK_PIXEL(p, 640, 100, 100, 0xFF0000u);
        CHECK_PIXEL(p, 640, 10, 10, 0x0000FFu);
        CHECK_PIXEL(p, 640, 500, 400, 0x000000u);
    }
    free(p);
}

/* Growing back into an existing larger generation: it takes the smaller one's
 * newer pixels, and keeps its own when the smaller one was never drawn. */
static void growth_reuses_older_generation(void)
{
    uint8_t *p;
    D3D8VkTarget big = surface(0x80100000u, 0x80500000u, 640, 480, 0x128);
    D3D8VkTarget small = big, grown = big;
    small.width = small.clip_width = 320;
    small.height = small.clip_height = 240;
    grown.extent_is_minimum = 1;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(big) == 1, "big select");
    clear(0xFFFF0000u);
    CHECK(select_surface(small) == 1, "small select");
    CHECK(select_surface(grown) == 1, "grown select");
    p = read_surface(0x80100000u, 640, 480);
    CHECK(p != NULL, "readback");
    if (p) CHECK_PIXEL(p, 640, 10, 10, 0xFF0000u); /* untouched source */
    free(p);
    CHECK(select_surface(small) == 1, "small again");
    clear(0xFF00FF00u);
    CHECK(select_surface(grown) == 1, "grown again");
    p = read_surface(0x80100000u, 640, 480);
    CHECK(p != NULL, "second readback");
    if (p) {
        CHECK_PIXEL(p, 640, 10, 10, 0x00FF00u);
        CHECK_PIXEL(p, 640, 500, 400, 0xFF0000u);
    }
    free(p);
}

/* Reused guest memory must not keep answering with the old render target.
 * Freed but not yet reused, it still holds what was drawn there. */
static void freed_memory_is_not_an_alias(void)
{
    D3D8VkTarget depth;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    block_set(0x80400000u, 0x00200000u, 1, 1);
    CHECK(select_surface(surface(0x80400000u, 0x80800000u, 640, 480, 0x128)) == 1, "select");
    memset(&depth, 0, sizeof depth);
    block_set(0x80900000u, 0x00200000u, 2, 1);
    depth.zeta = 0x80900000u; depth.width = depth.height = 256; depth.zeta_pitch = 512;
    depth.color_pitch = 512; depth.format = 0x0113; depth.clip_width = depth.clip_height = 256;
    CHECK(d3d8_vk_rt_select(&depth) == 1, "depth-only select");
    CHECK(d3d8_vk_rt_select(NULL) == 1, "back to main");
    CHECK(d3d8_vk_rt_bind(0, 0x80400000u, 640, 480, D3DFMT_LIN_A8R8G8B8) == 1, "live color alias");
    CHECK(d3d8_vk_rt_bind(1, 0x80900000u, 256, 256, D3DFMT_LIN_D16) == 1, "live depth alias");

    block_set(0x80900000u, 0x00200000u, 2, 0); /* freed */
    CHECK(d3d8_vk_rt_bind(1, 0x80900000u, 256, 256, D3DFMT_LIN_D16) == 1,
          "freed depth lost before its memory was reused");
    block_set(0x80400000u, 0x00200000u, 3, 1); /* freed and allocated again */
    block_set(0x80900000u, 0x00200000u, 4, 1);
    CHECK(d3d8_vk_rt_bind(0, 0x80400000u, 640, 480, D3DFMT_LIN_A8R8G8B8) == 0,
          "stale color target still bound over reused memory");
    CHECK(d3d8_vk_rt_bind(0, 0x80400000u, 256, 256, D3DFMT_A8R8G8B8) == 0,
          "stale color target still drops a texture of another size");
    CHECK(d3d8_vk_rt_bind(1, 0x80900000u, 256, 256, D3DFMT_LIN_D16) == 0,
          "stale depth target still bound over reused memory");
    CHECK(select_surface(surface(0x80400000u, 0x80800000u, 640, 480, 0x128)) == 1, "reselect");
    CHECK(d3d8_vk_rt_select(NULL) == 1, "back to main");
    CHECK(d3d8_vk_rt_bind(0, 0x80400000u, 640, 480, D3DFMT_LIN_A8R8G8B8) == 1, "new target alias");
}

/* Memory that is now a depth buffer holds GPU data: neither the old color
 * target nor an upload of the CPU bytes stands for it. */
static void reused_as_depth_is_not_uploaded(void)
{
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    block_set(0x80100000u, 0x00400000u, 1, 1);
    CHECK(select_surface(surface(0x80100000u, 0x80600000u, 640, 480, 0x128)) == 1, "color use");
    CHECK(d3d8_vk_rt_select(NULL) == 1, "main");
    block_set(0x80100000u, 0x00400000u, 2, 1);
    CHECK(select_surface(surface(0x80A00000u, 0x80100000u, 1280, 720, 0x128)) == 1, "depth use");
    CHECK(d3d8_vk_rt_select(NULL) == 1, "main");
    CHECK(d3d8_vk_rt_bind(0, 0x80100000u, 1280, 720, D3DFMT_LIN_A8B8G8R8) == -1, "depth read as ABGR");
    CHECK(d3d8_vk_rt_bind(0, 0x80100000u, 640, 480, D3DFMT_LIN_A8R8G8B8) == -1, "stale color over depth");
}

/* Game's stage-0 feedback view reads the packed bytes of the active zeta
 * buffer, including stencil, at the current raster density. djultra64. */
static void active_zeta_abgr_feedback(unsigned density)
{
    enum { W = 1280, H = 720, PITCH = W * 4 };
    const uint32_t zeta=0x80104000u, color=0x80A68000u;
    const D3DRECT top={0,0,W,H/2};
    const D3DRECT bottom={0,H/2,W,H};
    if(!device(density,1)) { CHECK(0,"no Vulkan device"); return; }

    block_set(zeta,0x00400000u,1,1);
    CHECK(select_surface(surface(zeta,0x80488000u,640,480,0x1128))==1,"earlier AA1 color");
    clear(0xffff00ffu);
    block_set(zeta,0x00400000u,2,1);
    CHECK(select_surface(surface(0x806E4000u,zeta,W,H,0x128))==1,"first AA0 target");
    CHECK(select_surface(surface(color,zeta,W,H,0x128))==1,"second AA0 target");
    unsigned both = D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    g_dev->lpVtbl->Clear(g_dev,0,NULL,both,0,0x962d63u/16777215.0f,0x79);
    g_dev->lpVtbl->Clear(g_dev,1,&top,both,0,0x1ac570u/16777215.0f,0x3e);
    CHECK(d3d8_vk_rt_bind_pitched(0,zeta,W,H,D3DFMT_LIN_A8B8G8R8,PITCH-4)==-1,"pitch mismatch");
    CHECK(d3d8_vk_rt_bind_pitched(0,zeta,W,H-1,D3DFMT_LIN_A8B8G8R8,PITCH)==-1,"height mismatch");
    CHECK(d3d8_vk_rt_bind_pitched(0,zeta,W,H,D3DFMT_LIN_A8B8G8R8,0)==-1,"unknown pitch");
    CHECK(d3d8_vk_rt_bind_pitched(0,zeta,W,H,D3DFMT_LIN_A8B8G8R8,PITCH)==1,"active packed bind");
    CHECK(quad(0,0,W,H,0,0xffffffffu,0,0,1,1)==D3D_OK,"feedback draw");

    /* Clear only stencil and bind again while the same depth image stays
     * active. Queued draws keep their original input and zeta is restored. */
    g_dev->lpVtbl->Clear(g_dev,1,&bottom,D3DCLEAR_STENCIL,0,1.0f,0xaa);
    CHECK(d3d8_vk_rt_bind_pitched(0,zeta,W,H,D3DFMT_LIN_A8B8G8R8,PITCH)==1,"packed bind after stencil clear");
    CHECK(quad(0,H/2,W,H,0,0xffffffffu,0,0.5f,1,1)==D3D_OK,"refreshed feedback draw");
    g_dev->lpVtbl->SetTexture(g_dev,0,NULL);
    uint8_t *pixels=read_surface(color,W,H);
    CHECK(pixels!=NULL,"RGBA readback");
    if(pixels) {
        const uint8_t *a=pixels+((size_t)(H/4)*W+W/2)*4;
        const uint8_t *b=pixels+((size_t)(H*3/4)*W+W/2)*4;
        const uint8_t want_a[]={0x3e,0x70,0xc5,0x1a};
        const uint8_t want_b[]={0xaa,0x63,0x2d,0x96};
        CHECK(!memcmp(a,want_a,4),"top RGBA %02x%02x%02x%02x, expected 3e70c51a",a[0],a[1],a[2],a[3]);
        CHECK(!memcmp(b,want_b,4),"bottom RGBA %02x%02x%02x%02x, expected aa632d96",b[0],b[1],b[2],b[3]);
    }
    free(pixels);

    g_dev->lpVtbl->SetRenderState(g_dev,D3DRS_ZENABLE,1);
    g_dev->lpVtbl->SetRenderState(g_dev,D3DRS_ZWRITEENABLE,0);
    g_dev->lpVtbl->SetRenderState(g_dev,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    CHECK(quad(0,0,W,H,0.3f,0xff00ff00u,0,0,1,1)==D3D_OK,"depth test after feedback");
    pixels=read_surface(color,W,H);
    CHECK(pixels!=NULL,"depth comparison readback");
    if(pixels) {
        CHECK_PIXEL(pixels,W,W/2,H/4,0x3e70c5u);
        CHECK_PIXEL(pixels,W,W/2,H*3/4,0x00ff00u);
    }
    free(pixels);
}
static void active_zeta_abgr_feedback_1x(void) { active_zeta_abgr_feedback(1); }
static void active_zeta_abgr_feedback_2x(void) { active_zeta_abgr_feedback(2); }

/* A batch that samples the surface it draws into reads a copy of it. */
static void feedback_reads_current_target(void)
{
    uint8_t *p;
    if (!device(1440, 720)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(surface(0x80100000u, 0x80500000u, 256, 256, 0x128)) == 1, "select");
    clear(0xFF000000u);
    quad(0, 0, 128, 256, 0, 0xFFFF0000u, 0, 0, 1, 1);
    CHECK(d3d8_vk_rt_bind(0, 0x80100000u, 256, 256, D3DFMT_LIN_A8R8G8B8) == 1, "feedback bind");
    CHECK(quad(128, 0, 256, 256, 0, 0xFFFFFFFFu, 0, 0, 0.5f, 1) == D3D_OK, "feedback draw");
    g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
    p = read_surface(0x80100000u, 256, 256);
    CHECK(p != NULL, "readback");
    if (p) CHECK_PIXEL(p, 256, 192, 128, 0xFF0000u);
    free(p);
    quad(0, 0, 128, 256, 0, 0xFF0000FFu, 0, 0, 1, 1);
    CHECK(d3d8_vk_rt_bind(0, 0x80100000u, 256, 256, D3DFMT_LIN_A8R8G8B8) == 1, "second bind");
    quad(128, 0, 256, 256, 0, 0xFFFFFFFFu, 0, 0, 0.5f, 1);
    p = read_surface(0x80100000u, 256, 256);
    CHECK(p != NULL, "second readback");
    if (p) CHECK_PIXEL(p, 256, 192, 128, 0x0000FFu);
    free(p);
}

/* Same through register combiners, stage 2 as the logs show it, plus a stage
 * that stays bound but is not sampled. */
static void feedback_stage2_combiner(void)
{
    uint8_t *p;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(surface(0x806E4000u, 0x80104000u, 256, 256, 0x128)) == 1, "select");
    combiner(NV2A_REG_V0, 0);
    clear(0xFFFF0000u);
    CHECK(d3d8_vk_rt_bind(2, 0x806E4000u, 256, 256, D3DFMT_LIN_A8R8G8B8) == 1, "feedback bind");
    /* Stage 2 has no coordinates here and reads texel 0,0 alone. */
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_MINFILTER, D3DTEXF_POINT);
    combiner(NV2A_REG_T2, 1);
    quad(128, 0, 256, 256, 0, 0xFF808080u, 0, 0, 1, 1);
    combiner(NV2A_REG_V0, 0);
    CHECK(quad(0, 0, 64, 64, 0, 0xFF0000FFu, 0, 0, 1, 1) == D3D_OK, "draw with stage left bound");
    combiner(NV2A_REG_T2, 1);
    quad(64, 64, 128, 128, 0, 0xFF808080u, 0, 0, 1, 1);
    p = read_surface(0x806E4000u, 256, 256);
    CHECK(p != NULL, "readback");
    if (p) {
        CHECK_PIXEL(p, 256, 200, 10, 0xFF0000u);
        CHECK_PIXEL(p, 256, 100, 100, 0x0000FFu); /* texel 0,0 had turned blue */
    }
    free(p);
}

/* A normal map displaces the two sample coordinates independently. The
 * signed variant is used by the power-shot wake. The color pass should see
 * the court behind it, never the blue normal texture. Own work: djultra64. */
static void signed_scene_distortion(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = pos; o.diffuse = 1;\n"
        "    o.tex0 = float4(0.5, 0.5, 0, 1);\n"
        "    o.tex1 = float4(96, 0, 128.5, 1);\n"
        "    o.tex2 = float4(0, 254, 127.75, 1);\n"
        "    return o;\n}";
    static const float coords[] = {-1,-1,0,1, 3,-1,0,1, -1,3,0,1};
    static const uint16_t indices[] = {0,1,2};
    static const float constants[192 * 4] = {0};
    static const PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510001, 1, vs, constants, 1, 1, {1,1},
                                  coords, 3, indices, 3};
    static const struct { unsigned mapping, expected; } cases[] = {
        {0x00, 0xFFFF00}, {0x11, 0x00FF00}, {0x01, 0x0000FF}, {0x10, 0xFF0000}, {0x11, 0x00FF00}
    };
    DWORD zero[8] = {0};
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    /* RGB (1,128,255) maps to (-1,0,1). The green channel must index row
     * 127. A symmetric 2*x-1 approximation would instead read row 128. */
    CHECK(select_surface(surface(0x80100000u, 0, 64, 64, 0x128)) == 1, "normal map");
    clear(0xFF0180FFu);
    CHECK(select_surface(surface(0x806E4000u, 0, 256, 256, 0x128)) == 1, "scene");
    combiner(NV2A_REG_V0, 0);
    clear(0xFF00FF00u);
    CHECK(quad(64,0,256,128,0,0xFFFF0000u,0,0,1,1)==D3D_OK, "top right");
    CHECK(quad(0,128,64,256,0,0xFF0000FFu,0,0,1,1)==D3D_OK, "bottom left");
    CHECK(quad(64,128,256,256,0,0xFFFFFF00u,0,0,1,1)==D3D_OK, "bottom right");
    CHECK(select_surface(surface(0x80900000u, 0, 64, 64, 0x128)) == 1, "output");
    CHECK(d3d8_vk_rt_bind(0,0x80100000u,64,64,D3DFMT_LIN_A8R8G8B8) == 1, "bind normal");
    CHECK(d3d8_vk_rt_bind(2,0x806E4000u,256,256,D3DFMT_LIN_A8R8G8B8) == 1, "bind scene");
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    g_dev->lpVtbl->SetTextureStageState(g_dev, 2, D3DTSS_MINFILTER, D3DTEXF_POINT);
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        d3d8_combiners_set_texture_shader_control(cases[i].mapping, 0);
        d3d8_combiners_set_nv2a(zero,zero,zero,zero,zero,zero,1,NV2A_REG_T2,0x1A00,0,0,0x2621);
        clear(0xFF000000u);
        CHECK(pc_vk_draw_mesh(&mesh)==PC_VK_MESH_DRAWN, "scene lookup %02x", cases[i].mapping);
        uint8_t *p = read_surface(0x80900000u, 64, 64);
        CHECK(p != NULL, "scene readback");
        if (p) CHECK_PIXEL(p,64,32,32,cases[i].expected);
        free(p);
    }
}

/* A ring that fills between one draw's allocations must not let later draws
 * overwrite that draw's vertices. */
static void ring_flush_keeps_queued_draws(void)
{
    enum { W = 512, H = 256, DRAWS = 90000, BIG = 66667 };
    uint8_t *p;
    Vtx *zero = calloc((size_t)BIG * 3, sizeof *zero);
    unsigned missing = 0, first = 0;
    if (!zero || !device(1, 1)) { CHECK(0, "no Vulkan device"); free(zero); return; }
    CHECK(select_surface(surface(0x80100000u, 0x80500000u, W, H, 0x128)) == 1, "select");
    clear(0xFF000000u);
    for (unsigned i = 0; i < DRAWS; i++) {
        float x = (float)(i % W), y = (float)(i / W);
        Vtx t[3] = { { x + 0.05f, y + 0.05f, 0, 1, 0xFFFF0000u, 0, 0 },
                     { x + 1.3f,  y + 0.05f, 0, 1, 0xFFFF0000u, 0, 0 },
                     { x + 0.05f, y + 1.3f,  0, 1, 0xFFFF0000u, 0, 0 } };
        g_dev->lpVtbl->DrawPrimitiveUP(g_dev, D3DPT_TRIANGLELIST, 1, t, sizeof t[0]);
    }
    /* Degenerate triangles: they paint nothing, but occupy the vertex ring. */
    g_dev->lpVtbl->DrawPrimitiveUP(g_dev, D3DPT_TRIANGLELIST, BIG, zero, sizeof *zero);
    free(zero);
    p = read_surface(0x80100000u, W, H);
    CHECK(p != NULL, "readback");
    if (!p) return;
    for (unsigned i = 0; i < DRAWS; i++)
        if (rgb_at(p, W, i % W, i / W) != 0xFF0000u) { if (!missing) first = i; missing++; }
    CHECK(missing == 0, "%u of %u draws lost their vertices (first %u)", missing, (unsigned)DRAWS, first);
    free(p);
}

/* More texture combinations in one frame than the descriptor pool holds. The
 * renderer reuses the set of a combination it has already seen, so each draw
 * needs its own. Only stage 0 is sampled and its color identifies the draw. */
static void many_texture_changes_keep_drawing(void)
{
    enum { W = 128, H = 128, N = 21, DRAWS = 9000 };
    IDirect3DTexture8 *t[N] = { NULL };
    uint8_t *p;
    unsigned missing = 0;
    uint64_t before, single;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    for (unsigned i = 0; i < N; i++) {
        D3DLOCKED_RECT r;
        CHECK(SUCCEEDED(g_dev->lpVtbl->CreateTexture(g_dev, 1, 1, 1, 0, D3DFMT_LIN_A8R8G8B8, 0, &t[i])),
              "texture %u", i);
        if (!t[i] || FAILED(t[i]->lpVtbl->LockRect(t[i], 0, &r, NULL, 0))) return;
        *(uint32_t *)r.pBits = 0xFF000000u | (i + 1) * 0x0B0C05u;
        t[i]->lpVtbl->UnlockRect(t[i], 0);
    }
    CHECK(select_surface(surface(0x80100000u, 0x80500000u, W, H, 0x128)) == 1, "select");
    /* The first round uploads the textures. The second measures the
     * submissions that one readback needs. */
    single = 0;
    for (unsigned round = 0; round < 3; round++) {
        const unsigned draws = round == 2 ? DRAWS : N;
        before = pc_vk_completed_submissions();
        clear(0xFF000000u);
        for (unsigned i = 0; i < draws; i++) {
            float x = (float)(i % W), y = (float)(i / W);
            Vtx v[3] = { { x + 0.05f, y + 0.05f, 0, 1, 0xFFFFFFFFu, 0, 0 },
                         { x + 1.3f,  y + 0.05f, 0, 1, 0xFFFFFFFFu, 0, 0 },
                         { x + 0.05f, y + 1.3f,  0, 1, 0xFFFFFFFFu, 0, 0 } };
            g_dev->lpVtbl->SetTexture(g_dev, 0, (IDirect3DBaseTexture8 *)t[i % N]);
            g_dev->lpVtbl->SetTexture(g_dev, 1, (IDirect3DBaseTexture8 *)t[i / N % N]);
            g_dev->lpVtbl->SetTexture(g_dev, 2, (IDirect3DBaseTexture8 *)t[i / N / N]);
            g_dev->lpVtbl->DrawPrimitiveUP(g_dev, D3DPT_TRIANGLELIST, 1, v, sizeof v[0]);
        }
        p = read_surface(0x80100000u, W, H);
        CHECK(p != NULL, "readback");
        if (!p) return;
        if (round < 2) {
            single = pc_vk_completed_submissions() - before;
            free(p);
            continue;
        }
        CHECK(pc_vk_completed_submissions() - before > single, "the descriptor pool was never full");
        for (unsigned i = 0; i < DRAWS; i++)
            missing += rgb_at(p, W, i % W, i / W) != (i % N + 1) * 0x0B0C05u;
        CHECK(missing == 0, "%u of %u draws were dropped or used another texture", missing, (unsigned)DRAWS);
        free(p);
    }
    /* Keep one image live across the retirement of all its neighbours. */
    for (unsigned stage=0;stage<3;++stage) g_dev->lpVtbl->SetTexture(g_dev,stage,NULL);
    for (unsigned i=0;i<N-1;i++) t[i]->lpVtbl->Release(t[i]);
    for (unsigned round=0;round<8;round++) {
        Vtx v[3]={{0,0,0,1,0xffffffffu,0,0},{4,0,0,1,0xffffffffu,0,0},
                  {0,4,0,1,0xffffffffu,0,0}};
        clear(0xff000000u);
        g_dev->lpVtbl->SetTexture(g_dev,0,(IDirect3DBaseTexture8 *)t[N-1]);
        g_dev->lpVtbl->DrawPrimitiveUP(g_dev,D3DPT_TRIANGLELIST,1,v,sizeof v[0]);
        p=read_surface(0x80100000u,W,H);
        CHECK(p && rgb_at(p,W,0,0)==N*0x0B0C05u,"live texture lost after retirement %u",round);
        free(p);
    }
    g_dev->lpVtbl->SetTexture(g_dev,0,NULL);
    t[N-1]->lpVtbl->Release(t[N-1]);
    pc_vk_shutdown();
}

/* A draw larger than the whole ring is refused, not written past its end. */
static void oversize_draw_is_refused(void)
{
    enum { PRIMS = 600000 };
    Vtx *v = calloc((size_t)PRIMS * 3, sizeof *v);
    uint8_t *p;
    if (!v || !device(1, 1)) { CHECK(0, "no Vulkan device"); free(v); return; }
    CHECK(select_surface(surface(0x80100000u, 0x80500000u, 256, 256, 0x128)) == 1, "select");
    CHECK(FAILED(g_dev->lpVtbl->DrawPrimitiveUP(g_dev, D3DPT_TRIANGLELIST, PRIMS, v, sizeof *v)),
          "oversize draw accepted");
    free(v);
    clear(0xFF000000u);
    CHECK(quad(0, 0, 256, 256, 0, 0xFF00FF00u, 0, 0, 1, 1) == D3D_OK, "draw after refusal");
    p = read_surface(0x80100000u, 256, 256);
    CHECK(p != NULL, "readback");
    if (p) CHECK_PIXEL(p, 256, 128, 128, 0x00FF00u);
    free(p);
}

/* A new owner at the same address must not inherit a previous loading card,
 * even when it starts with a partial draw and the descriptor is identical.
 * Merely freeing and revisiting the completed image preserves the picture. */
static void reused_color(int gap)
{
    D3D8VkTarget target = surface(0x80100000u, 0x80500000u, 640, 480, 0x128);
    if (!device(2, 1)) { CHECK(0, "no Vulkan device"); return; }
    block_set(target.color, 0x00200000u, 1, 1);
    block_set(target.zeta, 0x00200000u, 2, 1);
    CHECK(select_surface(target) == 1, "initial target");
    g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFF0000u, 0.5f, 0);
    if (gap) {
        block_set(target.color, 0x00200000u, 1, 0);
        CHECK(select_surface(target) == 1, "freed target");
        uint8_t *old = read_surface(target.color, 640, 480);
        CHECK(old != NULL, "read completed picture");
        if (old) CHECK_PIXEL(old, 640, 400, 220, 0xFF0000u);
        free(old);
        CHECK(d3d8_vk_rt_select(NULL) == 1, "main");
    }
    block_set(target.color, 0x00200000u, 3, 1);
    CHECK(select_surface(target) == 1, "same descriptor, new color");
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    quad(0, 0, 320, 480, 0.25f, 0xFF00FF00u, 0, 0, 1, 1);
    quad(320, 0, 640, 240, 0.75f, 0xFF0000FFu, 0, 0, 1, 1);
    uint8_t *p = read_surface(target.color, 640, 480);
    CHECK(p != NULL, "read new color");
    if (p) {
        CHECK_PIXEL(p, 640, 100, 100, 0x00FF00u);
        CHECK_PIXEL(p, 640, 400, 100, 0); /* unchanged depth still rejects this draw */
        CHECK_PIXEL(p, 640, 400, 400, 0); /* previous card gone outside new content */
    }
    free(p);
}
static void active_color_owner_changed(void) { reused_color(0); }
static void parked_color_owner_changed(void) { reused_color(1); }

static void replaced_depth(int grow)
{
    D3D8VkTarget full = surface(0x80100000u, 0x80500000u, 640, 480, 0x128), target = full;
    if (grow) {
        target.width = target.clip_width = 320;
        target.height = target.clip_height = 240;
        target.extent_is_minimum = full.extent_is_minimum = 1;
    }
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    block_set(target.color, 0x00200000u, 1, 1);
    block_set(target.zeta, 0x00200000u, 2, 1);
    CHECK(d3d8_vk_rt_select(&target) == 1, "first depth");
    g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFFFF0000u, 0.25f, 0);
    block_set(target.zeta, 0x00200000u, 3, 1);
    CHECK(d3d8_vk_rt_select(&full) == 1, "new depth");
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
    g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    quad(0, 0, 160, 240, 0.75f, 0xFF00FF00u, 0, 0, 1, 1);
    uint8_t *p = read_surface(target.color, 640, 480);
    CHECK(p != NULL, "read new depth");
    if (p) {
        CHECK_PIXEL(p, 640, 100, 100, 0x00FF00u); /* the new depth starts at 1 */
        CHECK_PIXEL(p, 640, 220, 100, 0xFF0000u); /* unchanged color */
    }
    free(p);
}
static void active_depth_owner_changed(void) { replaced_depth(0); }
static void grown_depth_owner_changed(void) { replaced_depth(1); }

/* Presentation of the last GPU picture is unchanged when its memory is freed. */
static void present_survives_free(void)
{
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    block_set(0x80100000u, 0x00400000u, 1, 1);
    CHECK(select_surface(surface(0x80100000u, 0x80600000u, 640, 480, 0x128)) == 1, "select");
    clear(0xFF00FF00u);
    CHECK(d3d8_vk_rt_present(0x80100000u) == 1, "present select");
    block_set(0x80100000u, 0x00400000u, 1, 0);
    CHECK(d3d8_vk_rt_present(0x80100000u) == 1, "present after free");
    present();
}

/* One pass, no disk resources. Two weighted joint translations, an occluder,
 * an alpha-tested hole, a translucent layer, a stencil mask and a flat HUD.
 * The reference renderer and the experimental one must give the same pixels. */
static void match_layers(void)
{
    if (!device(1,1)) { CHECK(0,"no Vulkan device"); return; }
    const uint32_t target = 0x80100000u;
    CHECK(select_surface(surface(target,0x80500000u,640,480,0x128)) == 1,"match target");
    combiner(NV2A_REG_V0,0);
    g_dev->lpVtbl->Clear(g_dev,0,NULL,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0xff000000u,1,0);
    static const char skin[] = VS_OUT_DECL
        "cbuffer Pose : register(b1) { float4 joint[2]; };\n"
        "VS_OUT main(float4 p:ATTR0, float4 w:ATTR1) {\n"
        " VS_OUT o = (VS_OUT)0; o.pos = p + joint[0]*w.x + joint[1]*w.y;\n"
        " o.diffuse=float4(1,0,0,1); return o; }\n";
    const float vertices[] = {
        -0.75f,-0.5f,0.4f,1, 0.5f,0.5f,0,0,  0.25f,-0.5f,0.4f,1, 0.5f,0.5f,0,0,
         0.25f, 0.5f,0.4f,1, 0.5f,0.5f,0,0, -0.75f, 0.5f,0.4f,1, 0.5f,0.5f,0,0
    };
    const uint16_t indices[] = {0,1,2,0,2,3};
    const float pose[192*4] = {0.125f,0,0,0, 0.375f,0,0,0};
    const PcVkMesh mesh = {PC_VK_TRIANGLES,0xa7710001,3,skin,pose,1,1,{1,1},vertices,4,indices,6,0,NULL};
    PcFrameTag tag = {.version=PC_FRAME_TAG_VERSION,.valid=PC_TAG_HAS_ACTOR|PC_TAG_HAS_PHASE,
                      .phase=PC_TAG_PHASE_REPLAY,.actor=1};
    pc_vk_tag_draws(&tag);
    PcVkMaterial m = {.depth_test=1,.depth_write=1,.depth_func=D3DCMP_LESS,
                      .cull=D3DCULL_NONE,.color_mask=15};
    CHECK(pc_vk_set_material(&m) && pc_vk_draw_mesh(&mesh)==PC_VK_MESH_DRAWN,"weighted mesh");
    pc_vk_tag_draws(NULL);
    /* These three draws use the same immutable pipeline. State must change
     * even without a pipeline bind, including while compilation is pending. */
    CHECK(SUCCEEDED(quad(0,0,640,480,.7f,0xff00ff00,0,0,1,1)),"court behind mesh");
    m.depth_write = 0;
    m.depth_func = D3DCMP_ALWAYS;
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(0,0,80,480,.1f,0xff0000ff,0,0,1,1)),"no Z write");
    m.depth_func = D3DCMP_LESS;
    m.stencil_test = 1;
    m.stencil_func = D3DCMP_ALWAYS;
    m.stencil_read = m.stencil_write = 255;
    m.stencil_ref = 2;
    m.stencil_pass = 3; /* replace */
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(0,0,80,240,.5f,0xffffff00,0,0,1,1)),"stencil mark");
    m.depth_test = 0;
    m.stencil_func = D3DCMP_EQUAL;
    m.stencil_pass = 1;
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(0,0,640,100,0,0xffffffff,0,0,1,1)),"mask");
    m.stencil_test = 0;
    m.alpha_test = 1;
    m.alpha_func = D3DCMP_GREATER;
    m.alpha_ref = 127;
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(0,0,640,480,0,0x100000ff,0,0,1,1)),"cutout");
    m.alpha_test = 0;
    m.blend = 1;
    m.src = D3DBLEND_SRCALPHA;
    m.dst = D3DBLEND_INVSRCALPHA;
    m.operation = 1;
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(280,0,360,480,0,0x800000ff,0,0,1,1)),"transparent");
    m.blend = 0;
    CHECK(pc_vk_set_material(&m) && SUCCEEDED(quad(600,10,630,40,0,0xffff00ff,0,0,1,1)),"HUD");
    uint8_t *p = read_surface(target,640,480);
    CHECK(p != NULL,"layer readback");
    if (p) {
        CHECK_PIXEL(p,640,40,40,0xffffff);
        CHECK_PIXEL(p,640,40,160,0xffff00);
        CHECK_PIXEL(p,640,40,320,0x0000ff);
        CHECK_PIXEL(p,640,120,240,0x00ff00);
        CHECK_PIXEL(p,640,440,240,0xff0000);
        CHECK_PIXEL(p,640,320,240,0x7f0080);
        CHECK_PIXEL(p,640,320,40,0x007f80);
        CHECK_PIXEL(p,640,615,25,0xff00ff);
        free(p);
    }
    PcVkMatchStats stats;
    if (pc_vk_match_stats(&stats)) {
        CHECK(stats.draws==8 && stats.players==1 && stats.replay==1 && stats.indexed==1 &&
              stats.screen==7 && stats.alpha_test==1 && stats.blended==1 && stats.stencil==2 &&
              !stats.invalid && !stats.missing && stats.pipeline_binds < stats.draws,
              "match draws=%llu binds=%llu invalid=%llu missing=%llu",
              (unsigned long long)stats.draws,(unsigned long long)stats.pipeline_binds,
              (unsigned long long)stats.invalid,(unsigned long long)stats.missing);
    }
}

/* The canvas as a present leaves it. */
static uint32_t canvas_pixel(const PcVkFrame *frame, unsigned x, unsigned y)
{
    PcVkPixels pixels = {0};
    if (!pc_vk_read_rgba(frame, &pixels) || !pixels.rgba) return 0x1000000u;
    const uint8_t *p = pixels.rgba + (size_t)(y * frame->height / 480) * pixels.pitch +
                       (size_t)(x * frame->width / 640) * 4;
    return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}

static float g_half[192 * 4];
static unsigned g_asked;
static int half_bank(uint32_t id, int light, const float **bank)
{
    ++g_asked;
    if (id != (light ? 9 : 7)) return 0;
    *bank = g_half;
    return 1;
}

static int changed_bank(uint32_t id, int light, const float **bank)
{
    const int moved = half_bank(id, light, bank);
    if (g_asked == 1) pc_vk_display_changed();
    return moved;
}

/* The second picture moves the draw it is asked to move and nothing else. The
 * title's surface and its own present stay as they were. */
static void second_picture(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.5, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4], resting[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510002, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;                  /* red, right */
    resting[97 * 4 + 1] = 0.5f; resting[98 * 4 + 1] = 1; resting[98 * 4 + 3] = 1;       /* green, above */
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;                                                                 /* red, in the middle */
    PcVkBetweenCost cost;
    CHECK(pc_vk_draw_between(half_bank, 0, &cost) == PC_VK_BETWEEN_REFUSED, "nothing is kept yet");
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 10; ++step) {
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
        combiner(NV2A_REG_V0, 0);
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000030u, 1.0f, 0);
        mesh.constants = moving; mesh.constant_revision = step * 2 + 1; mesh.replay_id = 7;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        mesh.constants = resting; mesh.constant_revision = step * 2 + 2; mesh.replay_id = 8;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "resting draw");
        /* Change the display during an open pass, with enough commands
         * left for the recorder to see it before it reaches the end. */
        if (step == 7) for (unsigned i = 0; i < 80; ++i) {
            mesh.constant_revision = 100 + i;
            CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "resting draw %u", i);
        }
        pc_vk_stage_display(color);
        g_asked = 0;
        /* Step 5 has no time left when it begins. */
        const PcVkBetweenResult result = pc_vk_draw_between(step == 7 ? changed_bank : half_bank, step == 5, &cost);
        const int drawn = result == PC_VK_BETWEEN_DRAWN;
        /* The first picture waits for new pipelines, and reading the canvas
         * after step 1 divides the next one: neither can be drawn again. */
        if (!(step & 1)) CHECK(result == PC_VK_BETWEEN_REFUSED, "step %u is incomplete", step);
        else if (step == 5) CHECK(result == PC_VK_BETWEEN_NO_TIME && !cost.checked && !g_asked &&
                                  cost.second_ns == PC_VK_NS_UNKNOWN, "checked or recorded with an expired turn");
        else if (step == 7) {
            CHECK(result == PC_VK_BETWEEN_REFUSED && !strcmp(pc_vk_between_refusal(), "display changed") &&
                  cost.checked && g_asked && g_asked < 82 && cost.second_ns == PC_VK_NS_UNKNOWN,
                  "display changed during draw %u of 82, result %d (%s)", g_asked, result, pc_vk_between_refusal());
            CHECK(pc_vk_present_between(&frame) == PC_VK_SKIPPED, "presented partial commands");
            printf("  display changed, stopped after %u of 82 draws\n", g_asked);
        }
        else {
            CHECK(drawn && g_asked == 2, "step %u not drawn: %s", step, pc_vk_between_refusal());
            /* Shown at step 1, given up at step 3, recovered at step 9. */
            if (step == 1 || step == 9) {
                CHECK(pc_vk_present_between(&frame) == PC_VK_OFFSCREEN, "present the second picture");
                CHECK(canvas_pixel(&frame, 320, 240) == 0xFF0000u, "moved draw");
                CHECK(canvas_pixel(&frame, 480, 240) == 0x000030u, "its old place is empty");
                CHECK(canvas_pixel(&frame, 320, 120) == 0x00FF00u, "resting draw");
            }
        }
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present the title's picture");
        if (!(step & 1)) continue;
        CHECK(canvas_pixel(&frame, 480, 240) == 0xFF0000u, "step %u: the title's draw", step);
        CHECK(canvas_pixel(&frame, 320, 240) == 0x000030u, "step %u: nothing of the second picture", step);
        CHECK(canvas_pixel(&frame, 320, 120) == 0x00FF00u, "step %u: resting draw", step);
        CHECK(pc_vk_present_between(&frame) == PC_VK_SKIPPED, "shown only before the title's own");
    }
    uint8_t *p = read_surface(color, 640, 480);
    CHECK(p != NULL, "readback");
    if (p) {
        CHECK_PIXEL(p, 640, 480, 240, 0xFF0000u);
        CHECK_PIXEL(p, 640, 320, 240, 0x000030u);
    }
    free(p);
    PcVkMatchStats stats;
    if (pc_vk_match_stats(&stats))
        CHECK(stats.intermediate && !stats.invalid && !stats.missing,"intermediate match draws");
    pc_vk_keep_draws(0);
}

static void clear_part(const D3DRECT *area, uint32_t argb)
{
    g_dev->lpVtbl->Clear(g_dev, 1, area, D3DCLEAR_TARGET, argb, 1.0f, 0);
}

/* As the title's own rectangles arrive: in its pixels, by the other entry. */
static int rectangle(float x0, float y0, float x1, float y1, uint32_t color)
{
    const PcVkScreenVertex v[4] = {{x0, y0, 0, 0, 0, color, 1, 1}, {x1, y0, 0, 1, 0, color, 1, 1},
                                   {x1, y1, 0, 1, 1, color, 1, 1}, {x0, y1, 0, 0, 1, color, 1, 1}};
    return pc_vk_draw_screen(PC_VK_QUADS, v, 4, 1.0f);
}

/* What the second picture samples. A copy of the picture shows the second
 * one, a surface drawn twice shows at each use what it held then, and one that
 * was sampled before it was drawn has lost what it held at that time. */
static void second_picture_surfaces(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.5, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510003, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u, copy = 0x80900000u, figure = 0x80A00000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;                  /* red, right */
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;                                                                 /* red, in the middle */
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 5; ++step) {
        const int early = step == 3;
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000030u, 1.0f, 0);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        for (unsigned use = 0; use < 2; ++use) {
            /* Red for the left use, green for the right one. */
            if (!early || use) {
                CHECK(select_surface(surface(figure, 0x80B00000u, 64, 64, 0x128)) == 1, "select figure");
                clear(use ? 0xFF00FF00u : 0xFFFF0000u);
                quad(0, 0, 64, 32, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
                CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select again");
            }
            CHECK(d3d8_vk_rt_bind(0, figure, 64, 64, D3DFMT_LIN_A8R8G8B8) == 1, "sample figure");
            quad(use ? 100.f : 0.f, 380, use ? 200.f : 100.f, 480, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
            g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        }
        /* The whole picture, at a quarter of its size, in its upper left. */
        CHECK(select_surface(surface(copy, 0, 320, 240, 0x128)) == 1, "select copy");
        CHECK(d3d8_vk_rt_bind(0, color, 640, 480, D3DFMT_LIN_A8R8G8B8) == 1, "sample the picture");
        CHECK(rectangle(0, 0, 320, 240, 0xFFFFFFFFu), "draw the copy");
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select last");
        CHECK(d3d8_vk_rt_bind(0, copy, 320, 240, D3DFMT_LIN_A8R8G8B8) == 1, "sample copy");
        quad(0, 0, 160, 120, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        if (!step) CHECK(result == PC_VK_BETWEEN_REFUSED, "new pipelines");
        else if (early) CHECK(result == PC_VK_BETWEEN_REFUSED && !strcmp(pc_vk_between_refusal(), "sampled before written"),
                              "sampled before it was drawn: %s", pc_vk_between_refusal());
        else CHECK(result == PC_VK_BETWEEN_DRAWN && pc_vk_between_redone() == 2, "step %u: %s, %u redone", step,
                   pc_vk_between_refusal(), pc_vk_between_redone());
        for (unsigned second = step == 2; second < 2; --second) {
            CHECK(second || pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK((second ? pc_vk_present_between(&frame) : pc_vk_present(&frame)) == PC_VK_OFFSCREEN, "present");
            if (step != 2) break;
            CHECK(canvas_pixel(&frame, second ? 320 : 480, 240) == 0xFF0000u, "%u: the draw", second);
            CHECK(canvas_pixel(&frame, second ? 480 : 320, 240) == 0x000030u, "%u: not elsewhere", second);
            CHECK(canvas_pixel(&frame, second ? 80 : 120, 60) == 0xFF0000u, "%u: the draw in the copy", second);
            CHECK(canvas_pixel(&frame, second ? 120 : 80, 60) == 0x000030u, "%u: not elsewhere in it", second);
            CHECK(canvas_pixel(&frame, 50, 460) == 0xFF0000u, "%u: the first figure", second);
            CHECK(canvas_pixel(&frame, 150, 460) == 0x00FF00u, "%u: the second figure", second);
            CHECK(canvas_pixel(&frame, 150, 400) == 0xFFFFFFu, "%u: drawn in the figure", second);
        }
        /* Reading the canvas divides the next recording. */
        if (step == 2) {
            pc_vk_keep_draws(0);
            CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "an extra present");
            pc_vk_keep_draws(1);
        }
    }
    uint8_t *p = read_surface(copy, 320, 240);
    CHECK(p != NULL, "readback");
    if (p) {
        CHECK_PIXEL(p, 320, 240, 120, 0xFF0000u);       /* the title's own copy */
        CHECK_PIXEL(p, 320, 160, 120, 0x000030u);
    }
    free(p);
    pc_vk_keep_draws(0);
}

/* A shadow map that is drawn and then sampled only once. In the second picture
 * the figure in it moves as the figure in the picture does; the title's map
 * stays as it was. */
static void second_picture_shadow(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510004, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 9, NULL};
    const uint32_t color = 0x80100000u, map = 0x80900000u;
    uint32_t seen[2][2] = {{0}};        /* title or second; at the figure's place, in the middle */
    D3D8VkTarget light;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    memset(&light, 0, sizeof light);
    light.zeta = map; light.width = light.height = 256; light.zeta_pitch = light.color_pitch = 512;
    light.format = 0x0113; light.clip_width = light.clip_height = 256;
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 3; ++step) {
        CHECK(d3d8_vk_rt_select(&light) == 1, "select the map");
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZWRITEENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "draw into the map");
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000030u, 1.0f, 0);
        CHECK(d3d8_vk_rt_bind(0, map, 256, 256, D3DFMT_LIN_D16) == 1, "sample the map");
        quad(0, 0, 256, 256, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        if (!step) CHECK(result == PC_VK_BETWEEN_REFUSED, "new pipelines");
        else CHECK(result == PC_VK_BETWEEN_DRAWN && pc_vk_between_redone() == 1, "step %u: %s, %u redone", step,
                   pc_vk_between_refusal(), pc_vk_between_redone());
        for (unsigned second = step == 2; second < 2; --second) {
            CHECK(second || pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK((second ? pc_vk_present_between(&frame) : pc_vk_present(&frame)) == PC_VK_OFFSCREEN, "present");
            if (step != 2) break;
            seen[second][0] = canvas_pixel(&frame, 192, 128);
            seen[second][1] = canvas_pixel(&frame, 128, 128);
        }
    }
    CHECK(seen[0][0] != seen[0][1], "the map shows the figure: %06x %06x", seen[0][0], seen[0][1]);
    CHECK(seen[1][0] == seen[0][1] && seen[1][1] == seen[0][0], "moved in the second picture: %06x %06x",
          seen[1][0], seen[1][1]);
    pc_vk_keep_draws(0);
}

/* The two copies that a draw samples of the surface it draws into: the depth
 * as a color, and the color. In the second picture both show the second one. */
static void second_picture_copies(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510005, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 11, NULL};
    const uint32_t color = 0x80100000u, zeta = 0x80500000u;
    uint32_t seen[2][2][2] = {{{0}}};   /* title or second; depth or color; at the figure's place, in the middle */
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    mesh.replay_id = 7;
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 3; ++step) {
        const D3D8VkTarget target = surface(color, zeta, 640, 480, 0x128);
        CHECK(select_surface(target) == 1, "select");
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                             0xFF000030u, 1.0f, 0x5A);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZWRITEENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        /* The whole depth, at a quarter of its size, in the upper left, and
         * the whole color in the lower left. */
        CHECK(d3d8_vk_rt_bind_pitched(0, zeta, 640, 480, D3DFMT_LIN_A8B8G8R8, target.zeta_pitch) == 1,
              "sample the depth");
        quad(0, 0, 160, 120, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        CHECK(d3d8_vk_rt_bind(0, color, 640, 480, D3DFMT_LIN_A8R8G8B8) == 1, "sample the color");
        quad(0, 360, 160, 480, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        if (!step) CHECK(result == PC_VK_BETWEEN_REFUSED, "new pipelines");
        else CHECK(result == PC_VK_BETWEEN_DRAWN, "step %u: %s", step, pc_vk_between_refusal());
        for (unsigned second = step == 2; second < 2; --second) {
            CHECK(second || pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK((second ? pc_vk_present_between(&frame) : pc_vk_present(&frame)) == PC_VK_OFFSCREEN, "present");
            if (step != 2) break;
            for (unsigned which = 0; which < 2; ++which) {
                seen[second][which][0] = canvas_pixel(&frame, 120, which ? 420 : 60);
                seen[second][which][1] = canvas_pixel(&frame, 80, which ? 420 : 60);
            }
        }
    }
    for (unsigned which = 0; which < 2; ++which) {
        const char *name = which ? "color" : "depth";
        CHECK(seen[0][which][0] != seen[0][which][1], "the copy of the %s shows the draw: %06x %06x", name,
              seen[0][which][0], seen[0][which][1]);
        CHECK(seen[1][which][0] == seen[0][which][1] && seen[1][which][1] == seen[0][which][0],
              "the copy of the %s in the second picture: %06x %06x", name, seen[1][which][0], seen[1][which][1]);
    }
    /* The stencil is the lowest byte of the copy of the depth. */
    for (unsigned i = 0; i < 4; ++i)
        CHECK(seen[i >> 1][0][i & 1] >> 16 == 0x5A, "stencil in the copy of the depth: %06x", seen[i >> 1][0][i & 1]);
    CHECK(seen[0][1][0] == 0xFF0000u, "the color itself: %06x", seen[0][1][0]);
    pc_vk_keep_draws(0);
}

/* A second picture is drawn into images that hold nothing. Each step of this
 * leaves something out that a draw then reads, or changes something after the
 * picture was finished. Without the depth or the stencil there is no second
 * one. Without all of the color, what no draw reaches is as in the title's. */
static void second_picture_unwritten(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    enum { WHOLE, PART, ONLY_DEPTH, NO_STENCIL, RECTANGLE, SHORT_RECTANGLE, SHARED_DEPTH, CLEARED_LATER, DRAWN_LATER,
           STEPS };
    static const struct { const char *name, *refusal; } expected[STEPS] = {
        {"everything cleared", NULL}, {"a part of the color cleared", NULL},
        {"only the depth cleared", NULL}, {"stencil kept from before", "stencil not cleared"},
        {"a rectangle over everything", NULL}, {"a rectangle over almost everything", NULL},
        {"depth of another surface", NULL}, {"cleared after it was finished", "changed after it was finished"},
        {"drawn into after it was finished", "changed after it was finished"}};
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510006, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u, zeta = 0x80500000u, other = 0x80900000u;
    const D3DRECT part = {0, 0, 640, 479};
    uint32_t edge[2] = {0};             /* the last row, that a part and a short rectangle leave out */
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;
    pc_vk_keep_draws(1);
    /* Twice: the first time has new pipelines. */
    for (unsigned i = 0; i < 2 * STEPS; ++i) {
        const unsigned step = i % STEPS;
        const DWORD flags = step == PART || step == ONLY_DEPTH || step == RECTANGLE || step == SHORT_RECTANGLE ?
            D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL : step == NO_STENCIL ? D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER :
            D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
        CHECK(select_surface(surface(color, zeta, 640, 480, 0x128)) == 1, "select");
        combiner(NV2A_REG_V0, 0);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 0);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_CULLMODE, D3DCULL_NONE);
        if (step == PART) clear_part(&part, 0xFF000030u);
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, flags, 0xFF000030u, 1.0f, 0x5A);
        if (step == RECTANGLE || step == SHORT_RECTANGLE)
            CHECK(rectangle(0, 0, 640, step == RECTANGLE ? 480 : 479, 0xFF000030u), "rectangle");
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_STENCILENABLE, step == NO_STENCIL);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_STENCILFUNC, D3DCMP_EQUAL);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_STENCILREF, 0x5A);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_STENCILMASK, 0xFF);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZWRITEENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        mesh.constant_revision = i + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_STENCILENABLE, 0);
        if (step == SHARED_DEPTH) {
            CHECK(select_surface(surface(other, zeta, 640, 480, 0x128)) == 1, "select another color");
            clear(0xFF000000u);
            quad(0, 0, 64, 64, 0.5f, 0xFFFFFFFFu, 0, 0, 1, 1);
            CHECK(select_surface(surface(color, zeta, 640, 480, 0x128)) == 1, "select again");
        }
        pc_vk_stage_display(color);
        if (step == CLEARED_LATER) clear(0xFF00FF00u);
        if (step == DRAWN_LATER) quad(0, 0, 64, 64, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        const char *refusal = pc_vk_between_refusal();
        if (i >= STEPS) {
            if (expected[step].refusal)
                CHECK(result == PC_VK_BETWEEN_REFUSED && !strcmp(refusal, expected[step].refusal), "%s: %s",
                      expected[step].name, result == PC_VK_BETWEEN_DRAWN ? "drawn" : refusal);
            else CHECK(result == PC_VK_BETWEEN_DRAWN, "%s: %s", expected[step].name, refusal);
        }
        if (result == PC_VK_BETWEEN_DRAWN) {
            CHECK(pc_vk_present_between(&frame) == PC_VK_OFFSCREEN, "present the second one");
            CHECK(canvas_pixel(&frame, 320, 240) == 0xFF0000u, "%s: moved", expected[step].name);
            CHECK(canvas_pixel(&frame, 600, 20) == 0x000030u, "%s: background", expected[step].name);
            edge[0] = canvas_pixel(&frame, 200, 479);
        }
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present the title's picture");
        edge[1] = canvas_pixel(&frame, 200, 479);
        if (result == PC_VK_BETWEEN_DRAWN)
            CHECK(edge[0] == edge[1], "%s: the last row is %06x, not %06x", expected[step].name, edge[0], edge[1]);
        CHECK(canvas_pixel(&frame, 480, 240) == 0xFF0000u, "%s: the title's draw", expected[step].name);
        CHECK(canvas_pixel(&frame, 320, 240) == 0x000030u, "%s: nothing of the second one", expected[step].name);
        /* Reading the canvas divided the next recording. */
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "an extra present");
    }
    pc_vk_keep_draws(0);
}

/* A secondary surface that is never cleared. Written once and then sampled, its
 * finished content is what the title sampled, also where nothing was drawn. If
 * its other half follows after that, it is not. */
static void second_picture_parts(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA551000A, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u, other = 0x80900000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;
    CHECK(select_surface(surface(other, 0, 64, 64, 0x128)) == 1, "select the other one");
    clear(0xFF0000FFu);                                                                 /* long before */
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 4; ++step) {
        const int parts = step & 1;
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
        combiner(NV2A_REG_V0, 0);
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000030u, 1.0f, 0);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        /* It shows the picture so far in its left half, so it is drawn again. */
        g_dev->lpVtbl->SetTextureStageState(g_dev, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        for (unsigned use = 0; use <= (unsigned)parts; ++use) {
            CHECK(select_surface(surface(other, 0, 64, 64, 0x128)) == 1, "select the other one");
            CHECK(d3d8_vk_rt_bind(0, color, 640, 480, D3DFMT_LIN_A8R8G8B8) == 1, "sample the picture");
            CHECK(rectangle(use ? 32.f : 0.f, 0, use ? 64.f : 32.f, 64, 0xFFFFFFFFu), "draw one half");
            g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
            CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select again");
            CHECK(d3d8_vk_rt_bind(0, other, 64, 64, D3DFMT_LIN_A8R8G8B8) == 1, "sample the other one");
            quad(use ? 64.f : 0.f, 0, use ? 128.f : 64.f, 64, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
            g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        }
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        if (step > 1) {
            if (parts) CHECK(result == PC_VK_BETWEEN_REFUSED && !strcmp(pc_vk_between_refusal(), "written in parts"),
                             "two halves: %s", result == PC_VK_BETWEEN_DRAWN ? "drawn" : pc_vk_between_refusal());
            else {
                CHECK(result == PC_VK_BETWEEN_DRAWN, "one half: %s", pc_vk_between_refusal());
                CHECK(pc_vk_present_between(&frame) == PC_VK_OFFSCREEN, "present the second one");
                CHECK(canvas_pixel(&frame, 320, 240) == 0xFF0000u, "the draw");
                CHECK(canvas_pixel(&frame, 48, 32) == canvas_pixel(&frame, 56, 8), "the half without a draw");
                CHECK((canvas_pixel(&frame, 48, 32) & 0xFFu) > 0xC0u, "is what it was: %06x", canvas_pixel(&frame, 48, 32));
            }
        }
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "an extra present");
        if (parts) {                    /* as at first */
            CHECK(select_surface(surface(other, 0, 64, 64, 0x128)) == 1, "select the other one");
            clear(0xFF0000FFu);
            CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "an extra present");
        }
    }
    pc_vk_keep_draws(0);
}

/* The title goes on with its surface where it was, without selecting it again,
 * after a second picture that was drawn and after one that had no time. The
 * layers check the layouts, the pixels that nothing was lost. */
static void second_picture_keeps_state(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510007, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u, still = 0x80900000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    memcpy(g_half, moving, sizeof g_half);
    g_half[97 * 4] = 0;
    /* A surface that the picture only samples, and draws into afterwards. */
    CHECK(select_surface(surface(still, 0, 64, 64, 0x128)) == 1, "select the still one");
    clear(0xFF00FF00u);
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 6; ++step) {
        const int late = step > 1 && step & 1;
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
        combiner(NV2A_REG_V0, 0);
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000030u, 1.0f, 0);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        CHECK(d3d8_vk_rt_bind(0, still, 64, 64, D3DFMT_LIN_A8R8G8B8) == 1, "sample the still one");
        quad(0, 0, 64, 64, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, late, &cost);
        if (step) CHECK(result == (late ? PC_VK_BETWEEN_NO_TIME : PC_VK_BETWEEN_DRAWN), "step %u: %s", step,
                        pc_vk_between_refusal());
        /* Of the next picture already, in the surface that is still active. */
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 0);
        quad(0, 100, 64, 164, 0, 0xFFFF00FFu, 0, 0, 1, 1);
        const D3DRECT area = {0, 200, 64, 264};
        clear_part(&area, 0xFF123456u);
        CHECK(select_surface(surface(still, 0, 64, 64, 0x128)) == 1, "draw into the still one");
        quad(0, 0, 32, 64, 0, step & 2 ? 0xFF00FF00u : 0xFF00FE00u, 0, 0, 1, 1);
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present the title's picture");
        uint8_t *p = read_surface(color, 640, 480);
        CHECK(p != NULL, "readback");
        if (p) {
            CHECK_PIXEL(p, 640, 480, 240, 0xFF0000u);
            CHECK_PIXEL(p, 640, 320, 240, 0x000030u);
            CHECK_PIXEL(p, 640, 32, 132, 0xFF00FFu);
            CHECK_PIXEL(p, 640, 32, 232, 0x123456u);
        }
        free(p);
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "an extra present");
    }
    CHECK(!pc_vk_between_delayed(), "%u waits for it", pc_vk_between_delayed());
    pc_vk_keep_draws(0);
}

/* The surfaces of a second picture take what the title's leave. The title gets
 * it back when it asks, also while no draws are kept. Later they are asked for
 * again from time to time, and nothing of an attempt without room stays. */
static void second_picture_gives_way(void)
{
    static const char vs[] =
        VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 pos : ATTR0) {\n"
        "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
        "    return o;\n}";
    static const float square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
    static const uint16_t indices[] = {0,1,2,0,2,3};
    static float moving[192 * 4];
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510008, 1, vs, moving, 1, 1, {1,1}, square, 4, indices, 6, 7, NULL};
    const uint32_t color = 0x80100000u;
    unsigned drawn = 0, waiting = 0, no_room = 0;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    /* A color and a depth of 1280x720 take between 7 and 8 MiB. */
    set_env("RECOMP_RT_BUDGET_MB", "20");
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    moving[97 * 4] = 0.5f; moving[98 * 4] = 1; moving[98 * 4 + 3] = 1;
    memcpy(g_half, moving, sizeof g_half);
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 300; ++step) {
        if (step == 10) {
            /* One more of the title's: there is room only without the others. */
            pc_vk_keep_draws(0);
            CHECK(select_surface(surface(0x81000000u, 0x81800000u, 1280, 720, 0x128)) == 1, "a target of the title's");
            clear(0xFF00FF00u);
            pc_vk_keep_draws(1);
        }
        CHECK(select_surface(surface(color, 0x80500000u, 1280, 720, 0x128)) == 1, "select");
        combiner(NV2A_REG_V0, 0);
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000030u, 1.0f, 0);
        mesh.constant_revision = step + 1;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
        pc_vk_stage_display(color);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        const char *why = pc_vk_between_refusal();
        if (result == PC_VK_BETWEEN_DRAWN) {
            ++drawn;
            CHECK(step < 10, "step %u is drawn beside a full budget", step);
        } else if (!strcmp(why, "graphics memory needed elsewhere")) ++waiting;
        else if (!strcmp(why, "no room for its surfaces")) ++no_room;
        else CHECK(!step || step == 10, "step %u: %s", step, why);
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present");
    }
    CHECK(drawn == 9 && waiting > 200 && no_room == 2, "%u drawn, %u waiting, %u without room", drawn, waiting, no_room);
    uint8_t *p = read_surface(0x81000000u, 1280, 720);
    CHECK(p != NULL, "the title's target is there");
    if (p) CHECK_PIXEL(p, 1280, 640, 360, 0x00FF00u);
    free(p);
    p = read_surface(color, 1280, 720);
    CHECK(p != NULL, "and the displayed one");
    if (p) CHECK_PIXEL(p, 1280, 960, 360, 0xFF0000u);
    free(p);
    pc_vk_keep_draws(0);
}

static const char g_moved_vs[] =
    VS_OUT_DECL
    "cbuffer C : register(b1) { float4 c[192]; };\n"
    "VS_OUT main(float4 pos : ATTR0) {\n"
    "    VS_OUT o = (VS_OUT)0; o.pos = float4(pos.xy + c[97].xy, 0.25, 1); o.diffuse = c[98];\n"
    "    return o;\n}";
static float g_moved[192 * 4];
static const float g_square[] = {-0.1f,-0.1f,0,1, 0.1f,-0.1f,0,1, 0.1f,0.1f,0,1, -0.1f,0.1f,0,1};
static const uint16_t g_corners[] = {0,1,2,0,2,3};

static uint32_t small_color(unsigned view, unsigned i) { return view ? 0xFF00FFu : i & 1 ? 0x00FF00u : 0xFF0000u; }

/* A picture with one red square on the right, that the second one has in the
 * middle. In each of two views `surface_count` surfaces of 64x64 are drawn
 * before, one after the other, and each is sampled at once. The first
 * g_own_depths have a depth of their own, the others one for all. In the second
 * view they have other colors. */
static unsigned g_own_depths;
static void moved_step(uint32_t color, unsigned revision, unsigned surface_count)
{
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA551000B, 1, g_moved_vs, g_moved, 1, 1, {1,1}, g_square, 4, g_corners, 6, 7,
                     NULL};
    g_moved[97 * 4] = 0.5f; g_moved[98 * 4] = 1; g_moved[98 * 4 + 3] = 1;
    memcpy(g_half, g_moved, sizeof g_half);
    g_half[97 * 4] = 0;
    CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select");
    g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000030u, 1.0f, 0);
    mesh.constant_revision = revision;
    for (unsigned n = 0; n < 2 * surface_count; ++n) {
        const unsigned i = n % surface_count, view = n / surface_count;
        const uint32_t at = 0x80900000u + i * 0x10000u;
        CHECK(select_surface(surface(at, 0x81900000u + (i < g_own_depths ? i + 1 : 0) * 0x10000u, 64, 64, 0x128)) == 1, "select a small one");
        g_dev->lpVtbl->Clear(g_dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000000u, 1.0f, 0);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZWRITEENABLE, 1);
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        quad(0, 0, 64, 32, 0.5f, 0xFF000000u | small_color(view, i), 0, 0, 1, 1);
        quad(0, 0, 64, 64, 0.75f, 0xFFFFFFFFu, 0, 0, 1, 1);     /* behind it: only the lower half shows */
        g_dev->lpVtbl->SetRenderState(g_dev, D3DRS_ZENABLE, 0);
        CHECK(select_surface(surface(color, 0x80500000u, 640, 480, 0x128)) == 1, "select the picture again");
        CHECK(d3d8_vk_rt_bind(0, at, 64, 64, D3DFMT_LIN_A8R8G8B8) == 1, "sample it");
        quad(i * 8.f, view ? 440.f : 0.f, i * 8.f + 8, view ? 480.f : 40.f, 0, 0xFFFFFFFFu, 0, 0, 1, 1);
        g_dev->lpVtbl->SetTexture(g_dev, 0, NULL);
    }
    CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "moving draw");
    pc_vk_stage_display(color);
}

/* Every spectator of a replay has a small surface of its own, and one depth
 * serves them all. Each view draws them again. */
static void second_picture_small_ones(void)
{
    enum { SMALL = 60 };
    const uint32_t color = 0x80100000u;
    PcVkFrame frame, previous = {0};
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 4; ++step) {
        moved_step(color, step + 1, SMALL);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        if (step) CHECK(result == PC_VK_BETWEEN_DRAWN && pc_vk_between_redone() == SMALL, "step %u: %s, %u redone", step,
                        pc_vk_between_refusal(), pc_vk_between_redone());
        for (unsigned second = step == 3; second < 2; --second) {
            CHECK(second || pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK((second ? pc_vk_present_between(&frame) : pc_vk_present(&frame)) == PC_VK_OFFSCREEN, "present");
            if (step != 3) { previous = frame; break; }
            PcVkPixels stale = {0};
            CHECK(previous.serial && previous.serial != frame.serial && !pc_vk_read_rgba(&previous, &stale) &&
                  !stale.rgba, "old receipt after %s", second ? "intermediate" : "original");
            previous = frame;
            CHECK(canvas_pixel(&frame, second ? 320 : 480, 240) == 0xFF0000u, "%u: the draw", second);
            for (unsigned i = 0; i < 2 * SMALL; ++i) {
                const unsigned x = i % SMALL * 8 + 4, y = i / SMALL * 440, near_color = small_color(i / SMALL, i % SMALL);
                CHECK(canvas_pixel(&frame, x, y + 10) == near_color, "%u: %u, near", second, i);
                CHECK(canvas_pixel(&frame, x, y + 30) == 0xFFFFFFu, "%u: %u, behind", second, i);
            }
        }
    }
    pc_vk_keep_draws(0);
}

/* A long picture goes to the GPU in parts, and its rest before the second one is
 * prepared. Both pictures are the same as in one piece. */
static void second_picture_in_parts(void)
{
    enum { SMALL = 78 };
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    pc_vk_keep_draws(1);
    pc_vk_between_parts(1);
    for (unsigned step = 0; step < 12; ++step) {
        const int look = step == 5 || step == 11;
        moved_step(color, step + 1, SMALL);
        pc_vk_between_submit();
        CHECK(pc_vk_between_prepare(1) == 0, "nothing to make without time");
        const uint64_t left = step % 3 == 2 ? pc_vk_between_title(0) : 1;
        CHECK(left > 0 && left < 1000000000u, "its end");
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        /* Reading the canvas divides the next one. */
        if (step && step != 6) CHECK(result == PC_VK_BETWEEN_DRAWN && pc_vk_between_redone() == SMALL, "step %u: %s", step,
                                     pc_vk_between_refusal());
        if (result == PC_VK_BETWEEN_DRAWN)
            CHECK(cost.title_ns && cost.title_ns < 1000000000u && cost.left_ns < 1000000000u, "their times");
        for (unsigned second = look; second < 2; --second) {
            CHECK(second || pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK((second ? pc_vk_present_between(&frame) : pc_vk_present(&frame)) == PC_VK_OFFSCREEN, "present");
            if (!look) break;
            CHECK(canvas_pixel(&frame, second ? 320 : 480, 240) == 0xFF0000u, "%u: the draw", second);
            CHECK(canvas_pixel(&frame, second ? 480 : 320, 240) == 0x000030u, "%u: not elsewhere", second);
            for (unsigned i = 0; i < 2 * SMALL; ++i) {
                const unsigned x = i % SMALL * 8 + 4, y = i / SMALL * 440, near_color = small_color(i / SMALL, i % SMALL);
                CHECK(canvas_pixel(&frame, x, y + 10) == near_color, "%u: %u, near", second, i);
                CHECK(canvas_pixel(&frame, x, y + 30) == 0xFFFFFFu, "%u: %u, behind", second, i);
            }
        }
        if (step == 8) pc_vk_between_parts(0);
    }
    CHECK(!pc_vk_between_delayed(), "%u waits for it", pc_vk_between_delayed());
    pc_vk_keep_draws(0);
    /* A staged live original can use the same command buffers, without
     * another presentation, acquisition or retirement. Rejecting a split
     * must leave the recording open and the staged canvas intact. */
    PcVkFrameEvent events[32];
    pc_vk_frame_events(events, 32, NULL);
    const uint64_t display = pc_vk_display_generation();
    for (unsigned i = 0; i < 2; ++i) {
        moved_step(color, 13 + i, 40);
        pc_vk_finish_draws();
        CHECK(!pc_vk_live_part(color, 1, display), "expired");
        CHECK(!pc_vk_live_part(color, UINT64_MAX, display + 1), "another display");
        CHECK(!pc_vk_live_part(color + 4, UINT64_MAX, display), "another color");
        if (i) quad(0, 0, 640, 480, 0, 0xFF00FF00u, 0, 0, 1, 1);
        CHECK(pc_vk_live_part(color, UINT64_MAX, display) == !i, "%u: staged original", i);
        CHECK(!pc_vk_live_part(color, UINT64_MAX, display), "no further part");
        CHECK(pc_vk_select_display(color) == 1, "same canvas");
        pc_vk_identify_present(13 + i);
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "original");
        CHECK(canvas_pixel(&frame, 480, 240) == 0xFF0000u && canvas_pixel(&frame, 320, 240) == 0x000030u,
              "%u: position and background", i);
        CHECK(canvas_pixel(&frame, 4, 10) == small_color(0, 0) && canvas_pixel(&frame, 4, 30) == 0xFFFFFFu,
              "%u: depth", i);
    }
    unsigned queued[2] = {0}, retired[2] = {0};
    const unsigned n = pc_vk_frame_events(events, 32, NULL);
    for (unsigned i = 0; i < n; ++i) {
        const PcVkFrameEvent *e = &events[i];
        if (e->present_id < 13 || e->present_id > 14) continue;
        queued[e->present_id - 13] += e->kind == PC_VK_EVENT_QUEUED;
        retired[e->present_id - 13] += e->kind == PC_VK_EVENT_RETIRED;
    }
    for (unsigned i = 0; i < 2; ++i)
        CHECK(queued[i] == 1 && retired[i] == 1, "%u: %u queued, %u retired", i, queued[i], retired[i]);
}

static uint64_t now_ns(void)
{
    LARGE_INTEGER at, hz;
    QueryPerformanceCounter(&at);
    QueryPerformanceFrequency(&hz);
    return (uint64_t)at.QuadPart / (uint64_t)hz.QuadPart * 1000000000u +
           (uint64_t)at.QuadPart % (uint64_t)hz.QuadPart * 1000000000u / (uint64_t)hz.QuadPart;
}

/* As many surfaces as fit the list of them, and more. The last places are
 * taken by one that is in it already, and by others that have no place. */
static void second_picture_too_many(void)
{
    static const struct { unsigned count, own; int fits; } steps[] = {
        /* 159 and 160, with the picture's color, its depth and the canvas. */
        { 78, 78, 1 }, { 79, 77, 1 },
        { 79, 78, 0 }, { 79, 79, 0 }, { 80, 78, 0 }, { 96, 96, 0 }, { 79, 77, 1 } };
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    unsigned revision = 0;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    pc_vk_keep_draws(1);
    for (unsigned i = 0; i < sizeof steps / sizeof *steps; ++i)
        for (unsigned again = 0; again < 4; ++again) {
            g_own_depths = steps[i].own;
            moved_step(color, ++revision, steps[i].count);
            pc_vk_between_submit();
            const int made = pc_vk_between_prepare(now_ns() + 1000000000u);
            const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
            if (steps[i].fits) CHECK(again < 2 || result == PC_VK_BETWEEN_DRAWN, "%u with %u depths: %s", steps[i].count,
                                     steps[i].own, pc_vk_between_refusal());
            else {
                CHECK(!made && result == PC_VK_BETWEEN_REFUSED, "%u with %u depths are drawn", steps[i].count, steps[i].own);
                CHECK(again < 2 || !strcmp(pc_vk_between_refusal(), "too many surfaces"), "%u with %u depths: %s",
                      steps[i].count, steps[i].own, pc_vk_between_refusal());
            }
            CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
            CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present");
        }
    CHECK(canvas_pixel(&frame, 480, 240) == 0xFF0000u, "the title's draw");
    g_own_depths = 0;
    pc_vk_keep_draws(0);
}

/* Never more than seven milliseconds left, as in close-ups on a slower card.
 * That is too little to make surfaces in it, so they are made ahead, in the
 * wait after a picture that had none, also in several parts. */
static void second_picture_made_ahead(void)
{
    enum { SMALL = 40, LEFT = 7000000 };
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    unsigned made = 0, parts = 0, drawn = 0, changed = 0, reused = 0;
    int complete = 0;
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    pc_vk_between_log(1);
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 90; ++step) {
        const int ahead = step > 5;
        moved_step(color, step + 1, SMALL);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, now_ns() + LEFT, &cost);
        const int without = !strcmp(pc_vk_between_refusal(), "no time for new surfaces");
        if (result == PC_VK_BETWEEN_DRAWN) {
            CHECK(cost.record_ns != PC_VK_NS_UNKNOWN && cost.second_ns != PC_VK_NS_UNKNOWN && !cost.shortfall_ns,
                  "step %u: no command or completion time", step);
            ++drawn;
        }
        else if (step > 1 && !made) CHECK(without, "step %u: %s", step, pc_vk_between_refusal());
        else if (complete) CHECK(!without, "step %u: again without", step);     /* a slow machine has no time to draw */
        CHECK(ahead || result != PC_VK_BETWEEN_DRAWN, "step %u: drawn without surfaces", step);
        CHECK(pc_vk_between_prepare(now_ns()) == 0, "made with no time");
        if (!ahead && without && !changed) {
            CHECK(cost.checked && cost.surfaces, "missing request without a complete check");
            pc_vk_display_changed();
            CHECK(pc_vk_between_prepare(now_ns() + 100000000u) == 0, "made surfaces for a previous display");
            ++changed;
        }
        if (ahead && result != PC_VK_BETWEEN_DRAWN) {
            const uint64_t before = now_ns() + PC_VK_PREPARE_NS;        /* as the executor asks for it */
            const int n = pc_vk_between_prepare(before);
            const uint64_t end = now_ns();
            CHECK(n >= 0 && end < before + 1000000u, "step %u: %d made in %llu us (%s)", step, n,
                  (unsigned long long)(end - (before - PC_VK_PREPARE_NS)) / 1000, pc_vk_between_detail());
            if (n > 0 && cost.surfaces) {
                CHECK(strstr(pc_vk_between_detail(), "matched requirements"), "rescanned the submitted list");
                ++reused;
            }
            if (n > 0) made += (unsigned)n, ++parts;
            else complete = made != 0;
        }
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present");
        if (step == 89) {
            CHECK(canvas_pixel(&frame, 480, 240) == 0xFF0000u, "the title's draw");
            CHECK(canvas_pixel(&frame, 4, 470) == 0xFFFFFFu, "and its small ones");
        }
    }
    printf("  %u surfaces in %u parts, %u drawn, %u matched requests, %u display change\n",
           made, parts, drawn, reused, changed);
    CHECK(changed && reused, "no display or reuse coverage");
    CHECK(made >= SMALL + 2 && (drawn > 40 || complete), "%u made in %u parts, %u drawn", made, parts, drawn);
    pc_vk_between_log(0);
    pc_vk_keep_draws(0);
}

/* Without room for all of them none is kept, and there is a rest. */
static void second_picture_no_room_ahead(void)
{
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    unsigned refused = 0, more = 0;
    set_env("RECOMP_RT_BUDGET_MB", "16");
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return; }
    CHECK(select_surface(surface(0x82000000u, 0x82800000u, 1280, 720, 0x128)) == 1, "a target of the title's");
    clear(0xFF00FF00u);
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 150; ++step) {
        moved_step(color, step + 1, 40);
        pc_vk_between_submit();
        const int n = pc_vk_between_prepare(now_ns() + 100000000u);
        if (n < 0) ++refused;
        more += n > 0;
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_OFFSCREEN, "present");
    }
    CHECK(refused >= 1 && refused <= 2 && !more, "%u refused, %u made", refused, more);
    uint8_t *p = read_surface(0x82000000u, 1280, 720);
    CHECK(p != NULL, "the title's target is there");
    if (p) CHECK_PIXEL(p, 1280, 640, 360, 0x00FF00u);
    free(p);
    pc_vk_keep_draws(0);
}

/* A window without a screen. */
static int bare_surface(void *instance, void *out, void *user)
{
    const VkHeadlessSurfaceCreateInfoEXT info = { .sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT };
    PFN_vkCreateHeadlessSurfaceEXT make = (PFN_vkCreateHeadlessSurfaceEXT)
        vkGetInstanceProcAddr((VkInstance)instance, "vkCreateHeadlessSurfaceEXT");
    (void)user;
    return make && make((VkInstance)instance, &info, NULL, (VkSurfaceKHR *)out) == VK_SUCCESS;
}
static int g_bare_width = 640, g_bare_height = 480;
static void bare_size(int *w, int *h, void *user) { (void)user; *w = g_bare_width; *h = g_bare_height; }

/* 1 if there is such a window here, with images enough and that shows the
 * newest one. */
static int bare_window(uint32_t color)
{
    static const char *const names[] = { "VK_KHR_surface", "VK_EXT_headless_surface" };
    static D3D8VkHost host = { .instance_extensions = names, .instance_extension_count = 2,
                               .create_surface = bare_surface, .drawable_size = bare_size };
    VkExtensionProperties known[64];
    uint32_t n = 64, found = 0;
    PcVkFrame frame;
    vkEnumerateInstanceExtensionProperties(NULL, &n, known);
    for (uint32_t i = 0; i < n; ++i) found += !strcmp(known[i].extensionName, names[1]);
    if (!found) { printf("  no windows without a screen here: skipped\n"); return 0; }
    d3d8_vk_set_host(&host);
    pc_vk_between_pairs(1);
    if (!device(1, 1)) { CHECK(0, "no Vulkan device"); return 0; }
    pc_vk_keep_draws(1);
    for (unsigned step = 0; step < 3; ++step) {
        moved_step(color, step + 1, 0);
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        pc_vk_identify_present(step + 1);
        pc_vk_present(&frame);
    }
    if (pc_vk_can_keep()) return 1;
    printf("  the window cannot keep a picture (%s): skipped\n", pc_vk_between_off() ? pc_vk_between_off() : "images");
    return 0;
}

typedef struct { uint64_t present, source; int32_t result; uint32_t picture, later; } Told;
static Told g_expected[256];
static unsigned g_expected_n;
static void expect_told(uint64_t present, uint64_t source, PcVkResult result, uint32_t picture, uint32_t later)
{
    g_expected[g_expected_n++] = (Told){ present, source, result, picture, later };
}

/* The second picture in the title's turn, and the title's one refresh later, or
 * left out. Each is told of once, in this order and with what became of it. */
static void second_picture_first(void)
{
    static PcVkFrameEvent events[512];
    enum { STEPS = 49 };
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    PcVkKept out;
    uint64_t kept_id = 0, handed[STEPS + 8] = {0};
    unsigned no_image = 0, before = 0;
    int begun = 0;
    if (!bare_window(color)) return;
    pc_vk_frame_events(events, 512, NULL);
    for (uint64_t id = 4; id < 4 + STEPS; ++id) {
        const unsigned kind = id % 8;
        if (!begun) moved_step(color, (unsigned)id, 0);
        begun = 0;
        if (kind == 6 && id > 20) {
            /* The window has another size: the chain goes, with what it kept. */
            g_bare_width = g_bare_width == 640 ? 320 : 640;
            g_bare_height = g_bare_width * 3 / 4;
        }
        int second = 0;
        if (kind != 4) {
            if (kind == 0 && kept_id) while (now_ns() < pc_vk_later_due()) { }
            const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
            second = result == PC_VK_BETWEEN_DRAWN;
            if (kind == 0 && kept_id) {                 /* the one before was due in this */
                CHECK(!pc_vk_later_due() && pc_vk_kept_outcome(&out) && out.present_id == kept_id &&
                      out.result == PC_VK_QUEUED, "step %u: the one before", (unsigned)id);
                expect_told(kept_id, kept_id, PC_VK_QUEUED, PC_VK_PICTURE_TITLE, 1);
                kept_id = 0;
            }
            CHECK(second || (kind >= 6 && id > 20), "step %u: %s", (unsigned)id, pc_vk_between_refusal());
        }
        /* Or it is given to the window before the title's picture is let go. */
        if (second && id % 3 == 1) {
            pc_vk_identify_between(id - 1);
            if (pc_vk_present_between(&frame) == PC_VK_QUEUED) {
                expect_told(0, id - 1, PC_VK_QUEUED, PC_VK_PICTURE_BETWEEN, 0);
                ++before;
            } else {
                CHECK(!strcmp(pc_vk_between_refusal(), "no image of the window free") || !strcmp(pc_vk_between_refusal(), "window size"),
                      "step %u: %s", (unsigned)id, pc_vk_between_refusal());
                pc_vk_between_forget();
            }
            second = 0;
        }
        const uint64_t due = now_ns() + (kind == 7 ? 1000000u : 6000000u);
        pc_vk_between_keep(kind == 5 ? 0 : due);
        pc_vk_identify_present(id);
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        const PcVkResult presented = pc_vk_present(&frame);
        if (kept_id) {                                  /* it made way for this one */
            CHECK(pc_vk_kept_outcome(&out) && out.present_id == kept_id && out.result == PC_VK_SKIPPED &&
                  out.queued_ns == PC_VK_NS_UNKNOWN, "step %u: the one before", (unsigned)id);
            expect_told(kept_id, kept_id, PC_VK_SKIPPED, PC_VK_PICTURE_TITLE, 1);
            kept_id = 0;
        }
        CHECK(!pc_vk_kept_outcome(&out), "told twice");
        if (kind == 5 || presented != PC_VK_KEPT) {
            CHECK(kind == 5 || (kind == 6 && id > 20), "step %u: result %d, %s", (unsigned)id, presented,
                  pc_vk_between_refusal());
            CHECK(!pc_vk_later_due() && !pc_vk_between_took() && pc_vk_title_queued_ns() <= now_ns(), "shown as ever");
            expect_told(id, id, presented, PC_VK_PICTURE_TITLE, 0);
            continue;
        }
        CHECK(pc_vk_later_due() == due && pc_vk_title_queued_ns() == PC_VK_NS_UNKNOWN, "it is not shown yet");
        /* With one image left over from the step before, the window can be out of
         * them for a moment. Then there is only the title's. */
        if (kind == 3 && second && !pc_vk_between_took() && !strcmp(pc_vk_between_refusal(), "no image of the window free")) {
            second = 0;
            ++no_image;
        }
        CHECK(pc_vk_between_took() == second, "step %u: %s", (unsigned)id, pc_vk_between_refusal());
        if (second) expect_told(0, id - 1, PC_VK_QUEUED, PC_VK_PICTURE_BETWEEN, 0);
        kept_id = id;
        switch (kind) {
        case 0: case 4: case 6:                         /* in its time, once */
            while (now_ns() < due) { }
            break;
        case 1:                                         /* with the next one half recorded, and late */
            moved_step(color, (unsigned)id + 1, 0);
            begun = 1;
            while (now_ns() < due + 16000000u) { }
            break;
        case 2:                                         /* the next one has its turn */
            pc_vk_drop_later();
            CHECK(!pc_vk_later_due() && !pc_vk_show_later(), "left out");
            CHECK(pc_vk_kept_outcome(&out) && out.result == PC_VK_SKIPPED && out.present_id == id, "and told");
            expect_told(id, id, PC_VK_SKIPPED, PC_VK_PICTURE_TITLE, 1);
            kept_id = 0;
            continue;
        case 3: continue;                               /* the next present does it */
        case 7: continue;                               /* the next picture in between does */
        }
        CHECK(pc_vk_show_later() == 1 && !pc_vk_later_due() && !pc_vk_show_later(), "shown, and only once");
        CHECK(pc_vk_kept_outcome(&out) && out.present_id == id && out.due_ns == due && out.result == PC_VK_QUEUED,
              "step %u: what became of it", (unsigned)id);
        CHECK(out.queued_ns >= due + (kind == 1 ? 16000000u : 0) && out.queued_ns <= now_ns() &&
              out.queued_ns == pc_vk_title_queued_ns(), "when");
        handed[id - 4] = out.queued_ns;
        expect_told(id, id, PC_VK_QUEUED, PC_VK_PICTURE_TITLE, 1);
        kept_id = 0;
    }
    if (kept_id) {
        CHECK(pc_vk_show_later() == 1, "the last one");
        expect_told(kept_id, kept_id, PC_VK_QUEUED, PC_VK_PICTURE_TITLE, 1);
    }
    const uint32_t n = pc_vk_frame_events(events, 512, NULL);
    unsigned at = 0, retired[STEPS + 8] = {0};
    for (uint32_t i = 0; i < n; ++i) {
        const PcVkFrameEvent *e = &events[i];
        if (e->kind == PC_VK_EVENT_RETIRED && e->present_id >= 4 && e->present_id < 4 + STEPS) ++retired[e->present_id - 4];
        if (e->kind != PC_VK_EVENT_QUEUED) continue;
        const Told *x = &g_expected[at];
        CHECK(at < g_expected_n && e->present_id == x->present && e->source_id == x->source && e->result == x->result &&
              e->picture == x->picture && e->later == x->later, "told %u: %llu of %llu, result %d, kind %u, later %u", at,
              (unsigned long long)e->present_id, (unsigned long long)e->source_id, e->result, e->picture, e->later);
        if (e->later && e->result == PC_VK_QUEUED && handed[e->present_id - 4])
            CHECK(e->time_ns == handed[e->present_id - 4], "its time");
        if (e->present_id) CHECK(!retired[e->present_id - 4], "retired before it was told");
        ++at;
    }
    CHECK(at == g_expected_n, "%u of %u told", at, g_expected_n);
    CHECK(no_image <= 2, "%u times no image", no_image);
    CHECK(before > STEPS / 5, "%u before", before);
    for (unsigned i = 0; i < STEPS - 2; ++i) CHECK(retired[i] == 1, "%u retired %u times", i + 4, retired[i]);
    printf("  %u told\n", at);
    pc_vk_keep_draws(0);
}

/* The mode ends with a picture kept. What the window leaves behind is what it
 * was given last, and never the one that it did not get. */
static void kept_picture_at_the_end(int width, int shown, int reduced)
{
    const uint32_t color = 0x80100000u;
    PcVkFrame frame;
    PcVkBetweenCost cost;
    uint32_t w = 0, h = 0;
    g_bare_width = width;
    g_bare_height = width * 3 / 4;
    if (reduced) g_canvas_width = 2560, g_canvas_height = 1920;     /* then both go through one smaller image */
    if (!bare_window(color)) return;
    for (unsigned step = 0; step < 3; ++step) {
        moved_step(color, 10 + step, 0);
        const PcVkBetweenResult result = pc_vk_draw_between(half_bank, 0, &cost);
        CHECK(!step || result == PC_VK_BETWEEN_DRAWN, "%s", pc_vk_between_refusal());
        pc_vk_between_keep(now_ns() + 5000000u);
        pc_vk_identify_present(10 + step);
        CHECK(pc_vk_select_display(color) == 1, "select the title's picture");
        CHECK(pc_vk_present(&frame) == PC_VK_KEPT, "kept");
        if (step < 2 || shown) CHECK(pc_vk_show_later() == 1, "shown");
    }
    CHECK(shown || pc_vk_between_took(), "the second one took its turn");
    pc_vk_shutdown();
    CHECK(pc_vk_show_later() <= 0, "shown after the end");
    const uint8_t *p = pc_vk_last_picture(UINT64_C(1) << 30, &w, &h);
    printf("  %d wide, %s: %s\n", width, shown ? "both shown" : "one kept", p ? "a picture" : "none");
    CHECK(p || (!shown && reduced), "no last picture");
    if (!p) return;
    const uint8_t *middle = p + ((size_t)h / 2 * w + w / 2) * 4, *right = p + ((size_t)h / 2 * w + w * 3 / 4) * 4;
    CHECK(w == (uint32_t)width && (middle[2] > 200) == !shown && (right[2] > 200) == shown, "of the wrong one: %u %u",
          middle[2], right[2]);
}
static void kept_picture_quit(void) { kept_picture_at_the_end(640, 0, 0); }
static void kept_picture_quit_reduced(void) { kept_picture_at_the_end(960, 0, 1); }
static void kept_picture_shown_quit(void) { kept_picture_at_the_end(640, 1, 0); }
static void kept_picture_shown_quit_reduced(void) { kept_picture_at_the_end(960, 1, 1); }

static const struct { const char *name; void (*run)(void); } g_cases[] = {
#define CASE(x) { #x, x }
    CASE(match_layers),
    CASE(basic_surface_and_alias),
    CASE(budget_observed_surfaces_2160p),
    CASE(budget_reclaims_old_targets),
    CASE(budget_reclaims_freed_targets),
    CASE(growth_keeps_color_and_depth),
    CASE(growth_reuses_older_generation),
    CASE(freed_memory_is_not_an_alias),
    CASE(reused_as_depth_is_not_uploaded),
    CASE(active_zeta_abgr_feedback_1x),
    CASE(active_zeta_abgr_feedback_2x),
    CASE(feedback_reads_current_target),
    CASE(feedback_stage2_combiner),
    CASE(signed_scene_distortion),
    CASE(ring_flush_keeps_queued_draws),
    CASE(many_texture_changes_keep_drawing),
    CASE(oversize_draw_is_refused),
    CASE(present_survives_free),
    CASE(active_color_owner_changed),
    CASE(parked_color_owner_changed),
    CASE(active_depth_owner_changed),
    CASE(grown_depth_owner_changed),
    CASE(second_picture),
    CASE(second_picture_surfaces),
    CASE(second_picture_shadow),
    CASE(second_picture_copies),
    CASE(second_picture_unwritten),
    CASE(second_picture_parts),
    CASE(second_picture_keeps_state),
    CASE(second_picture_gives_way),
    CASE(second_picture_small_ones),
    CASE(second_picture_in_parts),
    CASE(second_picture_too_many),
    CASE(second_picture_made_ahead),
    CASE(second_picture_no_room_ahead),
    CASE(second_picture_first),
    CASE(kept_picture_quit),
    CASE(kept_picture_quit_reduced),
    CASE(kept_picture_shown_quit),
    CASE(kept_picture_shown_quit_reduced),
};

int main(int argc, char **argv)
{
    pc_vk_select_match();
    unsigned n = sizeof g_cases / sizeof g_cases[0], failed = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1) {
        for (unsigned i = 0; i < n; i++)
            if (!strcmp(argv[1], g_cases[i].name)) { g_cases[i].run(); return g_failed; }
        fprintf(stderr, "unknown case %s\n", argv[1]);
        return 2;
    }
    for (unsigned i = 0; i < n; i++) {
        char command[1024];
        int status;
        snprintf(command, sizeof command, "\"%s\" %s", argv[0], g_cases[i].name);
        status = system(command);
        printf("%s %s", status ? "FAIL" : "PASS", g_cases[i].name);
        if (status) printf(" (status %d)", status);
        printf("\n");
        failed += status != 0;
    }
    printf("%u of %u cases failed\n", failed, n);
    return failed != 0;
}

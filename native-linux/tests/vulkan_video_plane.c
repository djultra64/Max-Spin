/* The video plane over the real Vulkan canvas with synthetic pictures:
 * placement, BT.601 values, parity with the texture route and no residue.
 * Default: offscreen readback. "window": a hidden window's swap chain.
 * No title data, input or visible window. Own work: djultra64. */
#include "d3d/pc_vulkan.h"
#include "d3d/d3d8_present.h"
#include "d3d/d3d8_vk.h"
#include "d3d/d3d8_xbox.h"
#include "kernel/resource_epoch_api.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* No guest memory or push buffer in this process. */
int xbox_ContiguousEpoch(uint32_t a, uint32_t b, uint32_t *c, uint32_t *d, uint64_t *e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s; return 0; }
int nv2a_executor_is_owner(void) { return 0; }

static int checks, failures;
#define CHECK(condition, ...) do { ++checks; if (!(condition)) { ++failures; \
    fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); \
    fputc('\n', stderr); } } while (0)

enum { UNDERLAY = 0x123456u, BLACK = 0u };

typedef struct { uint8_t y, u, v; } Yuv;
static const Yuv bars[8] = {
    {235, 128, 128}, {210, 16, 146}, {170, 166, 16}, {145, 54, 34},
    {106, 202, 222}, {81, 90, 240}, {41, 240, 110}, {16, 128, 128}
};

/* Studio-range BT.601, the conversion of the title's YUY2 textures. */
static uint32_t rgb601(Yuv p)
{
    int c = p.y - 16, d = p.u - 128, e = p.v - 128;
    int v[3] = { (298 * c + 409 * e + 128) >> 8,
                 (298 * c - 100 * d - 208 * e + 128) >> 8,
                 (298 * c + 516 * d + 128) >> 8 };
    for (int i = 0; i < 3; ++i) v[i] = v[i] < 0 ? 0 : v[i] > 255 ? 255 : v[i];
    return (uint32_t)v[0] << 16 | (uint32_t)v[1] << 8 | (uint32_t)v[2];
}

/* Pixel pairs [x0,x1) x [y0,y1) of one colour; x0 and x1 are even. */
static void fill(uint8_t *yuy2, uint32_t pitch, uint32_t x0, uint32_t y0,
                 uint32_t x1, uint32_t y1, Yuv c)
{
    for (uint32_t y = y0; y < y1; ++y)
        for (uint32_t x = x0; x < x1; x += 2) {
            uint8_t *p = yuy2 + (size_t)y * pitch + x * 2;
            p[0] = c.y; p[1] = c.u; p[2] = c.y; p[3] = c.v;
        }
}

/* Eight 80-pixel bars; rows 400-439 below studio black, 440-479 above white. */
static uint8_t movie[640 * 480 * 2];
static void make_movie(void)
{
    for (unsigned i = 0; i < 8; ++i) fill(movie, 1280, i * 80, 0, i * 80 + 80, 400, bars[i]);
    fill(movie, 1280, 0, 400, 640, 440, (Yuv){0, 128, 128});
    fill(movie, 1280, 0, 440, 640, 480, (Yuv){255, 128, 128});
}

static PcVkVideoPlane full_screen(const uint8_t *yuy2, uint32_t pitch,
                                  uint32_t width, uint32_t height)
{
    return (PcVkVideoPlane){ yuy2, pitch, width, height, 0, 0, 1, 1, 4, 3, 1 };
}

static PcVkPixels snapshot(void)
{
    PcVkFrame frame;
    PcVkPixels pixels;
    if (pc_vk_present(&frame) == PC_VK_FAILED || !pc_vk_read_rgba(&frame, &pixels)) {
        fputs("FAIL snapshot\n", stderr);
        exit(3);
    }
    return pixels;
}

static uint32_t rgb_at(PcVkPixels p, unsigned x, unsigned y)
{
    const uint8_t *c = p.rgba + (size_t)y * p.pitch + 4 * x;
    return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

static void expect(PcVkPixels p, unsigned x, unsigned y, uint32_t rgb, const char *what)
{
    uint32_t got = rgb_at(p, x, y);
    CHECK(got == rgb, "%s at (%u,%u): #%06x, expected #%06x", what, x, y, got, rgb);
}

static size_t count_color(PcVkPixels p, uint32_t rgb)
{
    size_t n = 0;
    for (unsigned y = 0; y < 720; ++y)
        for (unsigned x = 0; x < 1280; ++x) n += rgb_at(p, x, y) == rgb;
    return n;
}

static void underlay(void)
{
    CHECK(pc_vk_clear(NULL, PC_VK_CLEAR_COLOR, 0xFF000000u | UNDERLAY, 1.0f, 0), "clear");
}

/* The guest's own view of its back buffer. */
static uint32_t guest_pixel(unsigned x, unsigned y)
{
    IDirect3DDevice8 *device = xbox_GetD3DDevice();
    IDirect3DSurface8 *surface = NULL;
    D3DLOCKED_RECT lock;
    uint32_t rgb = 0xFFFFFFFFu;
    if (device && SUCCEEDED(device->lpVtbl->GetBackBuffer(device, 0, 0, &surface))) {
        if (SUCCEEDED(surface->lpVtbl->LockRect(surface, &lock, NULL, 0))) {
            const uint8_t *c = (const uint8_t *)lock.pBits + (size_t)y * lock.Pitch + 4 * x;
            rgb = (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
            surface->lpVtbl->UnlockRect(surface);
        }
        surface->lpVtbl->Release(surface);
    }
    return rgb;
}

/* 4:3 inside the 16:9 display: 960x720 at x=160. */
static void covering_movie(void)
{
    underlay();
    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    CHECK(pc_vk_video_show(&plane), "show 640x480");
    PcVkPixels p = snapshot();
    expect(p, 0, 360, BLACK, "left pillar");
    expect(p, 159, 360, BLACK, "left pillar edge");
    expect(p, 1120, 360, BLACK, "right pillar edge");
    expect(p, 1279, 360, BLACK, "right pillar");
    expect(p, 160, 100, rgb601(bars[0]), "first column");
    for (unsigned i = 0; i < 8; ++i)
        expect(p, 220 + 120 * i, 100, rgb601(bars[i]), "bar");
    expect(p, 1119, 100, rgb601(bars[7]), "last column");
    expect(p, 640, 630, BLACK, "clamped below black");
    expect(p, 640, 690, 0xFFFFFFu, "clamped above white");
    CHECK(count_color(p, UNDERLAY) == 0, "canvas shows through a covering picture");

    p = snapshot();                                /* no new picture: it stays */
    expect(p, 340, 100, rgb601(bars[1]), "picture persists");
    CHECK(guest_pixel(640, 360) == UNDERLAY, "guest back buffer was modified");
    p = snapshot();
    expect(p, 340, 100, rgb601(bars[1]), "picture after a guest read");

    /* One present, read twice around a guest read: neither may see the other's copy. */
    PcVkFrame frame;
    CHECK(pc_vk_present(&frame) != PC_VK_FAILED && pc_vk_read_rgba(&frame, &p), "composed read");
    CHECK(guest_pixel(340, 100) == UNDERLAY, "guest read after a composed read");
    CHECK(pc_vk_read_rgba(&frame, &p) && rgb_at(p, 340, 100) == rgb601(bars[1]),
          "composed read after a guest read");
    CHECK(guest_pixel(340, 100) == UNDERLAY, "guest read cached the composed picture");

    pc_vk_video_hide();
    p = snapshot();
    CHECK(count_color(p, UNDERLAY) == 1280u * 720u, "residue after hide");
}

static void partial_window(void)
{
    static uint8_t red[320 * 240 * 2];
    fill(red, 640, 0, 0, 320, 240, bars[5]);
    PcVkVideoPlane plane = { red, 640, 320, 240, 0.25f, 0.25f, 0.5f, 0.5f, 4, 3, 0 };
    underlay();
    CHECK(pc_vk_video_show(&plane), "show partial");
    PcVkPixels p = snapshot();
    uint32_t r = rgb601(bars[5]);
    expect(p, 640, 360, r, "inside");
    expect(p, 320, 180, r, "inside corner");
    expect(p, 959, 539, r, "inside far corner");
    expect(p, 319, 360, UNDERLAY, "left of it");
    expect(p, 960, 540, UNDERLAY, "past the corner");
    expect(p, 100, 100, UNDERLAY, "outside");
    /* The float slack of the plane limits must not blit past the canvas. */
    PcVkVideoPlane edge = plane;
    edge.w = 1.001f - edge.x;
    edge.h = 1.001f - edge.y;
    CHECK(pc_vk_video_show(&edge), "show at the slack");
    p = snapshot();
    expect(p, 1279, 719, r, "clamped to the canvas");
    pc_vk_video_hide();
    /* The window left the canvas in the composed image: a covering picture
     * must still paint its pillars black. */
    PcVkVideoPlane cover = full_screen(movie, 1280, 640, 480);
    CHECK(pc_vk_video_show(&cover), "show covering after a window");
    p = snapshot();
    expect(p, 0, 360, BLACK, "left pillar after a window");
    expect(p, 1279, 360, BLACK, "right pillar after a window");
    pc_vk_video_hide();
}

/* A new source size must not sample rows of the previous one. */
static void source_size_changes(void)
{
    static uint8_t preview[640 * 350 * 2];
    fill(preview, 1280, 0, 0, 640, 300, bars[3]);
    fill(preview, 1280, 0, 300, 640, 350, bars[6]);
    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    underlay();
    CHECK(pc_vk_video_show(&plane), "show 640x480 first");
    (void)snapshot();
    plane = full_screen(preview, 1280, 640, 350);
    CHECK(pc_vk_video_show(&plane), "show 640x350");
    PcVkPixels p = snapshot();
    expect(p, 640, 600, rgb601(bars[3]), "upper part");
    expect(p, 640, 700, rgb601(bars[6]), "lower band");
    expect(p, 640, 719, rgb601(bars[6]), "last row");
    pc_vk_video_hide();
}

static void odd_width(void)
{
    static uint8_t strip[12 * 4];
    fill(strip, 12, 0, 0, 4, 4, bars[0]);
    fill(strip, 12, 4, 0, 6, 4, bars[5]);
    PcVkVideoPlane plane = full_screen(strip, 12, 5, 4);
    underlay();
    CHECK(pc_vk_video_show(&plane), "show width 5");
    PcVkPixels p = snapshot();
    expect(p, 256, 360, rgb601(bars[0]), "first of five");
    expect(p, 1024, 360, rgb601(bars[5]), "fifth of five");
    pc_vk_video_hide();
}

static void widescreen_reference_fills_the_display(void)
{
    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    plane.aspect_num = 16;
    plane.aspect_den = 9;
    underlay();
    CHECK(pc_vk_video_show(&plane), "show 16:9");
    PcVkPixels p = snapshot();
    expect(p, 0, 100, rgb601(bars[0]), "left edge");
    expect(p, 1279, 100, rgb601(bars[7]), "right edge");
    pc_vk_video_hide();
}

/* A 16:9 canvas shown on a 4:3 display: a 4:3 movie fills all of it. */
static void follows_the_display_aspect(void)
{
    d3d8_present_set_aspect(1, 4, 3);
    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    underlay();
    CHECK(pc_vk_video_show(&plane), "show on a 4:3 display");
    PcVkPixels p = snapshot();
    expect(p, 0, 100, rgb601(bars[0]), "left edge on 4:3");
    expect(p, 1279, 100, rgb601(bars[7]), "right edge on 4:3");
    pc_vk_video_hide();
    d3d8_present_set_aspect(1, 16, 9);
}

static void invalid_planes_are_refused(void)
{
    PcVkVideoPlane good = full_screen(movie, 1280, 640, 480), bad;
    underlay();
    CHECK(pc_vk_video_show(&good), "show before refusals");
    CHECK(!pc_vk_video_show(NULL), "null plane");
    bad = good; bad.yuy2 = NULL;  CHECK(!pc_vk_video_show(&bad), "null pixels");
    bad = good; bad.pitch = 1278; CHECK(!pc_vk_video_show(&bad), "short pitch");
    bad = good; bad.width = 0;    CHECK(!pc_vk_video_show(&bad), "no width");
    bad = good; bad.w = 0;        CHECK(!pc_vk_video_show(&bad), "no destination");
    bad = good; bad.aspect_den = 0; CHECK(!pc_vk_video_show(&bad), "no aspect");
    bad = good; bad.width = 4096; bad.pitch = 8192; CHECK(!pc_vk_video_show(&bad), "too large");
    bad = good; bad.x = -0.25f;   CHECK(!pc_vk_video_show(&bad), "left of the screen");
    bad = good; bad.h = 1.5f;     CHECK(!pc_vk_video_show(&bad), "below the screen");
    PcVkPixels p = snapshot();
    expect(p, 220, 100, rgb601(bars[0]), "previous picture kept");
    pc_vk_video_hide();
}

static void present_serial_counts_presents(void)
{
    uint64_t before = pc_vk_present_serial();
    CHECK(pc_vk_present(NULL) != PC_VK_FAILED, "present");
    CHECK(pc_vk_present_serial() == before + 1, "serial did not advance once");
}

/* The menu movies reach the canvas as YUY2 textures; the plane must produce
 * the same colours for the same bytes. */
static void matches_the_texture_route(void)
{
    PcVkTexture *texture = pc_vk_texture_create(640, 480, D3DFMT_YUY2, 1);
    CHECK(texture && pc_vk_texture_update(texture, movie, sizeof movie, 1) == 1, "texture");
    if (!texture) return;
    underlay();
    PcVkMaterial material = {0};
    material.color_mask = 0xF;
    CHECK(pc_vk_set_material(&material), "material");
    CHECK(pc_vk_texture_bind(0, texture), "bind");
    pc_vk_sampler_filter(0, D3DTEXF_POINT, D3DTEXF_POINT, D3DTEXF_NONE);
    pc_vk_sampler_address(0, D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP);
    /* The fixed screen material samples with normalized coordinates. */
    PcVkScreenVertex quad[4] = {
        { 160, 0, 0, 0, 0, 0xFFFFFFFFu, 1, 1 },
        { 1120, 0, 0, 1, 0, 0xFFFFFFFFu, 1, 1 },
        { 1120, 720, 0, 1, 1, 0xFFFFFFFFu, 1, 1 },
        { 160, 720, 0, 0, 1, 0xFFFFFFFFu, 1, 1 },
    };
    CHECK(pc_vk_draw_screen(PC_VK_QUADS, quad, 4, 1.0f), "draw");
    PcVkPixels p = snapshot();
    uint32_t drawn[8];
    for (unsigned i = 0; i < 8; ++i) drawn[i] = rgb_at(p, 220 + 120 * i, 100);
    pc_vk_texture_bind(0, NULL);
    pc_vk_texture_release(texture);

    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    CHECK(pc_vk_video_show(&plane), "show");
    p = snapshot();
    for (unsigned i = 0; i < 8; ++i)
        CHECK(drawn[i] == rgb_at(p, 220 + 120 * i, 100), "bar %u: texture #%06x, plane #%06x",
              i, drawn[i], rgb_at(p, 220 + 120 * i, 100));
    pc_vk_video_hide();
}

static void display_curves(void)
{
    uint8_t table[3*256];
    for (unsigned i=0; i<256; ++i) {
        table[i] = 255-i;
        table[256+i] = i;
        table[512+i] = i/2;
    }
    const uint32_t graded = 0xed342bu;
    pc_vk_video_hide();
    underlay();
    pc_vk_set_display_curve(table);
    PcVkPixels p = snapshot();
    expect(p, 99, 50, graded, "independent red, green and blue curves");
    CHECK(guest_pixel(99, 50) == UNDERLAY, "display curve modified source data");
    expect(snapshot(), 99, 50, graded, "curve does not accumulate on next frame");
    uint8_t other[3*256];
    for (unsigned i=0; i<256; ++i) { other[i] = i; other[256+i] = 255-i; other[512+i] = 255-i; }
    pc_vk_set_display_curve(other);
    expect(snapshot(), 99, 50, 0x12cba9u, "a second curve replaces the first");
    pc_vk_set_display_curve(table);
    static uint8_t red[320 * 240 * 2];
    fill(red, 640, 0, 0, 320, 240, bars[5]);
    PcVkVideoPlane plane = { red, 640, 320, 240, 0.25f, 0.25f, 0.5f, 0.5f, 4, 3, 0 };
    CHECK(pc_vk_video_show(&plane), "show partial with color curve");
    p = snapshot();
    expect(p, 640, 360, rgb601(bars[5]), "video uses its own color transform");
    expect(p, 40, 40, graded, "display curve outside the video");
    pc_vk_video_hide();
    for (unsigned i=0; i<sizeof table; ++i) table[i] = (uint8_t)i;
    pc_vk_set_display_curve(table);
    expect(snapshot(), 99, 50, UNDERLAY, "identity restores ungraded canvas");
}

static int offscreen(void)
{
    if (!pc_vk_open_canvas(1280, 720)) return 2;
    covering_movie();
    partial_window();
    source_size_changes();
    odd_width();
    widescreen_reference_fills_the_display();
    follows_the_display_aspect();
    invalid_planes_are_refused();
    present_serial_counts_presents();
    matches_the_texture_route();
    display_curves();
    return 0;
}

static int make_surface(void *instance, void *surface, void *window)
{ return SDL_Vulkan_CreateSurface(window, (VkInstance)instance, NULL, surface); }
static int window_hidden; /* no drawable: the present has no swap image */
static void drawable_size(int *w, int *h, void *window)
{ if (window_hidden || !SDL_GetWindowSizeInPixels(window, w, h)) *w = *h = 0; }
static int overlay_active(void *user) { (void)user; return 1; }
static void overlay_draw(const D3D8VkOverlayFrame *frame, void *user)
{ (void)frame; (void)user; }

static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

/* The swap-chain image the window would show, via RECOMP_WINDOW_SHOT. */
static int window_capture(int curve_only)
{
    const char *shot = "video-plane-window.bmp";
    static D3D8VkHost host;
    static D3D8VkOverlay overlay = { overlay_active, overlay_draw, NULL };
    SDL_Window *window;
    remove(shot);
    set_env("RECOMP_WINDOW_SHOT", shot);
    set_env("RECOMP_WINDOW_SHOT_FRAME", "1");
    if (!SDL_Init(SDL_INIT_VIDEO) || !(window = SDL_CreateWindow("synthetic video plane",
            640, 360, SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_VULKAN))) {
        fprintf(stderr, "SDL window: %s\n", SDL_GetError());
        return 2;
    }
    SDL_SyncWindow(window);
    host.instance_extensions = SDL_Vulkan_GetInstanceExtensions(&host.instance_extension_count);
    host.create_surface = make_surface;
    host.drawable_size = drawable_size;
    host.user = window;
    d3d8_vk_set_host(&host);
    d3d8_vk_set_overlay(&overlay);
    if (!pc_vk_open_canvas(1280, 720)) return 2;
    underlay();
    if (curve_only) { /* the swap image itself: a colour curve and no movie */
        uint8_t table[3*256];
        for (unsigned i=0; i<256; ++i) { table[i] = 255-i; table[256+i] = i; table[512+i] = i/2; }
        pc_vk_set_display_curve(table);
        CHECK(pc_vk_present(NULL) == PC_VK_QUEUED, "window present");
        FILE *image = fopen(shot, "rb");
        CHECK(image != NULL, "no swap image captured");
        if (!image) return 0;
        const unsigned at[3][2] = { {20, 20}, {320, 180}, {620, 340} };
        for (unsigned i = 0; i < 3; ++i) {
            uint8_t bgra[4] = {0};
            CHECK(!fseek(image, 54 + 4L * (640 * at[i][1] + at[i][0]), SEEK_SET)
                  && fread(bgra, 1, 4, image) == 4, "read swap image");
            uint32_t got = (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | bgra[0];
            CHECK(got == 0xed342bu, "swap image (%u,%u): #%06x, expected #ed342b", at[i][0], at[i][1], got);
        }
        fclose(image);
        remove(shot);
        return 0;
    }
    PcVkVideoPlane plane = full_screen(movie, 1280, 640, 480);
    CHECK(pc_vk_video_show(&plane), "show");
    CHECK(pc_vk_present(NULL) == PC_VK_QUEUED, "window present");
    FILE *file = fopen(shot, "rb");
    CHECK(file != NULL, "no swap image captured");
    if (!file) return 0;
    struct { unsigned x, y; uint32_t rgb; } probes[] = {
        { 20, 180, BLACK }, { 79, 180, BLACK }, { 110, 50, 0 }, { 170, 50, 0 },
        { 470, 50, 0 }, { 560, 180, BLACK }, { 620, 180, BLACK } };
    probes[2].rgb = rgb601(bars[0]);
    probes[3].rgb = rgb601(bars[1]);
    probes[4].rgb = rgb601(bars[6]);
    for (unsigned i = 0; i < sizeof probes / sizeof probes[0]; ++i) {
        uint8_t bgra[4] = {0};
        CHECK(!fseek(file, 54 + 4L * (640 * probes[i].y + probes[i].x), SEEK_SET)
              && fread(bgra, 1, 4, file) == 4, "read swap image");
        uint32_t got = (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | bgra[0];
        CHECK(got == probes[i].rgb, "swap image (%u,%u): #%06x, expected #%06x",
              probes[i].x, probes[i].y, got, probes[i].rgb);
    }
    fclose(file);
    remove(shot);
    display_curves();
    uint8_t table[3*256];
    for (unsigned i=0; i<256; ++i) { table[i] = 255-i; table[256+i] = i; table[512+i] = i/2; }
    underlay();
    pc_vk_set_display_curve(table);
    window_hidden = 1;
    expect(snapshot(), 99, 50, 0xed342bu, "display curve without a swap image");
    window_hidden = 0;
    return 0;
}

int main(int argc, char **argv)
{
    pc_vk_select_match();
    make_movie();
    d3d8_present_enable_scaling(1);
    d3d8_present_set_render_scale(1);
    d3d8_present_set_canvas_aspect(0, 0);
    d3d8_present_set_aspect(1, 16, 9);
    const int curve_only = argc > 1 && !strcmp(argv[1], "window-curve");
    int status = curve_only || (argc > 1 && !strcmp(argv[1], "window"))
                 ? window_capture(curve_only) : offscreen();
    if (status) return status;
    if (failures) {
        fprintf(stderr, "%d of %d video plane checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d video plane checks (%s)\n", checks, argc > 1 ? argv[1] : "offscreen");
    return 0;
}

/* The boot image's intro-movie sequence against its own translated
 * UpdateOverlay/EnableOverlay, with synthetic guest memory and surfaces. The
 * renderer is a recording stand-in, or with OVERLAY_REAL_RENDERER the Vulkan
 * canvas read back off screen; no title data is read. The translated
 * functions are extracted privately by overlay_guest.py. Own work: djultra64. */
#include "d3d/pc_vulkan.h"
#include "nv2a_executor_service.h"
#ifdef OVERLAY_REAL_RENDERER
#include "d3d/d3d8_present.h"
#include "kernel/resource_epoch_api.h"
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

__thread uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
ptrdiff_t g_xbox_mem_offset;

#ifdef OVERLAY_NATIVE
#include "xdk_overlay_plane.h"
static unsigned host_presents;
static PcVkFrame received;
static void host_present(void)
{
    topspin_overlay_before_present();
    if (pc_vk_present(&received) == PC_VK_FAILED) exit(22);
    ++host_presents;
}
#endif

void sub_00064420(void);   /* UpdateOverlay(surface, src, dst, key_enable, key) */
void sub_000645A0(void);   /* EnableOverlay(enable) */

enum {
    DEVICE_GLOBAL = 0x000674D8u, DEVICE = 0x00020000u, STACK_TOP = 0x0009F000u,
    SURFACES = 0x00030000u, SRC_RECT = 0x00031000u, DST_RECT = 0x00031010u,
    CONTIG = 0x80000000u, CONTIG_BYTES = 0x00600000u, REGS = 0xFD000000u,
    PV_BUFFER = 0x8700u
};

static int failures, checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); } } while (0)

static uint8_t *guest;
static void store(uint32_t va, uint32_t value) { memcpy(guest + va, &value, 4); }
static uint32_t load(uint32_t va) { uint32_t v; memcpy(&v, guest + va, 4); return v; }

static void commit(uint32_t va, size_t bytes)
{
#ifdef _WIN32
    if (!VirtualAlloc(guest + va, bytes, MEM_COMMIT, PAGE_READWRITE)) exit(20);
#else
    if (mprotect(guest + va, bytes, PROT_READ | PROT_WRITE)) exit(20);
#endif
}

static void guest_memory(void)
{
#ifdef _WIN32
    guest = VirtualAlloc(NULL, 1ull << 32, MEM_RESERVE, PAGE_NOACCESS);
    if (!guest) exit(20);
#else
    guest = mmap(NULL, 1ull << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (guest == MAP_FAILED) exit(20);
#endif
    commit(0, 0x100000);
    commit(CONTIG, CONTIG_BYTES);
    commit(REGS, 0x10000);
    g_xbox_mem_offset = (ptrdiff_t)guest;
    store(DEVICE_GLOBAL, DEVICE);
    store(DEVICE + 0x930, REGS);
    store(DEVICE + 0x1DD8, 5);            /* vblank counter */
    g_esp = STACK_TOP;
#ifdef OVERLAY_NATIVE
    /* The direct path must work without a device aperture. */
    store(DEVICE + 0x930, 0);
    CHECK(topspin_overlay_start(host_present));
#endif
}

/* A linear 4:2:2 D3D surface in contiguous memory with a distinct pattern. */
static uint32_t make_surface(unsigned slot, uint32_t physical, uint32_t width,
                             uint32_t height, uint32_t pitch, uint8_t seed)
{
    uint32_t header = SURFACES + slot * 0x20;
    store(header + 0x00, 0x00040001u);
    store(header + 0x04, physical);
    store(header + 0x0C, 0x00002400u);    /* linear YUY2 format bits */
    store(header + 0x10, (pitch / 64 - 1) << 24 | (height - 1) << 12 | (width - 1));
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width * 2; ++x)
            guest[CONTIG + physical + y * pitch + x] = (uint8_t)(seed + y * 7 + x * 3);
    return header;
}

static void rect(uint32_t va, uint32_t l, uint32_t t, uint32_t r, uint32_t b)
{ store(va, l); store(va + 4, t); store(va + 8, r); store(va + 12, b); }

static void push(uint32_t value) { g_esp -= 4; store(g_esp, value); }

static void update_overlay(uint32_t surface, uint32_t width, uint32_t height,
                           uint32_t left, uint32_t key_enable)
{
    uint32_t stack = g_esp;
    rect(SRC_RECT, left, 0, left + width, height);
    rect(DST_RECT, 0, 0, 640, 480);
    push(0); push(key_enable); push(DST_RECT); push(SRC_RECT); push(surface);
    push(0xC0DE0001u);
    sub_00064420();
    CHECK(g_esp == stack);
}

static atomic_int enable_done;
static void *enable_thread(void *value)
{
    g_esp = STACK_TOP - 0x1000;
    push((uint32_t)(uintptr_t)value);
    push(0xC0DE0002u);
    sub_000645A0();
    enable_done = 1;
    return NULL;
}

static uint64_t clock_ms(void)
{
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) exit(21);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#endif
}

static int wait_done(int milliseconds)
{
    struct timespec step = {0, 1000000};
    const uint64_t end = clock_ms() + milliseconds;
    while (!enable_done && clock_ms() < end) nanosleep(&step, NULL);
    return enable_done;
}

/* EnableOverlay as the movie constructor calls it, with a watchdog. A hang is
 * reported, shown to end only when the flag clears, and ends the run. */
static void enable_overlay(uint32_t value)
{
    pthread_t thread;
    enable_done = 0;
    if (pthread_create(&thread, NULL, enable_thread, (void *)(uintptr_t)value)) exit(21);
    if (!wait_done(1000)) {
        fprintf(stderr, "HANG: EnableOverlay(%u) still spinning after 1000 ms, "
                        "PVIDEO_BUFFER=%u\n", value, load(REGS + PV_BUFFER));
        store(REGS + PV_BUFFER, 0);
        fprintf(stderr, wait_done(1000) ? "HANG: it returned once PVIDEO_BUFFER was cleared\n"
                                        : "HANG: still spinning\n");
        fflush(stdout);
        fflush(stderr);
        _exit(3);
    }
    pthread_join(thread, NULL);
}

/* Kernel queries of the adapter. */
int xbox_PhysicalNamespaceEnabled(void) { return 0; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return CONTIG_BYTES; }
size_t xbox_GetMappedSize(void) { return 0x100000; }
uint32_t xbox_PhysicalToVirtual(uint32_t pa) { (void)pa; return 0; }

/* The executor thread's outer boundary. */
static void executor_tick(void) { nv2a_executor_service_run(); }

#ifndef OVERLAY_REAL_RENDERER
/* ── Recording stand-in for the render-thread API ── */
static int shows, hides, presents;
static uint64_t serial;
static PcVkVideoPlane shown;
static uint8_t shown_pixels[1280 * 2 * 720];

int pc_vk_ready(void) { return 1; }
int pc_vk_video_show(const PcVkVideoPlane *plane)
{
    ++shows;
    shown = *plane;
    for (uint32_t y = 0; y < plane->height; ++y)
        memcpy(shown_pixels + (size_t)y * ((plane->width + 1) & ~1u) * 2,
               plane->yuy2 + (size_t)y * plane->pitch, ((plane->width + 1) & ~1u) * 2);
    return 1;
}
void pc_vk_video_hide(void) { ++hides; }
PcVkResult pc_vk_present(PcVkFrame *frame) { (void)frame; ++presents; ++serial; return PC_VK_QUEUED; }
uint64_t pc_vk_present_serial(void) { return serial; }

static int pixels_match(uint32_t physical, uint32_t pitch, uint32_t left,
                        uint32_t width, uint32_t height)
{
    for (uint32_t y = 0; y < height; ++y)
        if (memcmp(shown_pixels + (size_t)y * width * 2,
                   guest + CONTIG + physical + y * pitch + left * 2, width * 2))
            return 0;
    return 1;
}

int main(void)
{
    guest_memory();
    uint32_t a = make_surface(0, 0x000000, 640, 480, 1280, 11);
    uint32_t b = make_surface(1, 0x100000, 640, 480, 1280, 97);
    /* Second movie: 640x350 picture 16 pixels into a wider surface. */
    uint32_t c = make_surface(2, 0x200000, 656, 350, 1344, 53);

    enable_overlay(1);                                   /* movie 1 */
    executor_tick();
    CHECK(shows == 0 && presents == 0);

#ifdef OVERLAY_NATIVE
    const char *mode = getenv("TOPSPIN_PVIDEO");
    if (mode && !strcmp(mode, "0")) {
        update_overlay(a, 640, 480, 0, 0);
        executor_tick();
        enable_overlay(1);
        update_overlay(b, 640, 480, 0, 0);
        executor_tick();
        CHECK(shows == 0 && presents == 0 && !load(REGS + PV_BUFFER));
        CHECK(load(DEVICE + 0x1c0c) == b && load(DEVICE + 0x2400) == 5);
        if (!failures) puts("PASS: disabled composition does not block on video hardware");
        return failures != 0;
    }
#endif

    update_overlay(a, 640, 480, 0, 0);
    executor_tick();
    printf("movie 1 frame 1: PVIDEO_BUFFER=%u shows=%d presents=%d\n",
           load(REGS + PV_BUFFER), shows, presents);
    CHECK(shows == 1 && presents == 1);
    CHECK(load(DEVICE + 0x1c0c) == a && load(DEVICE + 0x2400) == 5);
    CHECK(shown.width == 640 && shown.height == 480 && shown.cover);
    CHECK(shown.x == 0.0f && shown.y == 0.0f && shown.w == 1.0f && shown.h == 1.0f);
    CHECK(shown.aspect_num == 4 && shown.aspect_den == 3);
    CHECK(pixels_match(0x000000, 1280, 0, 640, 480));

    /* Two frames before the executor runs: only the newer one is shown. */
    update_overlay(a, 640, 480, 0, 0);
    update_overlay(b, 640, 480, 0, 0);
    executor_tick();
    CHECK(shows == 2 && presents == 2);
    CHECK(pixels_match(0x100000, 1280, 0, 640, 480));
    executor_tick();                                     /* nothing new */
    CHECK(shows == 2 && presents == 2);

    /* A normal presentation consumes a pending picture once. If a new
     * picture arrives right afterwards, the idle path must still show it. */
    update_overlay(a, 640, 480, 0, 0);
#ifdef OVERLAY_NATIVE
    host_present();
    CHECK(shows == 3 && presents == 3 && pixels_match(0, 1280, 0, 640, 480));
#else
    pc_vk_present(NULL);
#endif
    executor_tick();
    CHECK(shows == 3 && presents == 3);
    update_overlay(b, 640, 480, 0, 0);
    executor_tick();
    CHECK(shows == 4 && presents == 4);

    printf("movie 2 constructor: EnableOverlay(TRUE) with PVIDEO_BUFFER=%u\n",
           load(REGS + PV_BUFFER));
    enable_overlay(1);                                   /* movie 2 */
    executor_tick();
    CHECK(hides == 1 && presents == 5);
    update_overlay(c, 640, 350, 16, 0);
    executor_tick();
    CHECK(shows == 5 && presents == 6);
    CHECK(shown.width == 640 && shown.height == 350 && shown.cover);
    CHECK(pixels_match(0x200000, 1344, 16, 640, 350));

    /* A state that cannot be shown faithfully removes the previous picture. */
    update_overlay(a, 640, 480, 0, 1);                   /* colour key */
    executor_tick();
    CHECK(shows == 5 && hides == 2 && presents == 7);

    enable_overlay(0);                                   /* movies done */
    executor_tick();
    CHECK(hides == 2 && presents == 7);                  /* already off */
    update_overlay(a, 640, 480, 0, 0);
    executor_tick();
    enable_overlay(0);
    executor_tick();
    CHECK(shows == 6 && hides == 3 && presents == 9);
#ifdef OVERLAY_NATIVE
    CHECK(host_presents == 9 && !load(REGS + PV_BUFFER));
    /* Neither an unusable surface nor a stale descriptor can block a later
     * playback. Even an unconsumed initial frame must not flash after skip. */
    update_overlay(a, 640, 480, 0, 0);
    enable_overlay(0);
    executor_tick();
    CHECK(host_presents == 9 && hides == 3 && shows == 6);
    store(a + 4, CONTIG_BYTES - 16);
    update_overlay(a, 640, 480, 0, 0);
    executor_tick();
    CHECK(host_presents == 9);
    update_overlay(b, 640, 480, 0, 0);
    executor_tick();
    CHECK(shows == 7 && host_presents == 10 && pixels_match(0x100000, 1280, 0, 640, 480));
    /* An odd-width window keeps its whole last pixel pair. */
    update_overlay(b, 639, 480, 0, 0);
    executor_tick();
    CHECK(shows == 8 && shown.width == 639 && pixels_match(0x100000, 1280, 0, 640, 480));
    /* A cropped window ending on the last allocated byte is shown; four
     * bytes further it would be read past the allocation. */
    const uint32_t d = SURFACES + 3 * 0x20, span = (350 - 1) * 1344 + (16 + 640) * 2;
    store(d + 0x0C, 0x00002400u);
    store(d + 0x10, (1344 / 64 - 1) << 24 | (350 - 1) << 12 | (656 - 1));
    store(d + 0x04, CONTIG_BYTES - span);
    update_overlay(d, 640, 350, 16, 0);
    executor_tick();
    CHECK(shows == 9 && host_presents == 12);
    store(d + 0x04, CONTIG_BYTES - span + 4);
    update_overlay(d, 640, 350, 16, 0);
    executor_tick();
    CHECK(shows == 9 && hides == 4 && host_presents == 13);
#endif

    if (failures) {
        fprintf(stderr, "%d of %d guest overlay checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d guest overlay checks (shows=%d hides=%d presents=%d)\n",
           checks, shows, hides, presents);
    return 0;
}

#else /* OVERLAY_REAL_RENDERER: the same guest sequence, seen on the canvas. */

/* No push buffer or guest GPU memory behind the renderer here. */
int xbox_ContiguousEpoch(uint32_t a, uint32_t b, uint32_t *c, uint32_t *d, uint64_t *e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s; return 0; }
int nv2a_executor_is_owner(void) { return 0; }

/* The guest framebuffer under the overlay, and the pictures' colours. */
enum { UNDERLAY = 0x123456, RED = 0xFF0000, GREEN = 0x00FF01, BLUE = 0x0000FF,
       YELLOW = 0xFFFF00, CANVAS = 1280 * 720 };

static void paint(uint32_t physical, uint32_t pitch, uint32_t x0, uint32_t x1,
                  uint32_t height, uint8_t y, uint8_t u, uint8_t v)
{
    for (uint32_t row = 0; row < height; ++row)
        for (uint32_t x = x0; x < x1; x += 2) {
            uint8_t *p = guest + CONTIG + physical + row * pitch + x * 2;
            p[0] = y; p[1] = u; p[2] = y; p[3] = v;
        }
}

static PcVkPixels canvas(void)
{
    PcVkPixels pixels;
#ifdef OVERLAY_NATIVE
    if (!host_presents || !pc_vk_read_rgba(&received, &pixels)) exit(22);
#else
    PcVkFrame frame;
    if (pc_vk_present(&frame) == PC_VK_FAILED || !pc_vk_read_rgba(&frame, &pixels)) exit(22);
#endif
    return pixels;
}

static uint32_t pixel(PcVkPixels p, unsigned x, unsigned y)
{
    const uint8_t *c = p.rgba + (size_t)y * p.pitch + 4 * x;
    return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

static int count(PcVkPixels p, uint32_t rgb)
{
    int n = 0;
    for (unsigned y = 0; y < 720; ++y)
        for (unsigned x = 0; x < 1280; ++x) n += pixel(p, x, y) == rgb;
    return n;
}

int main(void)
{
    d3d8_present_enable_scaling(1);
    d3d8_present_set_render_scale(1);
    d3d8_present_set_canvas_aspect(0, 0);
    d3d8_present_set_aspect(1, 16, 9);            /* as the port's host does */
    if (!pc_vk_open_canvas(1280, 720)) return 23;
    guest_memory();
    uint32_t a = make_surface(0, 0x000000, 640, 480, 1280, 0);
    uint32_t b = make_surface(1, 0x100000, 640, 480, 1280, 0);
    uint32_t c = make_surface(2, 0x200000, 656, 350, 1344, 0);
    paint(0x000000, 1280, 0, 640, 480, 81, 90, 240);
    paint(0x100000, 1280, 0, 640, 480, 145, 54, 34);
    paint(0x200000, 1344, 0, 16, 350, 210, 16, 146);     /* outside the source rect */
    paint(0x200000, 1344, 16, 656, 350, 41, 240, 110);
    CHECK(pc_vk_clear(NULL, PC_VK_CLEAR_COLOR, 0xFF000000u | UNDERLAY, 1.0f, 0));
#ifdef OVERLAY_NATIVE
    host_present();
#endif

    enable_overlay(1);                                   /* movie 1 */
    executor_tick();
    CHECK(count(canvas(), UNDERLAY) == CANVAS);

    update_overlay(a, 640, 480, 0, 0);
    executor_tick();
    PcVkPixels p = canvas();
    printf("movie 1: canvas centre #%06x, pillar #%06x\n", pixel(p, 640, 360), pixel(p, 80, 360));
    CHECK(pixel(p, 640, 360) == RED);
    CHECK(pixel(p, 80, 360) == 0 && pixel(p, 1200, 360) == 0);
    CHECK(count(p, UNDERLAY) == 0);

    update_overlay(b, 640, 480, 0, 0);
    executor_tick();
    p = canvas();
    CHECK(pixel(p, 640, 360) == GREEN && count(p, RED) == 0);

    enable_overlay(1);                                   /* movie 2 */
    executor_tick();
    CHECK(count(canvas(), UNDERLAY) == CANVAS);
    update_overlay(c, 640, 350, 16, 0);
    executor_tick();
    p = canvas();
    printf("movie 2: canvas left edge #%06x, bottom #%06x\n", pixel(p, 161, 360), pixel(p, 640, 718));
    CHECK(pixel(p, 161, 360) == BLUE && pixel(p, 640, 718) == BLUE);
    CHECK(count(p, YELLOW) == 0 && count(p, GREEN) == 0);

    enable_overlay(0);                                   /* movies done */
    executor_tick();
    CHECK(count(canvas(), UNDERLAY) == CANVAS);
    CHECK(load(REGS + PV_BUFFER) == 0);

    if (failures) {
        fprintf(stderr, "%d of %d canvas overlay checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d canvas overlay checks\n", checks);
    return 0;
}
#endif

/* Boot movies. The title supplies an already decoded YUY2 picture.
 * Preserve the two playback bookkeeping fields and the stdcall stack.
 * PC composition never writes to the emulated device or waits for it.
 * Own work: djultra64. */
#include "xdk_overlay_plane.h"
#include "d3d/pc_vulkan.h"
#include "nv2a_executor_service.h"
#ifdef TOPSPIN_PC_COMMANDS
#include "kernel/pc_commands.h"
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern _Thread_local uint32_t g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern uint32_t xbox_ContiguousAllocatedBytes(void);
extern int xbox_PhysicalNamespaceEnabled(void);
extern uint32_t xbox_PhysicalToVirtual(uint32_t);
extern size_t xbox_GetMappedSize(void);

enum {
    BOOT_DEVICE_GLOBAL = 0x000674d8, DEVICE_LAST_SURFACE = 0x1c0c,
    DEVICE_CLOCK = 0x1dd8, DEVICE_LAST_TICK = 0x2400,
    CONTIGUOUS_WINDOW = 0x80000000u, PHYSICAL_NAMESPACE = 0x04000000u
};

typedef struct { uint8_t *data; size_t capacity; } Pixels;
static struct {
    pthread_mutex_t lock;
    Pixels pixels;
    TopspinOverlayPlane plane;
    uint32_t pitch;
    int visible;
    atomic_uint sequence;
} pending = { .lock = PTHREAD_MUTEX_INITIALIZER };

static struct {
    Pixels pixels;
    unsigned sequence;
    int showing;
    void (*present)(void);
} render;

static int enabled;

static uint8_t *mapped(uint32_t va, size_t bytes)
{
    if (va < 0x10000u || !g_xbox_mem_offset) return NULL;
    if (va >= CONTIGUOUS_WINDOW) {
        if ((uint64_t)(va - CONTIGUOUS_WINDOW) + bytes > xbox_ContiguousAllocatedBytes())
            return NULL;
    } else if ((uint64_t)va + bytes > xbox_GetMappedSize()) {
        return NULL;
    }
    return (uint8_t *)((uintptr_t)g_xbox_mem_offset + va);
}

static const uint8_t *source_pixels(uint32_t address, size_t bytes)
{
    if (address >= PHYSICAL_NAMESPACE) {
        if ((uint64_t)address + bytes > 2u * PHYSICAL_NAMESPACE ||
            !xbox_PhysicalNamespaceEnabled()) return NULL;
        return mapped(xbox_PhysicalToVirtual(address), bytes);
    }
    return mapped(CONTIGUOUS_WINDOW + address, bytes);
}

static int reserve(Pixels *pixels, size_t bytes)
{
    if (pixels->capacity >= bytes) return 1;
    uint8_t *data = realloc(pixels->data, bytes);
    if (!data) return 0;
    pixels->data = data;
    pixels->capacity = bytes;
    return 1;
}

/* Render owner only. Consume the latest request before a normal present,
 * or on the idle boundary while the movie is the only frame producer. */
static int consume(void)
{
    if (atomic_load_explicit(&pending.sequence, memory_order_acquire) == render.sequence ||
        !pc_vk_ready()) return 0;
    pthread_mutex_lock(&pending.lock);
    render.sequence = atomic_load_explicit(&pending.sequence, memory_order_relaxed);
    const TopspinOverlayPlane p = pending.plane;
    const uint32_t pitch = pending.pitch;
    const int visible = pending.visible;
    if (visible) {
        Pixels swap = render.pixels;
        render.pixels = pending.pixels;
        pending.pixels = swap;
    }
    pthread_mutex_unlock(&pending.lock);

    if (visible) {
        PcVkVideoPlane picture = {render.pixels.data, pitch, p.width, p.height,
                                  p.x, p.y, p.w, p.h, p.aspect_num, p.aspect_den, p.cover};
        if (pc_vk_video_show(&picture)) {
            render.showing = 1;
            return 1;
        }
    }
    if (!render.showing) return 0;
    pc_vk_video_hide();
    render.showing = 0;
    return 1;
}

void topspin_overlay_before_present(void) { (void)consume(); }

static void idle(void)
{
    if (consume()) render.present();
}

int topspin_overlay_start(void (*present)(void))
{
    if (!present || render.present) return 0;
    const char *choice = getenv("TOPSPIN_PVIDEO");
    if (choice && !strcmp(choice, "0")) return 1;
    render.present = present;
    enabled = nv2a_executor_service_install(idle);
    if (enabled) fputs("[VIDEO] native YUY2 composition enabled\n", stderr);
    return enabled;
}

/* The decoder reuses its surfaces. Copy only the visible window now, then
 * release the producer before any pixel conversion or Vulkan calls. */
static void publish(const TopspinOverlayPlane *plane, const uint8_t *source)
{
    if (!enabled) return;
    pthread_mutex_lock(&pending.lock);
    pending.visible = 0;
    if (plane && source) {
        const uint32_t row = ((plane->width + 1) & ~1u) * 2;
        if (reserve(&pending.pixels, (size_t)row * plane->height)) {
            for (uint32_t y = 0; y < plane->height; ++y)
                memcpy(pending.pixels.data + (size_t)y * row,
                       source + (size_t)y * plane->pitch + plane->first_x * 2u, row);
            pending.plane = *plane;
            pending.pitch = row;
            pending.visible = 1;
        }
    }
    atomic_fetch_add_explicit(&pending.sequence, 1, memory_order_release);
    pthread_mutex_unlock(&pending.lock);
#ifdef TOPSPIN_PC_COMMANDS
    pc_commands_notify();
#endif
}

static uint32_t word(const uint8_t *p)
{
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static int prepare_picture(const uint8_t *args, TopspinOverlayPlane *plane)
{
    const uint8_t *device_address = mapped(BOOT_DEVICE_GLOBAL, 4);
    if (!args || !device_address) return 0;
    uint8_t *device = mapped(word(device_address), DEVICE_LAST_TICK + 4);
    if (!device) return 0;
    memcpy(device + DEVICE_LAST_SURFACE, args + 4, 4);
    memcpy(device + DEVICE_LAST_TICK, device + DEVICE_CLOCK, 4);
    if (!enabled || word(args + 16)) return 0;  /* colour key is unused by the intro */
    const uint8_t *surface = mapped(word(args + 4), 20);
    const uint8_t *source = mapped(word(args + 8), 16);
    const uint8_t *dest = mapped(word(args + 12), 16);
    if (!surface || !source || !dest) return 0;
    TopspinVideoSurface video = {word(surface + 4), word(surface + 12), word(surface + 16)};
    TopspinVideoRect src, dst;
    memcpy(&src, source, sizeof(src));
    memcpy(&dst, dest, sizeof(dst));
    return topspin_overlay_plane(video, src, dst, plane);
}

void __wrap_sub_00064420(void) /* UpdateOverlay(surface, src, dst, key_enabled, key) */
{
    const uint8_t *args = mapped(g_esp, 24);
    g_esp += 24;
    TopspinOverlayPlane plane;
    const uint8_t *pixels = NULL;
    if (prepare_picture(args, &plane)) {
        size_t span = (size_t)(plane.height - 1) * plane.pitch +
                      ((plane.first_x + plane.width + 1) & ~1u) * 2;
        pixels = source_pixels(plane.address, span);
    }
    publish(pixels ? &plane : NULL, pixels);
}

void __wrap_sub_000645A0(void) /* EnableOverlay: every movie starts on a clean plane */
{
    g_esp += 8;
    publish(NULL, NULL);
}

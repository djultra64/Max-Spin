/* Present a synthetic frame on the supervisor's existing window. djultra64. */
#include "window_canvas.h"
#include "d3d8_vk.h"
#include "render_config.h"
#include "resource_epoch_api.h"
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include "host_windows.h"
#include "display_dpi.h"

/* Input processing is outside the presentation fixture. */
void xbox_HostInputFocus(int focus) { (void)focus; abort(); }
void xbox_HostInputKey(int key, int down) { (void)key; (void)down; abort(); }

static int attach_window(D3D8VkHost *host, uint64_t owner)
{
    int width, height;
    maxspin_display_dpi();
    if (!topspin_windows_attach_drawable((uintptr_t)owner, &width, &height))
        return 0;
    HWND view = GetWindow((HWND)(uintptr_t)owner, GW_CHILD);
    DWORD process = 0;
    RECT rect;
    if (!view || !GetWindowThreadProcessId(view, &process) || process != GetCurrentProcessId() ||
        IsWindowEnabled(view) || !GetClientRect(view, &rect) ||
        rect.right != width || rect.bottom != height)
        return 0;
    topspin_windows_vulkan_host(host, (uintptr_t)owner);
    return 1;
}

static void detach_window(void) {}
#else
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

static SDL_Window *window;

static int create_surface(void *instance, void *surface, void *user)
{
    (void)user;
    return SDL_Vulkan_CreateSurface(window, instance, NULL, surface);
}

static void drawable_size(int *width, int *height, void *user)
{
    (void)user;
    if (!SDL_GetWindowSizeInPixels(window, width, height))
        *width = *height = 0;
}

static int attach_window(D3D8VkHost *host, uint64_t owner)
{
    if (!SDL_Init(SDL_INIT_VIDEO))
        return 0;
    SDL_PropertiesID properties = SDL_CreateProperties();
    if (!properties)
        return 0;
    if (SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER, (Sint64)owner) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true))
        window = SDL_CreateWindowWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (!window || !(SDL_GetWindowFlags(window) & SDL_WINDOW_EXTERNAL) ||
        SDL_GetNumberProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0) !=
            (Sint64)owner)
        return 0;
    host->instance_extensions = SDL_Vulkan_GetInstanceExtensions(&host->instance_extension_count);
    host->create_surface = create_surface;
    host->drawable_size = drawable_size;
    return host->instance_extensions != NULL;
}

static void detach_window(void)
{
    SDL_DestroyWindow(window);
    SDL_Quit();
}
#endif

/* A synthetic clear never requires a guest allocation or an NV2A task. */
int nv2a_executor_is_owner(void) { return 0; }
int sxui_available(void) { return 0; }
int xbox_ContiguousEpoch(uint32_t a, uint32_t b, uint32_t *c, uint32_t *d, uint64_t *e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; abort(); }
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s; abort(); }

static int presented,queue_calls;
#include "mode_wsi_faults.h"

VKAPI_ATTR VkResult VKAPI_CALL __real_vkQueuePresentKHR(VkQueue queue,
                                                        const VkPresentInfoKHR *info);

VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkQueuePresentKHR(VkQueue queue,
                                                        const VkPresentInfoKHR *info)
{
    ++queue_calls;
    VkResult result = __real_vkQueuePresentKHR(queue, info);
    if (result == VK_SUCCESS && fault == 1 && !injected) {
        injected = 1;
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    if (result == VK_SUCCESS && info->swapchainCount == 1)
        presented = vkQueueWaitIdle(queue) == VK_SUCCESS;
    return result;
}

int mode_fixture_present(uint64_t owner, unsigned step)
{
    D3D8VkHost host = {0};
    if (!attach_window(&host, owner)) {
        fputs("Cannot attach the Vulkan fixture to the supervisor window\n", stderr);
        detach_window();
        return 0;
    }
    const char *recover = getenv("MODE_FIXTURE_WSI_RECOVERY");
    if (recover && !strcmp(recover, "1")) {
        fault = (int)step;
        make_surface = host.create_surface;
        host.create_surface = test_surface;
    }
    d3d8_vk_set_host(&host);
    if (!topspin_configure_render_scale()) {
        detach_window();
        return 0;
    }
#ifdef _WIN32
    const char *driver = "windows";
#else
    const char *driver = SDL_GetCurrentVideoDriver();
#endif
    int ok = topspin_open_window_canvas(1,driver)==PC_VK_SKIPPED && !queue_calls;
    if(!ok) fputs("Unexpected startup presentation before the first painted frame\n",stderr);
    if (ok) {
        uint32_t color = 0xff227755u ^ (step * 0x00110715u);
        for (unsigned attempt = 0; attempt < 8 && !presented; ++attempt) {
            PcVkFrame frame;
            if (!pc_vk_clear(NULL, PC_VK_CLEAR_COLOR, color, 1.f, 0) ||
                pc_vk_present(&frame)==PC_VK_FAILED || frame.serial!=attempt+1) {
                ok=0;
                break;
            }
        }
    }
    detach_window();
    return ok && presented && recovery_ok();
}

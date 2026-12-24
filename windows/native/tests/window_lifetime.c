/* Real Vulkan workers take turns in one persistent window, as the modes of the
 * game do. Until the next one has an image, the screen may show only the last
 * worker's, in a window and in fullscreen, or black if that worker left none.
 * A window/driver contract, never a game claim: the workers draw and hand over
 * their own test picture, not the renderer's. djultra64. */
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "host_windows.h"
#include "d3d8_vk.h"
#include "d3d8_xbox.h"
#include "display_dpi.h"
#include "pc_gpu.h"
#include "session_picture.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
#define VK(x) CHECK((x) == VK_SUCCESS)

enum { WORKERS = 5, WITHOUT_PICTURE = 2, KILLED = 3, SAMPLES = 4096, MAX_IMAGES = 16, GAP_MS = 600,
       PROBES = 3, SKIPPED = 77 };
static const COLORREF colors[WORKERS] = {
    RGB(51, 51, 204), RGB(26, 179, 51), RGB(51, 153, 179), RGB(204, 102, 26), RGB(153, 26, 153)
};
/* The first and the last quarter of the diagonal have other colors, so a
 * picture that is turned, shifted or at another scale is found out. */
static COLORREF color_at(unsigned number, unsigned point)
{
    const COLORREF color = colors[number];
    return point == 1 ? color : point == 0 ? RGB(GetGValue(color), GetBValue(color), GetRValue(color)) :
        RGB(255 - GetRValue(color), 255 - GetGValue(color), 255 - GetBValue(color));
}
static unsigned created, destroyed, deactivated;

void xbox_HostInputFocus(int focus) { (void)focus; }
void xbox_HostInputKey(int key, int down) { (void)key; (void)down; }
IDirect3DDevice8 *xbox_GetD3DDevice(void) { return NULL; }

static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l)
{
    LRESULT result;
    if (session_picture_message(window, message, w, l, &result)) return result;
    if (message == WM_CREATE) created++;
    if (message == WM_DESTROY) destroyed++;
    if (message == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) deactivated++;
    return DefWindowProcW(window, message, w, l);
}

static VkImageMemoryBarrier barrier(VkImage image, VkImageLayout from, VkImageLayout to,
                                    VkAccessFlags before, VkAccessFlags after)
{
    return (VkImageMemoryBarrier){
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = before, .dstAccessMask = after,
        .oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
}

/* Start as a mode does: attach, open the swap chain, load for a while, and
 * only then queue images. End as one does, or stop without any warning. */
static int worker(uintptr_t owner, unsigned number)
{
    int width, height;
    maxspin_display_dpi();
    CHECK(topspin_windows_attach_drawable(owner, &width, &height));
    D3D8VkHost host;
    topspin_windows_vulkan_host(&host, owner);
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Max Spin window contract", .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance_info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app, .enabledExtensionCount = host.instance_extension_count,
        .ppEnabledExtensionNames = host.instance_extensions};
    VkInstance instance;
    VK(vkCreateInstance(&instance_info, NULL, &instance));
    VkSurfaceKHR surface;
    CHECK(host.create_surface(instance, &surface, NULL));
    PcGpu gpu;
    CHECK(pc_gpu_choose(instance, surface, 1, &gpu));
    float priority = 1;
    const char *extension = "VK_KHR_swapchain";
    VkDeviceQueueCreateInfo queue_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = gpu.family, .queueCount = 1, .pQueuePriorities = &priority};
    VkDeviceCreateInfo device_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue_info,
        .enabledExtensionCount = 1, .ppEnabledExtensionNames = &extension};
    VkDevice device;
    VK(vkCreateDevice(gpu.device, &device_info, NULL, &device));
    VkQueue queue;
    vkGetDeviceQueue(device, gpu.family, 0, &queue);

    VkSurfaceCapabilitiesKHR caps;
    VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu.device, surface, &caps));
    CHECK(caps.currentExtent.width == (uint32_t)width && caps.currentExtent.height == (uint32_t)height);
    CHECK(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    VkSurfaceFormatKHR formats[64], format = {0};
    uint32_t count = 64;
    VkResult listed = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu.device, surface, &count, formats);
    CHECK(listed == VK_SUCCESS || listed == VK_INCOMPLETE);
    for (uint32_t i = 0; i < count && !format.format; i++)
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM)
            format = formats[i];
    CHECK(format.format);
    VkSwapchainCreateInfoKHR chain_info = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surface, .minImageCount = caps.minImageCount < 2 ? 2 : caps.minImageCount,
        .imageFormat = format.format, .imageColorSpace = format.colorSpace, .imageExtent = caps.currentExtent,
        .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE, .preTransform = caps.currentTransform,
        .compositeAlpha = (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha &
                                                       (0u - caps.supportedCompositeAlpha)),
        .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = VK_TRUE};
    VkSwapchainKHR chain;
    VK(vkCreateSwapchainKHR(device, &chain_info, NULL, &chain));
    VkImage images[MAX_IMAGES];
    uint32_t image_count = MAX_IMAGES;
    VK(vkGetSwapchainImagesKHR(device, chain, &image_count, images));
    VkCommandPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = gpu.family};
    VkCommandPool pool;
    VK(vkCreateCommandPool(device, &pool_info, NULL, &pool));
    VkSemaphoreCreateInfo semaphore_info = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore acquired, finished[MAX_IMAGES];
    VK(vkCreateSemaphore(device, &semaphore_info, NULL, &acquired));
    for (uint32_t i = 0; i < image_count; i++)
        VK(vkCreateSemaphore(device, &semaphore_info, NULL, finished + i));

    const VkDeviceSize bytes = (VkDeviceSize)width * height * 4;
    VkBufferCreateInfo buffer_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = bytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VkBuffer buffer;
    VK(vkCreateBuffer(device, &buffer_info, NULL, &buffer));
    VkMemoryRequirements needs;
    vkGetBufferMemoryRequirements(device, buffer, &needs);
    VkPhysicalDeviceMemoryProperties types;
    vkGetPhysicalDeviceMemoryProperties(gpu.device, &types);
    const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkMemoryAllocateInfo memory_info = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = needs.size};
    while (!(needs.memoryTypeBits >> memory_info.memoryTypeIndex & 1) ||
           (types.memoryTypes[memory_info.memoryTypeIndex].propertyFlags & wanted) != wanted)
        CHECK(++memory_info.memoryTypeIndex < types.memoryTypeCount);
    VkDeviceMemory memory;
    VK(vkAllocateMemory(device, &memory_info, NULL, &memory));
    VK(vkBindBufferMemory(device, buffer, memory, 0));
    void *upload;
    VK(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &upload));
    uint32_t *picture = malloc((size_t)bytes);
    CHECK(picture);
    for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
        const COLORREF c = color_at(number, x < width / 4 && y < height / 4 ? 0 :
                                    x >= width - width / 4 && y >= height - height / 4 ? 2 : 1);
        picture[(size_t)y * width + x] = (uint32_t)GetRValue(c) << 16 | (uint32_t)GetGValue(c) << 8 | GetBValue(c);
        ((uint32_t *)upload)[(size_t)y * width + x] = 0xff000000u |
            (format.format == VK_FORMAT_B8G8R8A8_UNORM ? picture[(size_t)y * width + x] : c);
    }

    Sleep(GAP_MS);
    for (unsigned frame = 0; frame < 45; frame++) {
        uint32_t index;
        VK(vkAcquireNextImageKHR(device, chain, UINT64_C(10000000000), acquired, VK_NULL_HANDLE, &index));
        VkCommandBufferAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        VkCommandBuffer commands;
        VK(vkAllocateCommandBuffers(device, &allocate, &commands));
        VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(commands, &begin));
        VkImageMemoryBarrier ready = barrier(images[index], VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, NULL, 0, NULL, 1, &ready);
        VkBufferImageCopy whole = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {(uint32_t)width, (uint32_t)height, 1}};
        vkCmdCopyBufferToImage(commands, buffer, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole);
        VkImageMemoryBarrier done = barrier(images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                             0, 0, NULL, 0, NULL, 1, &done);
        VK(vkEndCommandBuffer(commands));
        VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1,
            .pWaitSemaphores = &acquired, .pWaitDstStageMask = &stage, .commandBufferCount = 1,
            .pCommandBuffers = &commands, .signalSemaphoreCount = 1, .pSignalSemaphores = finished + index};
        VK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VkPresentInfoKHR present = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
            .pWaitSemaphores = finished + index, .swapchainCount = 1, .pSwapchains = &chain, .pImageIndices = &index};
        VK(vkQueuePresentKHR(queue, &present));
        VK(vkQueueWaitIdle(queue));
        CHECK(topspin_windows_sync_drawable());
        topspin_windows_show_drawable();
    }
    printf("PASS worker %u real Vulkan present in a local view\n", number);
    fflush(stdout);
    if (number == KILLED) TerminateProcess(GetCurrentProcess(), 7);
    topspin_windows_hold_image(number == WITHOUT_PICTURE ? NULL : picture, (uint32_t)width, (uint32_t)height);
    fflush(NULL);
    _exit(0);
}

typedef struct { double at; COLORREF color[PROBES]; } Sample;
static Sample samples[SAMPLES];
static unsigned sample_count, sample_reads, sample_failures;
static POINT sample_point[PROBES]; /* top left, centre, bottom right */
static volatile LONG stop_sampling;
static double seconds(void)
{
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    return (double)now.QuadPart / (double)rate.QuadPart;
}

/* What a person sees, from the finished desktop. One copy holds all points, so
 * they belong to the same moment. Only changes are kept. */
static DWORD WINAPI watch_screen(void *unused)
{
    (void)unused;
    const POINT first = sample_point[0], last = sample_point[PROBES - 1];
    const int width = last.x - first.x + 1, height = last.y - first.y + 1;
    HDC screen = GetDC(NULL), copy = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ previous = SelectObject(copy, bitmap);
    while (!stop_sampling && sample_count < SAMPLES) {
        Sample now = {0};
        if (!BitBlt(copy, 0, 0, width, height, screen, first.x, first.y, SRCCOPY)) sample_failures++;
        for (unsigned i = 0; i < PROBES; i++)
            now.color[i] = GetPixel(copy, sample_point[i].x - first.x, sample_point[i].y - first.y);
        now.at = seconds();
        sample_reads++;
        if (!sample_count || memcmp(samples[sample_count - 1].color, now.color, sizeof now.color))
            samples[sample_count++] = now;
        Sleep(1);
    }
    SelectObject(copy, previous);
    DeleteObject(bitmap);
    DeleteDC(copy);
    ReleaseDC(NULL, screen);
    return 0;
}
/* The copies of the screen in the other thread can use an object for a moment. */
static DWORD kept_objects(void)
{
    DWORD least = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 20; i++) {
        Sleep(1);
        const DWORD now = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        if (now < least) least = now;
    }
    return least;
}

static int near_color(COLORREF a, COLORREF b)
{
    return abs(GetRValue(a) - GetRValue(b)) < 8 && abs(GetGValue(a) - GetGValue(b)) < 8 &&
           abs(GetBValue(a) - GetBValue(b)) < 8;
}

/* What the screen may show, in this order. NONE is black. */
enum { NONE = -1 };
static const int expected[] = {NONE, 0, 1, 2, NONE, 3, NONE, 4};
static int shows(const COLORREF color[PROBES], unsigned state)
{
    for (unsigned i = 0; i < PROBES; i++)
        if (!near_color(color[i], expected[state] == NONE ? RGB(0, 0, 0) : color_at((unsigned)expected[state], i)))
            return 0;
    return 1;
}

static int session(const wchar_t *program, int fullscreen)
{
    created = destroyed = deactivated = sample_count = sample_reads = sample_failures = 0;
    stop_sampling = 0;
    int width = fullscreen ? GetSystemMetrics(SM_CXSCREEN) : 640;
    int height = fullscreen ? GetSystemMetrics(SM_CYSCREEN) : 360;
    HWND owner = CreateWindowExW(WS_EX_TOPMOST, L"MaxSpinWindowContract", L"Max Spin window contract",
        WS_CLIPCHILDREN | (fullscreen ? WS_POPUP : WS_OVERLAPPEDWINDOW), fullscreen ? 0 : 50, fullscreen ? 0 : 50,
        width, height, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CHECK(owner && created == 1);
    ShowWindow(owner, SW_SHOWNORMAL);
    ShowWindow(owner, SW_SHOWNORMAL); /* The first call can use the caller's. */
    SetForegroundWindow(owner);
    UpdateWindow(owner);
    Sleep(400); /* The opening animation. */
    int focused = GetForegroundWindow() == owner;
    RECT client;
    CHECK(GetClientRect(owner, &client));
    for (int i = 0; i < PROBES; i++) {
        sample_point[i] = (POINT){client.right * (1 + 3 * i) / 8, client.bottom * (1 + 3 * i) / 8};
        ClientToScreen(owner, &sample_point[i]);
    }
    HDC screen = GetDC(NULL);
    const int readable = GetPixel(screen, sample_point[1].x, sample_point[1].y) != CLR_INVALID;
    ReleaseDC(NULL, screen);
    if (!readable) {
        puts("SKIP the desktop cannot be read. Run this test in an unlocked local session.");
        return SKIPPED;
    }
    HANDLE watcher = CreateThread(NULL, 0, watch_screen, NULL, 0, NULL);
    CHECK(watcher);
    double started = seconds(), ended[WORKERS];
    DWORD bitmaps = 0;
    deactivated = 0;
    for (unsigned i = 0; i < WORKERS; i++) {
        wchar_t command[33000];
        swprintf(command, 33000, L"\"%ls\" --worker %llu %u", program, (unsigned long long)(uintptr_t)owner, i);
        STARTUPINFOW startup = {.cb = sizeof startup};
        PROCESS_INFORMATION child;
        CHECK(CreateProcessW(program, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child));
        CloseHandle(child.hThread);
        for (;;) {
            DWORD result = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 30000, QS_ALLINPUT);
            if (result == WAIT_OBJECT_0) break;
            CHECK(result == WAIT_OBJECT_0 + 1);
            MSG message;
            while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        }
        ended[i] = seconds();
        DWORD code;
        CHECK(GetExitCodeProcess(child.hProcess, &code) && code == (i == KILLED ? 7u : 0u));
        CloseHandle(child.hProcess);
        CHECK(IsWindow(owner) && IsWindowVisible(owner) && !IsIconic(owner) && created == 1 && !destroyed);
        CHECK(!focused || GetForegroundWindow() == owner);
        /* One kept picture each time, and nothing else that stays. */
        const DWORD objects = kept_objects();
        if (!i) bitmaps = objects;
        if (i == 1 || i == WORKERS - 1) if (objects > bitmaps) {
            printf("FAIL %lu GDI objects after worker %u, %lu after the first\n", objects, i, bitmaps);
            return 1;
        }
    }
    /* Nobody draws any more. */
    for (double end = seconds() + .3; seconds() < end; Sleep(5)) {
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    InterlockedExchange(&stop_sampling, 1);
    CHECK(WaitForSingleObject(watcher, 5000) == WAIT_OBJECT_0);
    CloseHandle(watcher);
    printf("SCREEN %s focused=%d deactivated=%u reads=%u\n", fullscreen ? "fullscreen" : "windowed",
           focused, deactivated, sample_reads);
    for (unsigned i = 0; i < sample_count; i++)
        printf("  %.3f s #%06lx #%06lx #%06lx (BGR)\n", samples[i].at - started,
               samples[i].color[0], samples[i].color[1], samples[i].color[2]);
    for (unsigned i = 0; i < WORKERS; i++) printf("  worker %u ended at %.3f s\n", i, ended[i] - started);
    fflush(stdout);
    unsigned at = 0;
    const unsigned count = sizeof expected / sizeof *expected;
    for (unsigned i = 0; i < sample_count; i++) {
        if (shows(samples[i].color, at)) continue;
        CHECK(++at < count);
        CHECK(shows(samples[i].color, at));
    }
    CHECK(at + 1 == count && !sample_failures);
    CHECK(!focused || !deactivated);
    DestroyWindow(owner);
    CHECK(destroyed == 1);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 4 && !wcscmp(argv[1], L"--worker"))
        return worker((uintptr_t)wcstoull(argv[2], NULL, 10), (unsigned)wcstoul(argv[3], NULL, 10) % WORKERS);
    maxspin_display_dpi();
    WNDCLASSW klass = {.lpfnWndProc = procedure, .hInstance = GetModuleHandleW(NULL),
                       .lpszClassName = L"MaxSpinWindowContract"};
    CHECK(RegisterClassW(&klass));
    wchar_t program[32768];
    CHECK(GetModuleFileNameW(NULL, program, 32768));
    int only = argc == 2 ? !wcscmp(argv[1], L"fullscreen") : -1;
    int result = only == 1 ? 0 : session(program, 0);
    if (!result && only != 0) result = session(program, 1);
    if (result) return result;
    puts("PASS one window, and nothing foreign between the images of successive Vulkan workers");
    return 0;
}

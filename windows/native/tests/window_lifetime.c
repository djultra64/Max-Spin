/* Real Vulkan workers take turns in one persistent window, as the modes of the
 * game do. Until the next one has an image, the screen may show only the last
 * worker's, in a window and in fullscreen, or black if that worker left none.
 * First the same messages in the wrong order, late, or about nothing.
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

enum { WORKERS = 6, WITHOUT_PICTURE = 2, KILLED = 3, STUCK = 5, SAMPLES = 4096, MAX_IMAGES = 16, GAP_MS = 600,
       PROBES = 3, SKIPPED = 77 };
static const COLORREF colors[WORKERS] = {
    RGB(51, 51, 204), RGB(26, 179, 51), RGB(51, 153, 179), RGB(204, 102, 26), RGB(153, 26, 153),
    RGB(128, 128, 26)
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
static DWORD generation;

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

/* The renderer's part of the handover. */
static uint32_t *picture;
static int picture_side[2];
static const void *read_picture(uint64_t max_bytes, uint32_t *width, uint32_t *height)
{
    *width = (uint32_t)picture_side[0];
    *height = (uint32_t)picture_side[1];
    return (uint64_t)*width * *height * 4 <= max_bytes ? picture : NULL;
}
static const void *read_nothing(uint64_t max_bytes, uint32_t *width, uint32_t *height)
{
    (void)max_bytes; (void)width; (void)height;
    return NULL;
}
/* A driver that never comes back. */
static const void *read_forever(uint64_t max_bytes, uint32_t *width, uint32_t *height)
{
    (void)max_bytes; (void)width; (void)height;
    Sleep(INFINITE);
    return NULL;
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
    picture = malloc((size_t)bytes);
    CHECK(picture);
    picture_side[0] = width;
    picture_side[1] = height;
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
    const ULONGLONG asked = GetTickCount64();
    const int ended = topspin_windows_hold_image(number == STUCK ? read_forever :
        number == WITHOUT_PICTURE ? read_nothing : read_picture, "");
    CHECK(ended == (number != STUCK) && GetTickCount64() - asked < 2500);
    fflush(NULL);
    if (!ended) TerminateProcess(GetCurrentProcess(), 0);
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
static const int expected[] = {NONE, 0, 1, 2, NONE, 3, NONE, 4, 5, NONE};
static int shows(const COLORREF color[PROBES], unsigned state)
{
    for (unsigned i = 0; i < PROBES; i++)
        if (!near_color(color[i], expected[state] == NONE ? RGB(0, 0, 0) : color_at((unsigned)expected[state], i)))
            return 0;
    return 1;
}

static void pump(double time)
{
    for (double end = seconds() + time; seconds() < end; Sleep(5)) {
        MSG message;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
}

/* What the window's own surface holds, whatever is in front of it. */
static int painted(HWND owner, COLORREF color)
{
    RECT client;
    if (!GetClientRect(owner, &client)) return 0;
    HDC surface = GetDC(owner);
    const COLORREF found = GetPixel(surface, client.right / 2, client.bottom / 2);
    ReleaseDC(owner, surface);
    if (near_color(found, color)) return 1;
    fprintf(stderr, "painted #%06lx, not #%06lx (BGR)\n", found, color);
    return 0;
}

/* This process plays the worker as well. */
static SessionPicturePage *page;
static HANDLE offer(COLORREF color, UINT32 width, UINT32 height, DWORD bytes)
{
    HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, bytes, NULL);
    UINT32 *rows = section ? MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, bytes) : NULL;
    if (!rows) return NULL;
    for (DWORD i = 0; i < bytes / 4; i++)
        rows[i] = (UINT32)GetRValue(color) << 16 | (UINT32)GetGValue(color) << 8 | GetBValue(color);
    UnmapViewOfFile(rows);
    page->width = width;
    page->height = height;
    page->section = (uintptr_t)section;
    InterlockedExchange(&page->ready, (LONG)generation);
    return section;
}
static void next_worker(HWND owner, HANDLE process)
{
    session_picture_ended(owner);
    session_picture_started(process, ++generation);
}
static int hold_color(HWND owner, COLORREF color)
{
    HANDLE section = offer(color, 64, 32, 64 * 32 * 4);
    CHECK(section && SendMessageW(owner, MAXSPIN_PICTURE_HOLD, generation, 0) == 1);
    CloseHandle(section); /* The picture may not need it any more. */
    CHECK(painted(owner, color));
    return 0;
}

static int orderings(const wchar_t *program)
{
    const COLORREF black = RGB(0, 0, 0);
    HANDLE self = GetCurrentProcess();
    char inherited[32]; /* the CRT's copy of the environment is older */
    CHECK(GetEnvironmentVariableA(SESSION_PICTURE_PAGE, inherited, sizeof inherited));
    page = MapViewOfFile((HANDLE)(uintptr_t)strtoull(inherited, NULL, 10), FILE_MAP_READ | FILE_MAP_WRITE,
                         0, 0, sizeof *page);
    CHECK(page);
    HWND owner = CreateWindowExW(WS_EX_TOPMOST, L"MaxSpinWindowContract", L"Max Spin window contract",
        WS_CLIPCHILDREN | WS_POPUP, 50, 50, 640, 360, NULL, NULL, GetModuleHandleW(NULL), NULL);
    CHECK(owner);
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    pump(.1);
    CHECK(painted(owner, black));

    /* The next mode's timer, first with nothing wrong. */
    next_worker(owner, self);
    CHECK(!hold_color(owner, colors[0]));
    next_worker(owner, self);
    CHECK(painted(owner, colors[0]));
    SendMessageW(owner, MAXSPIN_PICTURE_SHOWN, generation, 0);
    CHECK(painted(owner, colors[0]));
    pump(.4);
    CHECK(painted(owner, black));

    /* SHOWN is posted and HOLD is sent, so a short mode's SHOWN can come last. */
    next_worker(owner, self);
    CHECK(PostMessageW(owner, MAXSPIN_PICTURE_SHOWN, generation, 0));
    CHECK(!hold_color(owner, colors[1]));
    pump(.4);
    CHECK(painted(owner, colors[1]));
    next_worker(owner, self);
    SendMessageW(owner, MAXSPIN_PICTURE_SHOWN, generation - 1, 0);
    pump(.4);
    CHECK(painted(owner, colors[1]));

    /* The timer for the old picture is in the queue when a new one comes. */
    SendMessageW(owner, MAXSPIN_PICTURE_SHOWN, generation, 0);
    CHECK(PostMessageW(owner, WM_TIMER, SESSION_PICTURE_TIMERS + 2, 0));
    Sleep(300);
    CHECK(!hold_color(owner, colors[2]));
    pump(.4);
    CHECK(painted(owner, colors[2]));
    next_worker(owner, self);
    SendMessageW(owner, MAXSPIN_PICTURE_SHOWN, generation, 0);
    SendMessageW(owner, WM_TIMER, SESSION_PICTURE_TIMERS + 2, 0);
    CHECK(painted(owner, colors[2]));
    SendMessageW(owner, WM_TIMER, SESSION_PICTURE_TIMERS + 3, 0); /* that was the right number */
    CHECK(painted(owner, black));

    /* Messages about nothing change nothing. */
    CHECK(!hold_color(owner, colors[3]));
    CHECK(!SendMessageW(owner, MAXSPIN_PICTURE_HOLD, generation, 0));
    next_worker(owner, self);
    HANDLE section = offer(colors[4], 64, 32, 64 * 32 * 4);
    CHECK(section && !SendMessageW(owner, MAXSPIN_PICTURE_HOLD, generation - 1, 0));
    CHECK(!SendMessageW(owner, MAXSPIN_PICTURE_HOLD, 0, 0));
    CHECK(painted(owner, colors[3]));
    session_picture_ended(owner);
    CHECK(!SendMessageW(owner, MAXSPIN_PICTURE_HOLD, generation, 0));
    CHECK(painted(owner, colors[3]));
    CloseHandle(section);

    /* A mode that covered the picture and then left nothing: SHOWN was lost. */
    session_picture_started(self, ++generation);
    InterlockedExchange(&page->shown, (LONG)generation);
    session_picture_ended(owner);
    CHECK(painted(owner, black));

    /* Offers that cannot be true, and a worker killed after its offer. Black,
     * and no handle or GDI object stays. The first round warms up. */
    STARTUPINFOW startup = {.cb = sizeof startup};
    PROCESS_INFORMATION killed;
    wchar_t command[33000];
    swprintf(command, 33000, L"\"%ls\" --end", program);
    CHECK(CreateProcessW(program, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &killed));
    CloseHandle(killed.hThread);
    CHECK(WaitForSingleObject(killed.hProcess, 30000) == WAIT_OBJECT_0);
    static const struct { UINT32 width, height; } sizes[] = {
        {0, 32}, {64, 0}, {64, 1025}, {0xffffffffu, 0xffffffffu}, {0x80000000u, 2}, {16385, 1}, {16384, 16384}};
    HANDLE event = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(event);
    DWORD handles = 0, objects = 0;
    for (unsigned round = 0; round < 20; round++) {
        for (unsigned i = 0; i < sizeof sizes / sizeof *sizes + 4; i++) {
            const unsigned known = sizeof sizes / sizeof *sizes;
            next_worker(owner, self);
            CHECK(!hold_color(owner, colors[round % 5]));
            next_worker(owner, i == known + 3 ? killed.hProcess : self);
            section = offer(colors[5], i < known ? sizes[i].width : 64, i < known ? sizes[i].height : 32, 64 * 1024 * 4);
            CHECK(section);
            if (i == known) page->section = 0;
            if (i == known + 1) page->section = (uintptr_t)event;
            if (i == known + 2) page->section = UINT64_MAX; /* a process, as Windows sees it */
            CHECK(!SendMessageW(owner, MAXSPIN_PICTURE_HOLD, generation, 0));
            CHECK(painted(owner, black));
            CHECK(CloseHandle(section) && !WaitForSingleObject(killed.hProcess, 0) && SetEvent(event));
        }
        const DWORD drawn = GetGuiResources(self, GR_GDIOBJECTS);
        DWORD open;
        CHECK(GetProcessHandleCount(self, &open));
        if (!round) handles = open, objects = drawn;
        if (round == 19) printf("HANDLES %lu then %lu, GDI objects %lu then %lu\n", handles, open, objects, drawn);
        CHECK(open <= handles && drawn <= objects);
    }
    session_picture_ended(owner);
    CloseHandle(event);
    CloseHandle(killed.hProcess);
    UnmapViewOfFile(page);
    DestroyWindow(owner);
    pump(.05);
    puts("PASS late, repeated and impossible messages about the picture");
    return 0;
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
        char number[16];
        snprintf(number, sizeof number, "%lu", ++generation);
        CHECK(SetEnvironmentVariableA(SESSION_PICTURE_GENERATION, number));
        CHECK(CreateProcessW(program, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
        CloseHandle(child.hThread);
        session_picture_started(child.hProcess, generation);
        for (;;) {
            DWORD result = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 30000, QS_ALLINPUT);
            if (result == WAIT_OBJECT_0) break;
            CHECK(result == WAIT_OBJECT_0 + 1);
            MSG message;
            while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        }
        ended[i] = seconds();
        session_picture_ended(owner);
        DWORD code;
        CHECK(GetExitCodeProcess(child.hProcess, &code) && code == (i == KILLED ? 7u : 0u));
        CloseHandle(child.hProcess);
        CHECK(IsWindow(owner) && IsWindowVisible(owner) && !IsIconic(owner) && created == 1 && !destroyed);
        CHECK(!focused || GetForegroundWindow() == owner);
        /* One kept picture each time, and nothing else that stays. */
        const DWORD objects = kept_objects();
        if (!i) bitmaps = objects;
        if (i == 1 || i == 4) if (objects > bitmaps) {
            printf("FAIL %lu GDI objects after worker %u, %lu after the first\n", objects, i, bitmaps);
            return 1;
        }
    }
    /* Nobody draws any more. */
    pump(.3);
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
    if (argc == 2 && !wcscmp(argv[1], L"--end")) return 0;
    maxspin_display_dpi();
    WNDCLASSW klass = {.lpfnWndProc = procedure, .hInstance = GetModuleHandleW(NULL),
                       .lpszClassName = L"MaxSpinWindowContract"};
    CHECK(RegisterClassW(&klass));
    wchar_t program[32768];
    CHECK(GetModuleFileNameW(NULL, program, 32768));
    int only = argc == 2 ? !wcscmp(argv[1], L"fullscreen") : -1;
    CHECK(session_picture_open());
    int result = orderings(program);
    if (!result && only != 1) result = session(program, 0);
    if (!result && only != 0) result = session(program, 1);
    session_picture_close();
    if (result) return result;
    puts("PASS one window, and nothing foreign between the images of successive Vulkan workers");
    return 0;
}

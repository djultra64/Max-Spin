/* Link-time WSI responses and real presentation on a hidden test window.
 * The real driver receives its supported modes and extents. Own work: djultra64. */
#include <vulkan/vulkan.h>
#include "pc_fixed_shaders.h"
#include "kernel/pc_between_options.h"
static struct {
    int active, minimized, report_only, acquisition, presentation, scripted_modes;
    unsigned chains, acquired, queued, clears, max_images, min_images;
    int reject_filter;
    unsigned filter_creates, linear;
    VkExtent2D actual;
    VkPresentModeKHR selected;
    unsigned images;
} resize_test;

#define WSI_WRAP(result, name, args) \
    VKAPI_ATTR result VKAPI_CALL __real_##name args; \
    VKAPI_ATTR result VKAPI_CALL __wrap_##name args
#include "vulkan_delivery.inc"
WSI_WRAP(VkResult, vkGetPhysicalDeviceSurfaceCapabilitiesKHR,
         (VkPhysicalDevice gpu, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *caps))
{
    if (resize_test.active && delivery.reject_caps) {
        --delivery.reject_caps;
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult r = __real_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, caps);
    if (resize_test.active && r == VK_SUCCESS) {
        resize_test.min_images = caps->minImageCount;
        resize_test.max_images = caps->maxImageCount;
        if (resize_test.report_only) caps->currentExtent = resize_test.actual;
    }
    return r;
}
WSI_WRAP(VkResult, vkGetPhysicalDeviceSurfacePresentModesKHR,
         (VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t *n, VkPresentModeKHR *modes))
{
    if (!resize_test.scripted_modes)
        return __real_vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface, n, modes);
    static const VkPresentModeKHR ordered[] = { VK_PRESENT_MODE_FIFO_KHR,
        VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR };
    unsigned count = resize_test.scripted_modes;
    if (modes && *n < count) return VK_INCOMPLETE;
    *n = count;
    if (modes) memcpy(modes, ordered, count * sizeof *modes);
    return VK_SUCCESS;
}
WSI_WRAP(VkResult, vkCreateSwapchainKHR,
         (VkDevice dev, const VkSwapchainCreateInfoKHR *info,
          const VkAllocationCallbacks *alloc, VkSwapchainKHR *swap))
{
    VkSwapchainCreateInfoKHR ci = *info;
    /* The artificial enumeration only tests the policy. Translate it to
     * guaranteed FIFO for the actual driver. All resizes use its own list. */
    if (resize_test.scripted_modes) ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkResult r = __real_vkCreateSwapchainKHR(dev, &ci, alloc, swap);
    if (r == VK_SUCCESS) {
        ++resize_test.chains;
        memset(delivery.images,0,sizeof delivery.images);
        resize_test.actual = info->imageExtent;
        resize_test.selected = info->presentMode;
        resize_test.images = info->minImageCount;
    }
    return r;
}
WSI_WRAP(VkResult, vkAcquireNextImageKHR,
         (VkDevice dev, VkSwapchainKHR swap, uint64_t timeout, VkSemaphore sem,
          VkFence fence, uint32_t *index))
{
    ++resize_test.acquired;
    VkResult r = __real_vkAcquireNextImageKHR(dev, swap, timeout, sem, fence, index);
    if (resize_test.active && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)) {
        delivery.index=*index;
        delivery.acquired=sem;
        return resize_test.acquisition ? VK_SUBOPTIMAL_KHR : VK_SUCCESS;
    }
    return r;
}
WSI_WRAP(VkResult, vkQueuePresentKHR, (VkQueue queue, const VkPresentInfoKHR *info))
{
    delivery.entered_ns=SDL_GetTicksNS();
    if(resize_test.active) {
        CHECK(info->swapchainCount==1 && info->pImageIndices[0]==delivery.index,
              "presented a different image than acquired");
        CHECK(delivery.queued==delivery.delivered+1,"present without corresponding submission");
        CHECK(delivery.expect_host ? !info->waitSemaphoreCount :
              info->waitSemaphoreCount==1 && info->pWaitSemaphores[0]==delivery.ready,
              "present lacks the submission signal for this image");
        ++delivery.delivered;
        if(delivery.reject_present) {
            delivery.reject_present=0;
            delivery.reject_caps=2; /* the next frame's retry must fail too */
            return VK_ERROR_OUT_OF_HOST_MEMORY; /* request not enqueued, semaphore unconsumed */
        }
    }
    VkResult r = __real_vkQueuePresentKHR(queue, info);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        ++resize_test.queued;
        if (resize_test.active) return resize_test.presentation ? VK_SUBOPTIMAL_KHR : VK_SUCCESS;
    }
    return r;
}
WSI_WRAP(void, vkCmdClearColorImage,
         (VkCommandBuffer cmd, VkImage image, VkImageLayout layout, const VkClearColorValue *color,
          uint32_t count, const VkImageSubresourceRange *range))
{
    if (resize_test.active) ++resize_test.clears;
    __real_vkCmdClearColorImage(cmd, image, layout, color, count, range);
}
/* Fail only the first allocation of the output-sized area filter. Other
 * framebuffers and all blits belong to the real driver. */
WSI_WRAP(VkResult, vkCreateFramebuffer,
         (VkDevice dev, const VkFramebufferCreateInfo *info, const VkAllocationCallbacks *alloc, VkFramebuffer *fb))
{
    if (resize_test.reject_filter && info->attachmentCount == 1 && info->width == resize_test.actual.width &&
        info->height == resize_test.actual.height && !resize_test.filter_creates++)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return __real_vkCreateFramebuffer(dev, info, alloc, fb);
}
WSI_WRAP(void, vkCmdBlitImage,
         (VkCommandBuffer cmd, VkImage from, VkImageLayout src, VkImage to, VkImageLayout dst, uint32_t count,
          const VkImageBlit *regions, VkFilter filter))
{
    if (resize_test.reject_filter && count == 1 && filter == VK_FILTER_LINEAR &&
        regions[0].srcOffsets[1].x == 2560 && regions[0].srcOffsets[1].y == 1440 &&
        regions[0].dstOffsets[1].x == (int32_t)resize_test.actual.width &&
        regions[0].dstOffsets[1].y == (int32_t)resize_test.actual.height) ++resize_test.linear;
    __real_vkCmdBlitImage(cmd, from, src, to, dst, count, regions, filter);
}
#undef WSI_WRAP

static void change_size(int *w, int *h, void *window)
{
    drawable_size(w, h, window);
    if (resize_test.minimized) *w = *h = 0;
    else if (resize_test.report_only) *w += 7;
}

static void present_visible(void)
{
    static uint64_t id = 100;
    unsigned before = resize_test.queued;
    for (int i = 0; i < 12 && resize_test.queued == before; i++) {
        SDL_PumpEvents();
        clear(GREEN, NULL);
        PcVkFrame frame;
        pc_vk_identify_present(++id);
        PcVkResult result = pc_vk_present(&frame);
        PcVkResult receipt;
        CHECK(pc_vk_title_result(id, &receipt) && receipt == result && !pc_vk_title_result(id - 1, &receipt),
              "wrong title receipt");
        CHECK((pc_vk_title_queued_ns() != PC_VK_NS_UNKNOWN) == (result == PC_VK_QUEUED),
              "wrong queue time for title result %d", result);
        CHECK(result == (resize_test.queued == before ? PC_VK_SKIPPED : PC_VK_QUEUED),
              "queue receipt disagrees with the Vulkan driver");
    }
    CHECK(resize_test.queued > before, "no image reached the presentation queue");
}

static SDL_Window *change_window(int host_wait)
{
    env_set("RECOMP_HEADLESS", "");
    env_set("RECOMP_WINDOW_SHOT", "");
    env_set("RECOMP_PRESENT_HOST_WAIT", host_wait ? "1" : "");
    if (!SDL_Init(SDL_INIT_VIDEO)) return NULL;
    SDL_Window *window = SDL_CreateWindow("Synthetic presentation changes", 320, 180,
        SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (!window || !SDL_SyncWindow(window)) return NULL;
    D3D8VkHost host = {0};
    host.instance_extensions = SDL_Vulkan_GetInstanceExtensions(&host.instance_extension_count);
    host.create_surface = make_surface;
    host.drawable_size = change_size;
    host.user = window;
    d3d8_vk_set_host(&host);
    d3d8_present_enable_scaling(1);
    d3d8_present_set_aspect(1, 16, 9);
    return window;
}

/* Actual presentation mode and signals. Report display rates to the window
 * owner without changing the user's desktop. Clock and rate changes preserve
 * an original. A hidden or resized target makes its image available for reuse. */
static int window_kept(void)
{
    SDL_Window *window = change_window(0);
    if (!window) return 2;
    pc_vk_between_pairs(pc_between_options("1", NULL).replays);
    if (!start_device(&modes[0])) return 2;
    uint64_t id = 1;
    clear(GREEN, NULL);
    pc_vk_identify_present(id);
    if (pc_vk_present(NULL) != PC_VK_QUEUED) return 2;
    if (!pc_vk_can_keep()) {
        fprintf(stderr, "Window cannot hold an original (%s)\n", pc_vk_between_off() ? pc_vk_between_off() : "images");
        return 77;
    }
    CHECK(resize_test.chains == 1 && resize_test.images >= 4, "initial request %u images in %u chains",
          resize_test.images, resize_test.chains);
    static const struct { uint32_t num, den; int limited; } rates[] = {
        { 24000, 1001, 1 }, { 30000, 1001, 1 }, { 30, 1, 1 }, { 50, 1, 1 },
        { 55, 1, 1 }, { 60000, 1001, 0 }, { 60, 1, 0 }, { 75, 1, 0 },
        { 90, 1, 0 }, { 120, 1, 0 }, { 0, 1, 0 }, { 1, 0, 0 },
        { UINT32_MAX, UINT32_MAX, 1 }, { UINT32_MAX, 70000000, 0 }
    };
    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; ++i) {
        pc_vk_display_mode(rates[i].num, rates[i].den, 0);
        CHECK((!pc_vk_can_keep()) == rates[i].limited && (pc_vk_between_off() != NULL) == rates[i].limited,
              "eligibility at %u/%u Hz", rates[i].num, rates[i].den);
    }
    enum { CLOCK_CHANGE, RATE_CHANGE, HIDDEN, MINIMIZED, RESIZED };
    for (unsigned action = CLOCK_CHANGE; action <= RESIZED; ++action) {
        const uint64_t due = SDL_GetTicksNS() + 16666667u;
        clear(RED, NULL);
        pc_vk_identify_present(++id);
        pc_vk_between_keep(due);
        if (pc_vk_present(NULL) != PC_VK_KEPT || pc_vk_later_due() != due) return 1;
        const unsigned acquired = resize_test.acquired, queued = resize_test.queued;
        if (action == CLOCK_CHANGE) pc_vk_display_changed();
        if (action == RATE_CHANGE) {
            pc_vk_display_mode(50, 1, 0);
            pc_vk_display_changed();  /* the chain's clock invalidation must not forget the rate */
            CHECK(!pc_vk_can_keep() && pc_vk_between_off(), "still offering a pair at 50 Hz");
        }
        if (action == HIDDEN) pc_vk_display_visible(0);
        resize_test.minimized = action == MINIMIZED;
        resize_test.report_only = action == RESIZED;
        const int show = action == CLOCK_CHANGE || action == RATE_CHANGE;
        CHECK(pc_vk_show_later() == (show ? 1 : -1), "outcome after change %u", action);
        CHECK(!pc_vk_later_due() && !pc_vk_show_later(), "duplicate presentation");
        PcVkKept out;
        CHECK(pc_vk_kept_outcome(&out) && out.present_id == id && out.due_ns == due &&
              out.result == (show ? PC_VK_QUEUED : PC_VK_SKIPPED) && (out.queued_ns != PC_VK_NS_UNKNOWN) == show,
              "receipt after change %u", action);
        CHECK(!pc_vk_kept_outcome(&out) && resize_test.queued == queued + show, "duplicate or stale receipt");
        if (action == RATE_CHANGE) {
            pc_vk_display_mode(60000, 1001, 0);
            CHECK(pc_vk_can_keep() && !pc_vk_between_off(), "blocked after return to 59.94 Hz");
        }
        if (show) continue;
        pc_vk_display_visible(1);
        resize_test.minimized = resize_test.report_only = 0;
        clear(GREEN, NULL);
        pc_vk_identify_present(++id);
        CHECK(pc_vk_present(NULL) == PC_VK_QUEUED && resize_test.queued == queued + 1 &&
              resize_test.acquired == acquired, "did not reuse the dropped image after change %u", action);
    }
    /* The final red original was queued later than its callback, over a
     * green frame. The handoff must copy that exact source and extent. */
    clear(RED, NULL);
    pc_vk_identify_present(++id);
    pc_vk_between_keep(SDL_GetTicksNS() + 16666667u);
    CHECK(pc_vk_present(NULL) == PC_VK_KEPT && pc_vk_show_later() == 1, "last original not queued");
    pc_vk_shutdown();
    uint32_t width = 0, height = 0;
    const uint64_t bytes = (uint64_t)resize_test.actual.width * resize_test.actual.height * 4u;
    CHECK(bytes && !pc_vk_last_picture(bytes - 1, &width, &height), "accepted a short handoff");
    const uint8_t *last = pc_vk_last_picture(bytes, &width, &height);
    CHECK(last && width == resize_test.actual.width && height == resize_test.actual.height,
          "wrong final extent %u x %u",width,height);
    if (last && width && height) {
        const uint8_t *centre = last + 4*((size_t)(height/2)*width + width/2);
        CHECK(centre[2] > 200 && centre[1] < 40 && centre[0] < 40, "last original was not red");
        printf("last original: %u x %u, BGR %u %u %u\n",width,height,centre[0],centre[1],centre[2]);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    printf("kept originals: %u chains, %u acquires, %u queued, %u checks failed\n",
           resize_test.chains, resize_test.acquired, resize_test.queued, failures);
    return failures != 0;
}

static int filter_bank(uint32_t id, int light, const float **bank)
{
    static const float middle[192 * 4] = {0};
    if (light || id != 1) return 0;
    *bank = middle;
    return 1;
}

/* Both ways of showing a picture in between must use the same fallback
 * as the original. The test makes its own small, hidden SDL window. */
static int window_filter(void)
{
    SDL_Window *window = change_window(0);
    if (!window) return 2;
    pc_vk_between_pairs(1);
    if (!start_device(&modes[3])) return 2;
    static const char shader[] = VS_OUT_DECL
        "cbuffer C : register(b1) { float4 c[192]; };\n"
        "VS_OUT main(float4 p : ATTR0) { VS_OUT o = (VS_OUT)0;\n"
        "o.pos = float4(p.xy + c[97].xy, 0.25, 1); o.diffuse = float4(1,0,0,1); return o; }";
    static const float right[192 * 4] = { [97 * 4] = 0.5f };
    static const float vertices[] = {-0.2f,-0.2f,0,1, 0.2f,-0.2f,0,1, 0,0.2f,0,1};
    static const uint16_t indices[] = {0,1,2};
    PcVkMesh mesh = {PC_VK_TRIANGLES, 0xA5510020, 1, shader, right, 1, 1, {1,1}, vertices, 3, indices, 3, 1, NULL};
    D3D8VkTarget target = surface(0x80100000u, 640, 480, 0);
    target.zeta = 0x80500000u;
    target.zeta_pitch = target.color_pitch;
    pc_vk_keep_draws(1);
    for (unsigned id = 1; id <= 4; ++id) {
        CHECK(d3d8_vk_rt_select(&target) == 1, "target");
        device->lpVtbl->Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                              0xFF00FF00u, 1.0f, 0);
        mesh.constant_revision = id;
        CHECK(pc_vk_draw_mesh(&mesh) == PC_VK_MESH_DRAWN, "triangle");
        pc_vk_stage_display(target.color);
        pc_vk_finish_draws();
        if (id >= 3) {
            PcVkBetweenCost cost;
            CHECK(pc_vk_draw_between(filter_bank, 0, &cost) == PC_VK_BETWEEN_DRAWN,
                  "%u: draw refused: %s", id, pc_vk_between_refusal());
            if (id == 3) {
                pc_vk_identify_between(id - 1);
                CHECK(pc_vk_present_between(NULL) == PC_VK_QUEUED, "standalone: %s", pc_vk_between_refusal());
            } else pc_vk_between_keep(SDL_GetTicksNS() + 16666667u);
        }
        resize_test.reject_filter = 1;
        pc_vk_identify_present(id);
        CHECK(pc_vk_select_display(target.color) == 1, "original");
        const PcVkResult result = pc_vk_present(NULL);
        if (id == 4) {
            CHECK(result == PC_VK_KEPT && pc_vk_between_took(), "paired: %s", pc_vk_between_refusal());
            CHECK(pc_vk_show_later() == 1, "original after the pair");
        } else CHECK(result == PC_VK_QUEUED, "original %u", id);
        if (id == 1 && !pc_vk_can_keep()) {
            fprintf(stderr, "Window cannot hold an original\n");
            return 77;
        }
    }
    CHECK(resize_test.filter_creates == 1, "area framebuffer attempted %u times", resize_test.filter_creates);
    CHECK(resize_test.linear == 6 && resize_test.queued == 6, "expected four originals and two intermediates");
    pc_vk_shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    printf("filter recovery: %u creation attempts, %u linear blits, %u queued, %u checks failed\n",
           resize_test.filter_creates, resize_test.linear, resize_test.queued, failures);
    return failures != 0;
}

static int window_changes(int init_loss, int host_wait)
{
    SDL_Window *window = change_window(host_wait);
    if (!window) return 2;
    resize_test.active = 1;
    resize_test.scripted_modes = 3;
    if (init_loss) {
        delivery.lose_device=1;
        delivery.reject_semaphore=1;
        env_set("RECOMP_SHADER_CACHE", "0");
        CHECK(!pc_vk_open_canvas(1280,720), "device loss during setup reported success");
        CHECK(resize_test.chains==1 && !delivery.reject_semaphore && !pc_vk_ready(),
              "did not exercise fatal window signal creation");
        CHECK(!pc_vk_open_canvas(1280,720) && !xbox_GetD3DDevice() && !resize_test.acquired,
              "lost device exposed or reset");
        return failures != 0;
    }
    if (!start_device(&modes[0])) return 2;
    if(host_wait) {
        delivery.expect_host=1;
        present_visible();
        present_visible();
        CHECK(delivery.waited==2 && delivery.delivered==2 && delivery.early==2 &&
              !delivery.semaphores,"forced host wait did not select the synchronous path");
        return failures != 0;
    }
    present_visible();
    CHECK(resize_test.selected == VK_PRESENT_MODE_MAILBOX_KHR, "mode depended on enumeration order");
    unsigned count = resize_test.min_images < 3 ? 3 : resize_test.min_images;
    if (resize_test.max_images && count > resize_test.max_images) count = resize_test.max_images;
    CHECK(resize_test.images == count, "mailbox images %u need %u", resize_test.images, count);
    unsigned before = resize_test.clears;
    present_visible();
    CHECK(resize_test.clears == before, "redundant clear before full blit");
    resize_test.scripted_modes = 2;
    before = resize_test.chains;
    resize_test.report_only = 1;
    for (int i = 0; i < 4; ++i) present_visible();
    CHECK(resize_test.chains == before + 1, "unexpected refresh count when caps constrain extent");
    CHECK(resize_test.selected == VK_PRESENT_MODE_IMMEDIATE_KHR, "missing immediate fallback");
    resize_test.scripted_modes = 1;
    resize_test.report_only = 0;
    present_visible();
    CHECK(resize_test.selected == VK_PRESENT_MODE_FIFO_KHR, "missing FIFO fallback");
    resize_test.scripted_modes = 0;
    before = resize_test.acquired;
    resize_test.minimized = 1;
    for (int i = 0; i < 3; ++i) {
        PcVkFrame frame;
        clear(BLUE, NULL);
        pc_vk_identify_present(2000u + i);
        CHECK(pc_vk_present(&frame) == PC_VK_SKIPPED && frame.result == PC_VK_SKIPPED,
              "a minimized frame counted toward presented FPS");
        PcVkResult missed;
        CHECK(pc_vk_title_result(2000u + i, &missed) && missed == PC_VK_SKIPPED &&
              pc_vk_title_queued_ns() == PC_VK_NS_UNKNOWN, "lost the minimized title receipt");
    }
    CHECK(resize_test.acquired == before, "acquired with zero drawable");
    resize_test.minimized = 0;
    present_visible();
    before = resize_test.chains;
    resize_test.acquisition = 1;
    for (int i = 0; i < 3; ++i) present_visible();
    CHECK(resize_test.chains == before + 1, "acquire-only suboptimal did not trigger exactly one refresh");
    resize_test.acquisition = 0;
    present_visible();
    before = resize_test.chains;
    resize_test.presentation = 1;
    for (int i = 0; i < 4; ++i) present_visible();
    CHECK(resize_test.chains == before + 1, "persistent suboptimal re-created the chain each frame");
    resize_test.presentation = 0;
    const int sizes[][2] = { {480,270}, {321,300}, {2560,1440}, {640,360} };
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        int w = sizes[i][0], h = sizes[i][1];
        if (!SDL_SetWindowSize(window, w, h) || !SDL_SyncWindow(window)) return 2;
        SDL_PumpEvents();
        present_visible();
        CHECK(resize_test.actual.width == (unsigned)w && resize_test.actual.height == (unsigned)h,
              "wanted %dx%d, got %ux%u", w, h, resize_test.actual.width, resize_test.actual.height);
        before = resize_test.clears;
        present_visible();
        CHECK(resize_test.clears - before == (w * 9 != h * 16),
              "border clear mismatch at %dx%d", w, h);
    }
    /* A failed present followed by two failed refreshes must never resume the
     * old chain. Its image was acquired but its wait was not consumed. */
    before=resize_test.chains;
    delivery.reject_present=1;
    present_visible();
    CHECK(!delivery.reject_present && !delivery.reject_caps && resize_test.chains==before+1,
          "failed presentation reused a retired or stranded image");
    /* If per-image synchronization runs out of memory, keep the window
     * functional with a host wait and release partial allocations. */
    delivery.reject_semaphore=resize_test.images>1 ? 2 : 1;
    resize_test.presentation=1;
    present_visible();
    resize_test.presentation=0;
    CHECK(!delivery.reject_semaphore && delivery.semaphores && delivery.freed==delivery.semaphores,
          "present semaphore allocation or cleanup mismatch");
    delivery.expect_host=1;
    present_visible();
    CHECK(delivery.waited==delivery.queued && delivery.waited==delivery.delivered &&
          delivery.early==1, "each submission needs one fence, only fallback waits early");
    printf("presentation submission: %u deliveries, %u waits, %u host fallbacks, %u freed signals\n",
           delivery.delivered,delivery.waited,delivery.early,delivery.freed);
    printf("window changes: %u chains, %u acquires, %u queued, %u checks failed\n",
           resize_test.chains, resize_test.acquired, resize_test.queued, failures);
    return failures != 0;
}

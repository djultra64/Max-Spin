/* A picture between two of the title's, from the draws of the newer one.
 * Own work: djultra64.
 *
 * The commands that drew into the displayed target are recorded once more,
 * into a color and a depth image that belong only to this file. They are a
 * submission of their own, after the title's picture and before its slot is
 * used again: pipelines, vertices, textures and descriptor sets are still
 * alive. Only the offset of the vertex constants changes. Nothing the title
 * can read back is written. */

static struct {
    VkImage color, depth;
    VkDeviceMemory color_mem, depth_mem;
    VkImageView color_view, depth_view;
    VkFramebuffer fb;
    VkDeviceSize charge;                /* counted with the render targets */
    uint32_t w, h;
    VkFormat format;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;                      /* never pending outside pc_vk_draw_between */
    uint32_t share;                     /* GPU time expected for 256 of the title's picture */
    unsigned idle;                      /* pictures since the draws were last kept */
    int failed;
    const char *refusal;
} between = { .share = 256 };

const char *pc_vk_between_refusal(void) { return between.refusal ? between.refusal : "none"; }

static void between_drop(void)
{
    if (between.fb) vkDestroyFramebuffer(vk.dev, between.fb, NULL);
    if (between.color) rt_image_destroy(between.color, between.color_mem, between.color_view);
    if (between.depth) rt_image_destroy(between.depth, between.depth_mem, between.depth_view);
    between.fb = VK_NULL_HANDLE;
    between.color = between.depth = VK_NULL_HANDLE;
    rt_gpu_bytes -= between.charge;
    between.charge = 0;
}

/* The images are as large as the canvas. They go two seconds after the last
 * picture that could need them, so that live play has its memory back. */
void pc_vk_keep_draws(int keep)
{
    kept.wanted = keep != 0;
    if (keep) between.idle = 0;
    else if (between.fb && ++between.idle == 120) {
        frame_drain();
        if (!vk.device_failed) between_drop();
    }
}

static int between_images(const RtColor *c)
{
    if (between.fb && between.w == c->raster_width && between.h == c->raster_height &&
        between.format == c->color_format) return 1;
    if (between.failed) return 0;
    if (between.fb) {
        /* Its last use may still be in flight. */
        frame_drain();
        if (vk.device_failed) return 0;
        between_drop();
    }
    between.w = c->raster_width;
    between.h = c->raster_height;
    between.format = c->color_format;
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkDeviceSize color = 0, depth = 0;
    if (!image_make_layers_budget(between.w, between.h, 1, 1, 0, between.format, RT_COLOR_USAGE,
                                  VK_IMAGE_ASPECT_COLOR_BIT, &between.color, &between.color_mem,
                                  &between.color_view, rt_available(), &color) ||
        !image_make_layers_budget(between.w, between.h, 1, 1, 0, vk.depth_fmt, RT_DEPTH_USAGE,
                                  VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, &between.depth,
                                  &between.depth_mem, &between.depth_view,
                                  rt_available() > color ? rt_available() - color : 0, &depth)) {
        between.failed = 1;
    } else {
        const VkImageView views[2] = { between.color_view, between.depth_view };
        fi.renderPass = c->pass;
        fi.attachmentCount = 2;
        fi.pAttachments = views;
        fi.width = between.w;
        fi.height = between.h;
        fi.layers = 1;
        between.failed = vkCreateFramebuffer(vk.dev, &fi, NULL, &between.fb) != VK_SUCCESS;
        between.charge = color + depth;
        rt_gpu_bytes += between.charge;
        rt_note_peak();
    }
    if (between.failed) {
        between_drop();
        LOG("[BETWEEN] no room for %ux%u, only the title's pictures are shown", between.w, between.h);
    }
    return !between.failed;
}

static PcVkBetweenResult between_refuse(const char *why)
{
    between.refusal = why;
    return PC_VK_BETWEEN_REFUSED;
}

/* Every pass into the target, and whether the first one starts empty: the
 * whole depth is cleared before the first draw, or -1. `empty`: the color as
 * well. */
static int between_usable(const RtColor *c, unsigned *sets, int *empty)
{
    int inside = 0, passes = 0, cleared = 0, drawn = 0;
    *sets = 0;
    *empty = 0;
    for (size_t i = 0; i < kept.end; ++i) {
        const HeldCommand *k = &kept.list[i];
        if (k->kind == HELD_PASS) {
            inside = k->u.pass.fb == c->fb;
            passes += inside;
        } else if (k->kind == HELD_PASS_END) inside = 0;
        else if (!inside) continue;
        else if (k->kind == HELD_CLEAR) {
            const VkRect2D *r = &k->u.clear.rect.rect;
            if (r->offset.x > 0 || r->offset.y > 0 || r->extent.width < c->raster_width ||
                r->extent.height < c->raster_height) continue;
            for (uint32_t a = 0; a < k->u.clear.count; ++a) cleared |= (int)k->u.clear.att[a].aspectMask;
        } else if (k->kind == HELD_SET) *sets += k->u.set.id != 0;
        else if (k->kind == HELD_DRAW || k->kind == HELD_DRAW_INDEXED) {
            if (!(cleared & VK_IMAGE_ASPECT_DEPTH_BIT)) return -1;
            if (!drawn++) *empty = (cleared & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
        }
    }
    return passes && *sets;
}

/* What of the title's picture stops a second one, or NULL. */
static const char *between_against(const RtColor *c, unsigned *sets, int *empty)
{
    if (!vk.ready || vk.device_failed || !vk.frame_open || !rt_display_resolved || !c || !c->depth || c->depth_only)
        return "no picture";
    if (sn_enabled || vsj_backend_enabled()) return "observers";
    if (kept.broken) return kept.broken;
    if (!kept.on || held.active) return "incomplete list";
    const int usable = between_usable(c, sets, empty);
    if (usable <= 0) return usable ? "depth not cleared" : "no draws";
    if (vk.work->ubo.at + (VkDeviceSize)*sets * (192 * 16 + vk.ubo_align) > vk.work->ubo.size)
        return "no constant space";
    /* A surface drawn again after a draw had sampled it no longer holds what
     * that draw showed. */
    for (unsigned i = 0; i < rt_color_n; ++i)
        if (rt_colors[i]->sampled == vk.frame && rt_colors[i]->sampled_state != rt_colors[i]->life.written)
            return "surface reused";
    for (unsigned i = 0; i < rt_depth_n; ++i)
        if (rt_depths[i]->sampled == vk.frame && rt_depths[i]->sampled_state != rt_depths[i]->life.written)
            return "depth reused";
    return NULL;
}

void pc_vk_between_log(int on) { seen.wanted = on; }

/* Each surface that was drawn into after a draw had sampled it, with its runs:
 * d draws into it, s and o draws that sample it in the displayed surface and in
 * another one. Kind: c color, z depth, f copy of the drawn surface, p packed
 * depth. */
const char *pc_vk_between_check(char *surfaces, uint32_t size)
{
    unsigned sets, used = 0;
    int empty;
    if (!size) return "no space";
    *surfaces = 0;
    for (unsigned i = 0; i < seen.n && used + 80 < size; ++i) {
        unsigned first = 0, uses = 0, again = 0;
        while (seen.run[first].img != seen.run[i].img) ++first;
        if (first != i) continue;
        for (unsigned j = i; j < seen.n; ++j) {
            if (seen.run[j].img != seen.run[i].img) continue;
            again += uses && seen.run[j].what == SEEN_INTO;
            uses += seen.run[j].what != SEEN_INTO;
        }
        if (!again && !(uses > 1 && seen.run[i].depth > 1)) continue;
        used += (unsigned)snprintf(surfaces + used, size - used, "%s%c%08x:%ux%u:", used ? "," : "",
                                   "czfp"[seen.run[i].depth & 3], seen.run[i].addr, seen.run[i].w, seen.run[i].h);
        for (unsigned j = i; j < seen.n && used + 16 < size; ++j)
            if (seen.run[j].img == seen.run[i].img)
                used += (unsigned)snprintf(surfaces + used, size - used, "%c%u", "dso"[seen.run[j].what],
                                           seen.run[j].count);
    }
    const char *why = between_against(rt_presented, &sets, &empty);
    return why ? why : "ok";
}

/* Its commands, and a fence of its own. */
static int between_commands(void)
{
    const VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                         .queueFamilyIndex = vk.qfam };
    const VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    if (between.fence) return 1;
    if (!between.pool && vkCreateCommandPool(vk.dev, &pi, NULL, &between.pool) != VK_SUCCESS) {
        between.pool = VK_NULL_HANDLE;
        return 0;
    }
    const VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = between.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    if (!between.cmd && vkAllocateCommandBuffers(vk.dev, &ai, &between.cmd) != VK_SUCCESS) {
        between.cmd = VK_NULL_HANDLE;
        return 0;
    }
    if (vkCreateFence(vk.dev, &fi, NULL, &between.fence) != VK_SUCCESS) between.fence = VK_NULL_HANDLE;
    return between.fence != VK_NULL_HANDLE;
}

/* The draws once more, into vk.cmd. How many got another bank. */
static unsigned between_record(const RtColor *c, int empty, PcVkBetweenBank bank)
{
    const VkImageAspectFlags za = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    unsigned moved = 0;
    /* After everything of the title's picture, which is another submission. */
    const VkMemoryBarrier after = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 1, &after, 0, NULL, 0, NULL);
    if (empty) {
        image_layout(vk.cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    } else {
        /* What the draws leave uncovered shows the title's picture, not the
         * remains of an older one. */
        image_layout(vk.cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(c->tex.img, between.color, VK_IMAGE_ASPECT_COLOR_BIT, between.w, between.h);
        image_layout(vk.cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    image_layout(vk.cmd, between.depth, za, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    int inside = 0, again = 0;
    uint32_t place = 0;
    for (size_t i = 0; i < kept.end; ++i) {
        HeldCommand k = kept.list[i];
        switch (k.kind) {
        case HELD_PASS:
            inside = k.u.pass.fb == c->fb;
            if (!inside) continue;
            if (again++) {
                VkMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                b.dstAccessMask = b.srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                  VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
                vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,
                                     0, 1, &b, 0, NULL, 0, NULL);
            }
            k.u.pass.fb = between.fb;
            break;
        case HELD_SET: {
            if (!inside) continue;
            const float *rows = NULL;
            const int how = k.u.set.id ? bank(k.u.set.id, &rows) : 0;
            if (how == 1 && rows) {
                const VkDeviceSize at = ring_take(&vk.work->ubo, 192 * 16, vk.ubo_align);
                memcpy(vk.work->ubo.map + at, rows, 192 * 16);
                place = (uint32_t)at;
            }
            if (how && place) {
                k.u.set.offsets[1] = place;
                ++moved;
            }
            break;
        }
        case HELD_COPY: case HELD_BLIT: case HELD_CLEAR_COLOR: case HELD_CLEAR_DEPTH:
        case HELD_MEMORY_BARRIER: case HELD_IMAGE_BARRIER: case HELD_TIMESTAMP:
            continue;
        default:
            if (!inside) continue;
        }
        held_record(&k);
        if (k.kind == HELD_PASS_END) inside = 0;
    }

    /* The way of rt_present_copy, from the second picture. */
    image_layout(vk.cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(vk.cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (between.w == vk.tw && between.h == vk.th && between.format == VK_FORMAT_R8G8B8A8_UNORM) {
        rt_copy(between.color, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, vk.tw, vk.th);
    } else {
        VkImageBlit b = {0};
        b.srcSubresource.aspectMask = b.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        b.srcSubresource.layerCount = b.dstSubresource.layerCount = 1;
        b.srcOffsets[1] = (VkOffset3D){ (int32_t)between.w, (int32_t)between.h, 1 };
        b.dstOffsets[1] = (VkOffset3D){ (int32_t)vk.tw, (int32_t)vk.th, 1 };
        put_blit(between.color, vk.color, &b);
    }
    image_layout(vk.cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    return moved;
}

/* GPU time of the title's picture, whose fence has signaled. Its slot is not
 * retired here: the second picture still uses what belongs to it. */
static uint64_t between_title_ns(const FrameSlot *slot)
{
    uint64_t at[GPU_QUERIES], total, stage[PC_VK_GPU_STAGES];
    const uint64_t now = clock_ns();
    if (slot->stamped &&
        vkGetQueryPoolResults(vk.dev, slot->queries, 0, GPU_STAMPS + 2u * slot->spans, sizeof at, at,
                              sizeof at[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
        gpu_slot_times(slot, at, now, &total, stage)) return total;
    return now - slot->submitted_ns;    /* with the wait: never too short */
}

/* 1 submitted, 0 not. Shutdown waits for this fence like for the others. */
static int between_submit(void)
{
    const VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                              .pCommandBuffers = &between.cmd };
    pthread_mutex_lock(&submit_lock);
    if (submit_closed || pc_vk_stopping()) {
        pthread_mutex_unlock(&submit_lock);
        return 0;
    }
    VkResult result = vkResetFences(vk.dev, 1, &between.fence);
    if (result == VK_SUCCESS) result = vkQueueSubmit(vk.queue, 1, &si, between.fence);
    if (result == VK_SUCCESS) submit_fences[FRAME_SLOTS] = between.fence;
    pthread_mutex_unlock(&submit_lock);
    return device_ok(result, "submit the second picture");
}

/* The title's picture is submitted first, on its own. While the GPU draws it,
 * the second one is recorded. Then the time that the first one really took
 * tells whether the second can be ready in time. If not, it is not submitted
 * and nothing of it is left to wait for. */
PcVkBetweenResult pc_vk_draw_between(PcVkBetweenBank bank, uint64_t latest_ns, PcVkBetweenCost *cost)
{
    RtColor *c = rt_presented;
    unsigned sets, moved;
    int empty;
    *cost = (PcVkBetweenCost){ PC_VK_NS_UNKNOWN, PC_VK_NS_UNKNOWN };
    const char *against = between_against(c, &sets, &empty);
    if (against) return between_refuse(against);
    if (!between_images(c) || !between_commands()) return between_refuse("no memory");
    kept.on = 0;
    pass_end();
    /* Part of the title's submission: the layouts hold with and without a
     * second picture. */
    for (unsigned i = 0; i < rt_color_n; ++i)
        if (rt_colors[i]->sampled == vk.frame && rt_colors[i] != c)
            rt_layout(rt_colors[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for (unsigned i = 0; i < rt_depth_n; ++i)
        if (rt_depths[i]->sampled == vk.frame && rt_depths[i] != c->depth)
            rt_depth_layout(rt_depths[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (!empty) rt_layout(c, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    FrameSlot *slot = vk.work;
    frame_enqueue(VK_NULL_HANDLE, VK_NULL_HANDLE);
    if (vk.device_failed || !slot->serial) return between_refuse("title's picture not submitted");
    const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                          .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (!device_ok(vkResetCommandPool(vk.dev, between.pool, 0), "reset second picture") ||
        !device_ok(vkBeginCommandBuffer(between.cmd, &bi), "begin second picture"))
        return between_refuse("commands");
    const VkCommandBuffer title = vk.cmd;
    vk.cmd = between.cmd;
    moved = between_record(c, empty, bank);
    vk.cmd = title;
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;
    if (!device_ok(vkEndCommandBuffer(between.cmd), "end second picture") ||
        !device_ok(vkWaitForFences(vk.dev, 1, &slot->fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                   "wait for the title's picture")) return between_refuse("commands");
    cost->title_ns = between_title_ns(slot);
    if (!moved) return between_refuse("nothing moved");

    /* Half a millisecond for the submission and the wake-up. */
    const uint64_t begun = clock_ns();
    if (latest_ns && begun + cost->title_ns * between.share / 256u + 500000u > latest_ns) {
        between_refuse("no time left");
        return PC_VK_BETWEEN_NO_TIME;
    }
    if (!between_submit()) return between_refuse("commands");
    const int finished = device_ok(vkWaitForFences(vk.dev, 1, &between.fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                                   "wait for the second picture");
    pthread_mutex_lock(&submit_lock);
    submit_fences[FRAME_SLOTS] = VK_NULL_HANDLE;
    pthread_mutex_unlock(&submit_lock);
    if (!finished) return between_refuse("commands");
    const uint64_t done = clock_ns();
    cost->second_ns = done - begun;
    /* Its time for 256 of the title's. Rises at once, falls slowly. */
    const uint64_t share = cost->second_ns * 256u / (cost->title_ns ? cost->title_ns : 1u);
    const uint32_t bounded = share < 64u ? 64u : share > 1024u ? 1024u : (uint32_t)share;
    between.share = bounded > between.share ? bounded : (between.share * 7u + bounded) / 8u;
    kept.canvas = 1;
    if (latest_ns && done > latest_ns) {
        between_refuse("finished late");
        return PC_VK_BETWEEN_LATE;
    }
    return PC_VK_BETWEEN_DRAWN;
}

uint64_t pc_vk_recent_gpu_ns(void) { return atomic_load_explicit(&gpu_recent_ns, memory_order_relaxed); }

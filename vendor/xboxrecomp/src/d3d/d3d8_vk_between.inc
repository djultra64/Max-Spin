/* A picture between two of the title's, from the draws of the newer one.
 * Own work: djultra64.
 *
 * The commands that drew into the displayed target are recorded once more, in
 * the same submission and after everything of the title's picture, into a
 * color and a depth image that belong only to this file. Pipelines, vertices,
 * textures and descriptor sets are still alive then. Only the offset of the
 * vertex constants changes. Nothing the title can read back is written. */

static struct {
    VkImage color, depth;
    VkDeviceMemory color_mem, depth_mem;
    VkImageView color_view, depth_view;
    VkFramebuffer fb;
    VkDeviceSize charge;                /* counted with the render targets */
    uint32_t w, h;
    VkFormat format;
    unsigned idle;                      /* pictures since the draws were last kept */
    int failed;
    const char *refusal;
} between;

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

static int between_refuse(const char *why)
{
    between.refusal = why;
    return 0;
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

int pc_vk_draw_between(PcVkBetweenBank bank)
{
    RtColor *c = rt_presented;
    unsigned sets, moved = 0;
    int empty;
    if (!vk.ready || vk.device_failed || !vk.frame_open || !rt_display_resolved || !c || !c->depth || c->depth_only)
        return between_refuse("no picture");
    if (sn_enabled || vsj_backend_enabled()) return between_refuse("observers");
    if (kept.broken || !kept.on || held.active) return between_refuse("incomplete list");
    const int usable = between_usable(c, &sets, &empty);
    if (usable <= 0) return between_refuse(usable ? "depth not cleared" : "no draws");
    if (vk.work->ubo.at + (VkDeviceSize)sets * (192 * 16 + vk.ubo_align) > vk.work->ubo.size)
        return between_refuse("no constant space");
    /* A surface drawn again after a draw had sampled it no longer holds what
     * that draw showed. */
    for (unsigned i = 0; i < rt_color_n; ++i)
        if (rt_colors[i]->sampled == vk.frame && rt_colors[i]->sampled_state != rt_colors[i]->life.written)
            return between_refuse("surface reused");
    for (unsigned i = 0; i < rt_depth_n; ++i)
        if (rt_depths[i]->sampled == vk.frame && rt_depths[i]->sampled_state != rt_depths[i]->life.written)
            return between_refuse("depth reused");
    if (!between_images(c)) return between_refuse("no memory");
    kept.on = 0;
    pass_end();
    for (unsigned i = 0; i < rt_color_n; ++i)
        if (rt_colors[i]->sampled == vk.frame && rt_colors[i] != c)
            rt_layout(rt_colors[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for (unsigned i = 0; i < rt_depth_n; ++i)
        if (rt_depths[i]->sampled == vk.frame && rt_depths[i] != c->depth)
            rt_depth_layout(rt_depths[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (!empty) rt_layout(c, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);

    const VkImageAspectFlags za = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    const VkCommandBuffer cmd = draw_cmd();
    if (empty) {
        image_layout(cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    } else {
        /* What the draws leave uncovered shows the title's picture, not the
         * remains of an older one. */
        image_layout(cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(c->tex.img, between.color, VK_IMAGE_ASPECT_COLOR_BIT, between.w, between.h);
        image_layout(cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    image_layout(cmd, between.depth, za, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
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
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,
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
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;

    /* The way of rt_present_copy, from the second picture. */
    image_layout(cmd, between.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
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
    image_layout(cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    kept.canvas = 1;
    return moved ? 1 : between_refuse("nothing moved");
}

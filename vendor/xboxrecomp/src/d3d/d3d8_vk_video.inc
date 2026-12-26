/* The video plane (pc_vk_video_show): a picture mixed over the finished
 * canvas at presentation, as the NV2A video overlay is mixed at scanout. The
 * canvas the title draws is never written, so hiding the plane leaves nothing
 * behind. Colours come from the title's own YUY2 texture conversion.
 * Render-thread only. Own work: djultra64. */
#define VIDEO_MAX_WIDTH  1920u
#define VIDEO_MAX_HEIGHT 1080u
#define VIDEO_USAGE (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT \
                     | VK_IMAGE_USAGE_SAMPLED_BIT) /* sampled: image_make makes a view */

/* Final presentation image, when color curves or video changed the canvas.
 * A zero handle means the ordinary canvas is the displayed source. */
static VkImage display_effect;
static struct {
    uint32_t *argb;                    /* converted picture, row_to_argb order */
    size_t capacity;                   /* pixels */
    uint32_t width, height;
    float x, y, w, h;
    uint32_t aspect_num, aspect_den;
    int cover, visible, fresh;         /* fresh: argb is not on the GPU yet */
    VkImage source;
    VkDeviceMemory source_mem;
    VkImageView source_view;
    uint32_t source_width, source_height;
    VkImage out;                       /* canvas size: what is shown */
    VkDeviceMemory out_mem;
    VkImageView out_view;
} video;

int pc_vk_video_show(const PcVkVideoPlane *plane)
{
    if (!vk.ready || !plane || !plane->yuy2 || !plane->width || !plane->height
            || plane->width > VIDEO_MAX_WIDTH || plane->height > VIDEO_MAX_HEIGHT
            || plane->pitch < 2u * ((plane->width + 1u) & ~1u)
            || !(plane->w > 0.0f) || !(plane->h > 0.0f)
            || !(plane->x >= 0.0f) || !(plane->y >= 0.0f) /* on screen, with float slack */
            || !(plane->x + plane->w <= 1.001f) || !(plane->y + plane->h <= 1.001f)
            || !plane->aspect_num || !plane->aspect_den)
        return 0;
    size_t pixels = (size_t)plane->width * plane->height;
    if (video.capacity < pixels) {
        uint32_t *argb = realloc(video.argb, pixels * sizeof *argb);
        if (!argb) return 0;
        video.argb = argb;
        video.capacity = pixels;
    }
    for (uint32_t y = 0; y < plane->height; ++y)
        (void)row_to_argb(D3DFMT_YUY2, plane->yuy2 + (size_t)y * plane->pitch,
                          plane->width, video.argb + (size_t)y * plane->width);
    video.width = plane->width;
    video.height = plane->height;
    video.x = plane->x;
    video.y = plane->y;
    video.w = plane->w;
    video.h = plane->h;
    video.aspect_num = plane->aspect_num;
    video.aspect_den = plane->aspect_den;
    video.cover = plane->cover != 0;
    video.visible = video.fresh = 1;
    return 1;
}

void pc_vk_video_hide(void) { video.visible = 0; }

uint64_t pc_vk_present_serial(void) { return rt_presents; }

/* Stage the picture through the frame's ring, outside any render pass. */
static int video_upload(void)
{
    if (video.source && (video.source_width != video.width
                         || video.source_height != video.height)) {
        retire(video.source, video.source_mem, video.source_view);
        video.source = VK_NULL_HANDLE;
    }
    if (!video.source) {
        if (!image_make(video.width, video.height, VK_FORMAT_B8G8R8A8_UNORM, VIDEO_USAGE,
                        VK_IMAGE_ASPECT_COLOR_BIT, &video.source, &video.source_mem,
                        &video.source_view))
            return 0;
        video.source_width = video.width;
        video.source_height = video.height;
        video.fresh = 1;
    }
    if (!video.out && !image_make(vk.tw, vk.th, VK_FORMAT_R8G8B8A8_UNORM, VIDEO_USAGE,
                                  VK_IMAGE_ASPECT_COLOR_BIT, &video.out, &video.out_mem,
                                  &video.out_view))
        return 0;
    if (!video.fresh) return 1;
    const VkDeviceSize bytes = (VkDeviceSize)video.width * video.height * 4;
    if (bytes > vk.work->stage.size) return 0;
    const VkDeviceSize at = ring_take(&vk.work->stage, bytes, 16);
    if (!vk.frame_open) return 0;
    memcpy(vk.work->stage.map + at, video.argb, (size_t)bytes);
    VkBufferImageCopy region = {
        .bufferOffset = at,
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { video.width, video.height, 1 } };
    image_layout(draw_cmd(), video.source, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(draw_cmd(), vk.work->stage.buf, video.source,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    sn_touch(video.source);
    image_layout(draw_cmd(), video.source, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    video.fresh = 0;
    return 1;
}

static int32_t video_edge(double at, uint32_t limit)
{
    long edge = lround(at);
    return edge < 0 ? 0 : edge > (long)limit ? (int32_t)limit : (int32_t)edge;
}

/* Mix the plane over `canvas` (TRANSFER_SRC_OPTIMAL) into video.out, left in
 * TRANSFER_SRC_OPTIMAL. A covering picture gets its reference screen fitted
 * into the display, black around it; a window keeps its place over the canvas
 * the way the canvas itself is stretched. */
static void video_compose(VkImage canvas)
{
    double left = 0, top = 0, width = vk.tw, height = vk.th;
    vsj_backend_untracked();
    image_layout(draw_cmd(), video.out, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (video.cover) {
        const VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
        const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vkCmdClearColorImage(draw_cmd(), video.out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             &black, 1, &range);
        const double display = s_keep_aspect ? (double)s_aspect_num / s_aspect_den
                                             : (double)vk.tw / vk.th;
        const double picture = (double)video.aspect_num / video.aspect_den;
        if (picture < display) width = vk.tw * picture / display;
        else height = vk.th * display / picture;
        left = (vk.tw - width) / 2;
        top = (vk.th - height) / 2;
    } else {
        const VkImageCopy copy = {
            .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .extent = { vk.tw, vk.th, 1 } };
        vkCmdCopyImage(draw_cmd(), canvas, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       video.out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    }
    /* Write-after-write: the clear or copy must finish before the blit. */
    image_layout(draw_cmd(), video.out, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit blit = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)video.width, (int32_t)video.height, 1 } },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = {
            { video_edge(left + video.x * width, vk.tw),
              video_edge(top + video.y * height, vk.th), 0 },
            { video_edge(left + (video.x + video.w) * width, vk.tw),
              video_edge(top + (video.y + video.h) * height, vk.th), 1 } } };
    if (blit.dstOffsets[1].x > blit.dstOffsets[0].x && blit.dstOffsets[1].y > blit.dstOffsets[0].y)
        vkCmdBlitImage(draw_cmd(), video.source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       video.out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       VK_FILTER_LINEAR);
    sn_touch(video.out);
    image_layout(draw_cmd(), video.out, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    display_effect = video.out;
}

/* Only capture the displayed colors. Back-buffer locks still see the canvas. */
static int display_readback(void)
{
    if (!vk.ready || !vk.readback.map || (uint64_t)vk.tw * vk.th * 4 > vk.readback.size)
        return 0;
    const int completed = !vk.frame_open && vk.canvas_present_submission == vk.frame;
    /* Diagnostics can inspect many pixels of one displayed image. A new
     * presentation can replace it even without a new canvas submission. */
    if (completed && vk.display_read_submission && vk.display_read_submission == vk.frame &&
        vk.display_read_receipt == read_receipt) return 1;
    frame_begin();
    if (!vk.frame_open) return 0;
    pass_end();
    const VkBufferImageCopy region = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { vk.tw, vk.th, 1 } };
    vkCmdCopyImageToBuffer(draw_cmd(), display_effect, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           vk.readback.buf, 1, &region);
    gpu_work.copies[COPY_READ]++;
    if (!frame_flush(FLUSH_READ) || !device_ok(ring_invalidate(&vk.readback), "invalidate display readback"))
        return 0;
    vk.canvas_read_submission = 0;     /* the buffer no longer holds the canvas */
    vk.display_read_submission = vk.frame;
    vk.display_read_receipt = read_receipt;
    if (completed) vk.canvas_present_submission = vk.frame;
    return 1;
}

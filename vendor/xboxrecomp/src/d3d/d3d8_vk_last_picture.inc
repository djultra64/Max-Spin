/* The last picture given to the window, for a host that keeps it on the screen
 * after this process and its window have gone. While the title runs, only the
 * handles below are noted. The picture is copied once, after the last
 * submission.
 * The window accepts an image, but what is copied later is its source. So the
 * source has to be the one of that image still: a submission that writes into
 * it ends that, until the window accepts the next one. Own work: djultra64. */
typedef struct {
    VkImage from;           /* TRANSFER_SRC_OPTIMAL at rest, except vk.color */
    VkImageBlit blit;       /* to the window */
    VkExtent2D window;
} WindowPicture;
static WindowPicture window_picture;    /* render owner, until it stops */
static int window_picture_written;      /* by the open recording */
/* The same for a picture that is finished and not given to the window yet. */
static WindowPicture kept_picture;
static int kept_picture_written;

/* Call when a submission outside frame_enqueue has written into the source,
 * whatever happens to the picture afterwards. */
static void last_picture_overwritten(void)
{
    window_picture.from = VK_NULL_HANDLE;
    window_picture_written = 0;
}

/* A twin or reduction target can be retired outside the host's presentation
 * lock. Invalidate the source before closing submission, or leave it alive
 * for the final read. No driver call is made under this lock. */
static int last_picture_release(VkImage image)
{
    if (!image || (image != window_picture.from && image != kept_picture.from)) return 1;
    pthread_mutex_lock(&submit_lock);
    const int release = !submit_closed;
    if (release) {
        if (image == window_picture.from) last_picture_overwritten();
        if (image == kept_picture.from) kept_picture.from = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&submit_lock);
    return release;
}

/* The open recording writes into `image`. It counts once it is submitted. */
static void last_picture_recorded(VkImage image)
{
    if (image == window_picture.from) window_picture_written = 1;
    if (image == kept_picture.from) kept_picture_written = 1;
}

static void last_picture_submitted(void)
{
    if (window_picture_written) last_picture_overwritten();
    if (kept_picture_written) kept_picture.from = VK_NULL_HANDLE;
    kept_picture_written = 0;
}

static void last_picture_shown(const WindowPicture *picture)
{
    window_picture = *picture;
    window_picture_written = 0;
}

static void last_picture_kept(const WindowPicture *picture)
{
    kept_picture = picture ? *picture : (WindowPicture){0};
    kept_picture_written = 0;
}

/* The window has it now. What was drawn over meanwhile is not its content. */
static void last_picture_kept_shown(void)
{
    const int written = kept_picture_written;
    last_picture_shown(&kept_picture);
    window_picture_written = written;
    last_picture_kept(NULL);
}

static int last_picture_image(VkExtent2D size, VkImage *image)
{
    const VkImageCreateInfo ii = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_B8G8R8A8_UNORM, .extent = { size.width, size.height, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
    if (vkCreateImage(vk.dev, &ii, NULL, image) != VK_SUCCESS) return 0;
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(vk.dev, *image, &mr);
    VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory memory;
    return vkAllocateMemory(vk.dev, &ai, NULL, &memory) == VK_SUCCESS
        && vkBindImageMemory(vk.dev, *image, memory, 0) == VK_SUCCESS;
}

/* The render owner's own command buffers can be open at this point. Repeat its
 * last step to the window with separate ones. */
static VkCommandBuffer last_picture_commands(const WindowPicture *picture, VkImage image, VkBuffer buffer)
{
    VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    pi.queueFamilyIndex = vk.qfam;
    VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VkCommandBuffer cmd;
    if (vkCreateCommandPool(vk.dev, &pi, NULL, &ai.commandPool) != VK_SUCCESS
        || vkAllocateCommandBuffers(vk.dev, &ai, &cmd) != VK_SUCCESS
        || vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    const VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
    image_layout(cmd, picture->from, VK_IMAGE_ASPECT_COLOR_BIT,
                 picture->from == vk.color ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                           : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdClearColorImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdBlitImage(cmd, picture->from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &picture->blit,
                   s_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy copy = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { picture->window.width, picture->window.height, 1 } };
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    VkMemoryBarrier read = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    read.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &read, 0, NULL, 0, NULL);
    return vkEndCommandBuffer(cmd) == VK_SUCCESS ? cmd : VK_NULL_HANDLE;
}

/* A queued original may replace the source and extent as the last client
 * leaves. Take them together only after that publication. */
static const char *last_picture_snapshot(uint64_t max_bytes, WindowPicture *picture)
{
    if (!pc_vk_stopping() || !stop_submissions(0)) return "unfinished work";
    if (atomic_load(&cache_device_failed)) return "the device failed";
    if (!queue_clients_gone(250)) return "another user of the queue";
    if (atomic_load(&cache_device_failed)) return "the device failed";
    *picture = window_picture;
    const VkExtent2D size = picture->window;
    if (!picture->from || !size.width || !size.height) return "none was shown, or it was drawn over";
    if ((uint64_t)size.width * size.height > max_bytes / 4) return "too large";
    return NULL;
}

const void *pc_vk_last_picture(uint64_t max_bytes, uint32_t *width, uint32_t *height)
{
    WindowPicture picture;
    const char *why = last_picture_snapshot(max_bytes, &picture);
    if (why) {
        LOG("no last picture: %s", why);
        return NULL;
    }
    const VkExtent2D size = picture.window;
    Ring pixels = {0};
    VkImage image = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    const VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ring_make_ex(&pixels, (VkDeviceSize)size.width * size.height * 4,
                     VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)
        && last_picture_image(size, &image) && vkCreateFence(vk.dev, &fi, NULL, &fence) == VK_SUCCESS)
        cmd = last_picture_commands(&picture, image, pixels.buf);
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    if (!cmd || vkQueueSubmit(vk.queue, 1, &si, fence) != VK_SUCCESS
        || vkWaitForFences(vk.dev, 1, &fence, VK_TRUE, UINT64_C(500000000)) != VK_SUCCESS
        || ring_invalidate(&pixels) != VK_SUCCESS) {
        LOG("the last picture could not be read at shutdown");
        return NULL;
    }
    *width = size.width;
    *height = size.height;
    return pixels.map;
}

/* The last picture given to the window, for a host that keeps it on the screen
 * after this process and its window have gone. While the title runs, only the
 * handles below are noted. The picture is copied once, after the last
 * submission. Own work: djultra64. */
typedef struct {
    VkImage from;           /* TRANSFER_SRC_OPTIMAL at rest, except vk.color */
    VkImageBlit blit;       /* to the window */
    VkExtent2D window;
} WindowPicture;
static WindowPicture window_picture;    /* render owner, until it stops */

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
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory memory;
    return vkAllocateMemory(vk.dev, &ai, NULL, &memory) == VK_SUCCESS
        && vkBindImageMemory(vk.dev, *image, memory, 0) == VK_SUCCESS;
}

/* The render owner's own command buffers can be open at this point. Repeat its
 * last step to the window with separate ones. */
static VkCommandBuffer last_picture_commands(VkImage image, VkBuffer buffer)
{
    VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    pi.queueFamilyIndex = vk.qfam;
    VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VkCommandBuffer cmd;
    if (vkCreateCommandPool(vk.dev, &pi, NULL, &ai.commandPool) != VK_SUCCESS
        || vkAllocateCommandBuffers(vk.dev, &ai, &cmd) != VK_SUCCESS
        || vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS)
        return VK_NULL_HANDLE;

    const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    const VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
    image_layout(cmd, window_picture.from, VK_IMAGE_ASPECT_COLOR_BIT,
                 window_picture.from == vk.color ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                                 : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdClearColorImage(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdBlitImage(cmd, window_picture.from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &window_picture.blit,
                   s_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    image_layout(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy copy = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { window_picture.window.width, window_picture.window.height, 1 } };
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    VkMemoryBarrier read = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    read.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &read, 0, NULL, 0, NULL);
    return vkEndCommandBuffer(cmd) == VK_SUCCESS ? cmd : VK_NULL_HANDLE;
}

const void *pc_vk_last_picture(uint32_t *width, uint32_t *height)
{
    /* Nobody else can use the queue any more, and what was submitted is done. */
    if (!pc_vk_stopping() || !stop_submissions(0) || !window_picture.from) return NULL;
    const VkExtent2D size = window_picture.window;
    Ring pixels = {0};
    VkImage image = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    const VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ring_make_ex(&pixels, (VkDeviceSize)size.width * size.height * 4,
                     VK_BUFFER_USAGE_TRANSFER_DST_BIT, 1)
        && last_picture_image(size, &image) && vkCreateFence(vk.dev, &fi, NULL, &fence) == VK_SUCCESS)
        cmd = last_picture_commands(image, pixels.buf);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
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

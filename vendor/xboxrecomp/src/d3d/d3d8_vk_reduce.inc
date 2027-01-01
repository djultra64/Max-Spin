/* Reduction of a supersampled canvas to the size it has in the window.
 * An exact half is still one linear blit: each output pixel is the mean of its
 * four samples. For any other reduction a linear blit reads only four texels
 * and skips the rest, so an area filter draws the picture at its final size
 * first and the blit to the window becomes 1:1. Canvases up to 1080 lines and
 * every enlargement keep the original blit. Any failure keeps it too.
 * Render-thread only. Own work: djultra64. */
enum { REDUCE_ORDINARY_LINES = 1080 };
typedef enum {
    OUTPUT_NONE, OUTPUT_COPY, OUTPUT_HALF, OUTPUT_AREA, OUTPUT_LINEAR, OUTPUT_NEAREST
} OutputKind;
static const char *const output_names[] = {"none","copy","half","area","linear","nearest"};
static OutputKind output_kind;

static struct {
    int tried, ready;
    uint32_t width, height;             /* of the current image, 0 if none */
    uint32_t refused_width, refused_height;
    unsigned failures;
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkFramebuffer framebuffer;
    VkRenderPass pass;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout layout;
    VkDescriptorPool pool;
    VkPipeline pipeline;
    struct {
        Ring size;                      /* uint4: canvas, then output */
        VkDescriptorSet set;
        VkImageView source;             /* view the set names */
    } slot[2 * FRAME_SLOTS];            /* the second half: another picture in the same recording */
    int other;                          /* that one is being drawn */
} reduce;

static int reduce_failed(const char *what)
{
    if (!reduce.failures++)
        LOG("[OUTPUT] area reduction not available (%s), the linear blit stays", what);
    return 0;
}

/* A failed call leaves its handle undefined: forget it before the unwind. */
#define REDUCE_FAIL(handle, what) ((handle) = VK_NULL_HANDLE, reduce_failed(what))

static int reduce_objects_make(void)
{
    const VkAttachmentDescription attachment = {
        .format = VK_FORMAT_R8G8B8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
    const VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    const VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1, .pColorAttachments = &color };
    /* After the previous blit from this image, and before the next one. */
    static const VkSubpassDependency order[] = {
        { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TRANSFER_BIT,
          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_READ_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 },
        { 0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
          VK_ACCESS_TRANSFER_READ_BIT, 0 }
    };
    const VkRenderPassCreateInfo rpci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &attachment,
        .subpassCount = 1, .pSubpasses = &subpass,
        .dependencyCount = 2, .pDependencies = order };
    if (!match_vk.enabled && vkCreateRenderPass(vk.dev, &rpci, NULL, &reduce.pass) != VK_SUCCESS)
        return REDUCE_FAIL(reduce.pass, "render pass");

    /* b0 at binding 0, t0 at binding 8, as shaderc is told to place them. */
    const VkDescriptorSetLayoutBinding bindings[] = {
        { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL } };
    const VkDescriptorSetLayoutCreateInfo dlci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings };
    if (vkCreateDescriptorSetLayout(vk.dev, &dlci, NULL, &reduce.set_layout) != VK_SUCCESS)
        return REDUCE_FAIL(reduce.set_layout, "set layout");
    const VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &reduce.set_layout };
    if (vkCreatePipelineLayout(vk.dev, &plci, NULL, &reduce.layout) != VK_SUCCESS)
        return REDUCE_FAIL(reduce.layout, "pipeline layout");
    const VkDescriptorPoolSize sizes[] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * FRAME_SLOTS },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * FRAME_SLOTS } };
    const VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2 * FRAME_SLOTS, .poolSizeCount = 2, .pPoolSizes = sizes };
    if (vkCreateDescriptorPool(vk.dev, &dpci, NULL, &reduce.pool) != VK_SUCCESS)
        return REDUCE_FAIL(reduce.pool, "descriptor pool");
    for (unsigned i = 0; i < 2 * FRAME_SLOTS; ++i) {
        if (i % FRAME_SLOTS >= vk.slot_count) continue;
        const VkDescriptorSetAllocateInfo ai = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = reduce.pool, .descriptorSetCount = 1,
            .pSetLayouts = &reduce.set_layout };
        if (!ring_make(&reduce.slot[i].size, 4 * sizeof(uint32_t), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)
            || vkAllocateDescriptorSets(vk.dev, &ai, &reduce.slot[i].set) != VK_SUCCESS)
            return reduce_failed("descriptor set");
    }

    const uint32_t vs = shader_make(s_gamma_vs, 1, "gamma_vs");
    const uint32_t fs = shader_make(s_reduce_ps, 0, "reduce_ps");
    if (!vs || !fs) return reduce_failed("shader");
    const VkPipelineShaderStageCreateInfo stages[] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vk.shaders[vs - 1], .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = vk.shaders[fs - 1], .pName = "main" } };
    const VkPipelineVertexInputStateCreateInfo input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    const VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    const VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1 };
    const VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
    const VkPipelineMultisampleStateCreateInfo samples = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    const VkPipelineColorBlendAttachmentState write = { .colorWriteMask = 0xF };
    const VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &write };
    static const VkDynamicState dynamic[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    const VkPipelineDynamicStateCreateInfo dynamics = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = dynamic };
    const VkGraphicsPipelineCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &input,
        .pInputAssemblyState = &assembly, .pViewportState = &viewport,
        .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pColorBlendState = &blend, .pDynamicState = &dynamics,
        .pNext = match_vk.enabled ? &match_output_format : NULL,
        .layout = reduce.layout, .renderPass = reduce.pass };
    const VkResult result = create_cached_pipeline(&ci, &reduce.pipeline);
    if (result == VK_ERROR_DEVICE_LOST) return device_ok(result, "create reduction pipeline");
    if (result != VK_SUCCESS) return REDUCE_FAIL(reduce.pipeline, "pipeline");
    return 1;
}
#undef REDUCE_FAIL

/* Once per device, at the first reduction that needs it. No command has named
 * any of these objects when one of them fails, so all of them go. The two
 * shader modules belong to the renderer's own list and stay. */
static int reduce_make(void)
{
    if (reduce.ready) return 1;
    if (reduce.tried) return 0;
    reduce.tried = 1;
    reduce.ready = reduce_objects_make();
    if (reduce.ready || vk.device_failed) return reduce.ready;
    if (reduce.pipeline) vkDestroyPipeline(vk.dev, reduce.pipeline, NULL);
    if (reduce.pool) vkDestroyDescriptorPool(vk.dev, reduce.pool, NULL);    /* and its sets */
    if (reduce.layout) vkDestroyPipelineLayout(vk.dev, reduce.layout, NULL);
    if (reduce.set_layout) vkDestroyDescriptorSetLayout(vk.dev, reduce.set_layout, NULL);
    if (reduce.pass) vkDestroyRenderPass(vk.dev, reduce.pass, NULL);
    for (unsigned i = 0; i < 2 * FRAME_SLOTS; ++i) ring_destroy(&reduce.slot[i].size);
    memset(reduce.slot, 0, sizeof reduce.slot);
    reduce.pipeline = VK_NULL_HANDLE;
    reduce.pool = VK_NULL_HANDLE;
    reduce.layout = VK_NULL_HANDLE;
    reduce.set_layout = VK_NULL_HANDLE;
    reduce.pass = VK_NULL_HANDLE;
    return 0;
}

static int reduce_image_drop(void)
{
    if (!last_picture_release(reduce.image)) return 0;
    if (reduce.framebuffer) vkDestroyFramebuffer(vk.dev, reduce.framebuffer, NULL);
    rt_image_destroy(reduce.image, reduce.memory, reduce.view);
    reduce.framebuffer = VK_NULL_HANDLE;
    reduce.image = VK_NULL_HANDLE;
    reduce.memory = VK_NULL_HANDLE;
    reduce.view = VK_NULL_HANDLE;
    reduce.width = reduce.height = 0;
    return 1;
}

/* The image has the size of the picture in the window. The open recording has
 * not used it yet, so a resize only waits for the submitted frames. */
static int reduce_image(uint32_t width, uint32_t height)
{
    if (reduce.width == width && reduce.height == height) return 1;
    if (reduce.refused_width == width && reduce.refused_height == height) return 0;
    if (reduce.image) {
        frame_drain_for(DRAIN_RESIZE);
        if (vk.device_failed || !reduce_image_drop()) return 0;
    }
    if (image_make(width, height, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, &reduce.image, &reduce.memory, &reduce.view)) {
        const VkFramebufferCreateInfo fbci = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = reduce.pass, .attachmentCount = 1, .pAttachments = &reduce.view,
            .width = width, .height = height, .layers = 1 };
        if (match_vk.enabled || vkCreateFramebuffer(vk.dev, &fbci, NULL, &reduce.framebuffer) == VK_SUCCESS) {
            reduce.width = width;
            reduce.height = height;
            return 1;
        }
        reduce.framebuffer = VK_NULL_HANDLE;
        reduce_image_drop();
    }
    reduce.refused_width = width;
    reduce.refused_height = height;
    return reduce_failed("image");
}

/* An independent Wayland window gets its first, empty commit from the title's
 * main thread, before the render owner exists. An image made there would end
 * the resource tracking for the whole program, and the Creator refuses to save
 * a player without it. The filter starts with the first frame of the owner. */
static int reduce_allowed(void)
{
    return !sn_enabled || (sn_owner && sn_owner(sn_owner_user));
}

/* How a canvas of this device reaches a rectangle of the window. The filter
 * has no largest ratio: a small output has fewer pixels that each read more
 * texels, so one frame always reads about the canvas once. */
static OutputKind output_choose(uint32_t width, uint32_t height)
{
    if (!width || !height) return OUTPUT_NONE;
    if (width == vk.tw && height == vk.th) return OUTPUT_COPY;
    if (!s_linear) return OUTPUT_NEAREST;
    if ((uint64_t)width * 2u == vk.tw && (uint64_t)height * 2u == vk.th) return OUTPUT_HALF;
    if (vk.th > REDUCE_ORDINARY_LINES && width <= vk.tw && height <= vk.th && reduce_allowed())
        return OUTPUT_AREA;
    return OUTPUT_LINEAR;
}

/* `from` (canvas size, TRANSFER_SRC_OPTIMAL before and after) reduced into
 * reduce.image, left in TRANSFER_SRC_OPTIMAL. 0 records nothing. */
static int reduce_draw(VkImage from, VkImageView view, uint32_t width, uint32_t height)
{
    if (!view || !reduce_make() || !reduce_image(width, height)) return 0;
    const unsigned at = (unsigned)(vk.work - vk.slots) + (reduce.other ? FRAME_SLOTS : 0);
    const uint32_t size[4] = { vk.tw, vk.th, width, height };
    memcpy(reduce.slot[at].size.map, size, sizeof size);
    /* This slot's previous submission has retired: its set is free to change. */
    if (reduce.slot[at].source != view) {
        const VkDescriptorBufferInfo buffer = { reduce.slot[at].size.buf, 0, sizeof size };
        const VkDescriptorImageInfo image = {
            .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        const VkWriteDescriptorSet writes[] = {
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = reduce.slot[at].set,
              .dstBinding = 0, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &buffer },
            { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = reduce.slot[at].set,
              .dstBinding = 8, .descriptorCount = 1,
              .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &image } };
        vkUpdateDescriptorSets(vk.dev, 2, writes, 0, NULL);
        reduce.slot[at].source = view;
    }

    vsj_backend_untracked();
    image_layout(draw_cmd(), from, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    const VkRenderPassBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = reduce.pass, .framebuffer = reduce.framebuffer,
        .renderArea = { .extent = { width, height } } };
    if (match_vk.enabled) {
        match_output(reduce.image,reduce.view,begin.renderArea,reduce.pipeline,reduce.layout,reduce.slot[at].set);
    } else {
        const VkViewport viewport = { 0, 0, (float)width, (float)height, 0, 1 };
        vkCmdBeginRenderPass(draw_cmd(), &begin, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(draw_cmd(), 0, 1, &viewport);
        vkCmdSetScissor(draw_cmd(), 0, 1, &begin.renderArea);
        vkCmdBindPipeline(draw_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, reduce.pipeline);
        vkCmdBindDescriptorSets(draw_cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, reduce.layout, 0, 1,
                                &reduce.slot[at].set, 0, NULL);
        vkCmdDraw(draw_cmd(), 3, 1, 0, 0);
        sn_touch(reduce.image);
        vkCmdEndRenderPass(draw_cmd());
    }
    image_layout(draw_cmd(), from, VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    return 1;
}

/* Max Spin Game renderer, Vulkan 1.3. Own work: djultra64.
 *
 * One renderer per worker, selected before device creation. The compatibility
 * layer supplies image views and packed vertex streams. Match shaders and
 * command decoding are selected together before the first submission.
 * No draw is selected by name, tag, material or camera. Scene tags are only
 * evidence, captured before a command can wait for compilation or be replayed.
 *
 * Cache immutable program/layout/attachment/blend combinations. Face, depth
 * and stencil policy belong to each draw, even on a cache hit. No sorting:
 * surfaces, decals, transparency, HUD and the second cutout pass stay ordered.
 */
#define MATCH_FUNCTIONS(X) \
    X(BeginRendering) X(EndRendering) X(SetCullMode) X(SetDepthBiasEnable) \
    X(SetDepthTestEnable) X(SetDepthWriteEnable) X(SetDepthCompareOp) \
    X(SetStencilTestEnable) X(SetStencilOp)

static struct {
    int enabled, second;
    uint64_t output;
#define MATCH_PROC(name) PFN_vkCmd##name name;
    MATCH_FUNCTIONS(MATCH_PROC)
#undef MATCH_PROC
    struct {
        VkPipeline bound;
        PipeKey state;
        int open, packed, depth_only, skip, state_known;
    } pass;
    PcVkMatchStats stats;
} match_vk;

static void match_material_import(int enabled);

/* Select the command reader before the producer starts. At this point
 * there is no surface. Check every eligible graphics adapter, since a
 * display on a hybrid machine may narrow the choice once a surface exists. */
static int match_available(void)
{
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
                           .pApplicationName="Max Spin",.apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo info={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                               .pApplicationInfo=&app};
    VkInstance instance;
    if (vkCreateInstance(&info,NULL,&instance)!=VK_SUCCESS) return 0;
    VkPhysicalDevice devices[32];
    uint32_t count=sizeof devices/sizeof devices[0];
    int usable=0;
    if (vkEnumeratePhysicalDevices(instance,&count,devices)==VK_SUCCESS) {
        for (uint32_t i=0;i<count;i++) {
            VkPhysicalDeviceProperties props;
            vkGetPhysicalDeviceProperties(devices[i],&props);
            if ((props.deviceType!=VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU &&
                 props.deviceType!=VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) ||
                props.apiVersion<VK_API_VERSION_1_1) continue;
            int portability;
            if (!pc_gpu_extensions(devices[i],1,&portability) ||
                pc_gpu_queue(devices[i],VK_NULL_HANDLE)==UINT32_MAX) continue;
            if (props.apiVersion<VK_API_VERSION_1_3) { usable=0; break; }
            VkPhysicalDeviceDynamicRenderingFeatures dynamic={
                .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES};
            VkPhysicalDeviceFeatures2 features={
                .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&dynamic};
            vkGetPhysicalDeviceFeatures2(devices[i],&features);
            usable=dynamic.dynamicRendering!=0;
            if (!usable) break;
        }
    }
    vkDestroyInstance(instance,NULL);
    return usable;
}

void pc_vk_select_match(void)
{
    const char *mode = getenv("MAXSPIN_VK_MATCH");
    if (vk.inst || vk.dev) return;
    if (!mode && getenv("MAX_SPIN_PORTABLE_ROOT")) mode="auto";
    match_vk.enabled = mode && (!strcmp(mode,"1") ||
                                (!strcmp(mode,"auto") && match_available()));
    match_material_import(match_vk.enabled);
}

int pc_vk_match_stats(PcVkMatchStats *out)
{
    if (out) *out = match_vk.stats;
    return match_vk.enabled;
}

void pc_vk_match_shader(int stage)
{
    if (stage==1) ++match_vk.stats.vertex_sources;
    else if (stage==2) ++match_vk.stats.fragment_sources;
    else ++match_vk.stats.shader_errors;
}

static int match_connect(void)
{
#define MATCH_LOAD(name) do { \
    match_vk.name = (PFN_vkCmd##name)vkGetDeviceProcAddr(vk.dev, "vkCmd" #name); \
    if (!match_vk.name) { LOG("[MATCH-VK] missing vkCmd" #name); return 0; } \
} while (0);
    MATCH_FUNCTIONS(MATCH_LOAD)
#undef MATCH_LOAD
    LOG("[MATCH-VK] Game renderer enabled, Vulkan 1.3 dynamic rendering");
    return 1;
}
#undef MATCH_FUNCTIONS

static void match_report(void)
{
    if (!match_vk.enabled) return;
    const PcVkMatchStats *s = &match_vk.stats;
#define COUNT(field) (unsigned long long)s->field
    LOG("[MATCH-VK] passes=%llu draws=%llu indexed=%llu screen=%llu players=%llu "
        "blend=%llu alpha_test=%llu stencil=%llu depth_only=%llu replay=%llu "
        "intermediate=%llu output=%llu binds=%llu missing=%llu invalid=%llu vs=%llu ps=%llu rejected=%llu",
        COUNT(passes), COUNT(draws), COUNT(indexed), COUNT(screen), COUNT(players),
        COUNT(blended), COUNT(alpha_test), COUNT(stencil), COUNT(depth_only),
        COUNT(replay), COUNT(intermediate), (unsigned long long)match_vk.output, COUNT(pipeline_binds), COUNT(missing), COUNT(invalid),
        COUNT(vertex_sources), COUNT(fragment_sources), COUNT(shader_errors));
#undef COUNT
}

enum { MATCH_PLAYER = 1, MATCH_REPLAY = 2, MATCH_ALPHA = 4 };
static inline unsigned match_tags(int alpha_test)
{
    if (!match_vk.enabled) return 0;
    unsigned tags = alpha_test ? MATCH_ALPHA : 0;
    if (draw_tag.valid & PC_TAG_HAS_ACTOR) tags |= MATCH_PLAYER;
    if ((draw_tag.valid & PC_TAG_HAS_PHASE) && draw_tag.phase == PC_TAG_PHASE_REPLAY)
        tags |= MATCH_REPLAY;
    return tags;
}

static PipeKey match_static_key(PipeKey k)
{
    k.reserved = 0;
    k.cull = k.polygon_offset = k.ztest = k.zwrite = k.zfunc = 0;
    k.stencil = k.sfunc = k.sfail = k.szfail = k.spass = 0;
    return k;
}

/* Called both by the render owner and by compiler workers. Only the device
 * and its one depth format are shared. No current render target is read. */
static VkResult match_pipeline(const PipeKey *key, const VkPipelineShaderStageCreateInfo stages[2],
                               const VkPipelineVertexInputStateCreateInfo *input,
                               VkResult (*create)(const VkGraphicsPipelineCreateInfo *, VkPipeline *),
                               VkPipeline *pipe)
{
    const VkFormat color = (VkFormat)key->color_format;
    const VkFormat depth = key->has_depth ? vk.depth_fmt : VK_FORMAT_UNDEFINED;
    const VkPipelineRenderingCreateInfo target = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = color != VK_FORMAT_UNDEFINED,
        .pColorAttachmentFormats = &color,
        .depthAttachmentFormat = depth, .stencilAttachmentFormat = depth
    };
    static const VkDynamicState states[] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
        VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP,
        VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE
    };
    const VkPipelineDynamicStateCreateInfo dynamic = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = sizeof states / sizeof states[0], .pDynamicStates = states
    };
    const VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = (VkPrimitiveTopology)key->topology
    };
    const VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1
    };
    const VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .frontFace = VK_FRONT_FACE_CLOCKWISE, .lineWidth = 1
    };
    const VkPipelineMultisampleStateCreateInfo samples = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT
    };
    const VkPipelineDepthStencilStateCreateInfo tests = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO
    };
    const VkPipelineColorBlendAttachmentState attachment = {
        .blendEnable = key->blend, .colorWriteMask = key->cw & 15,
        .srcColorBlendFactor = (VkBlendFactor)key->src, .dstColorBlendFactor = (VkBlendFactor)key->dst,
        .srcAlphaBlendFactor = key->src==VK_BLEND_FACTOR_SRC_ALPHA_SATURATE ? VK_BLEND_FACTOR_ONE : (VkBlendFactor)key->src, .dstAlphaBlendFactor = key->dst==VK_BLEND_FACTOR_SRC_ALPHA_SATURATE ? VK_BLEND_FACTOR_ONE : (VkBlendFactor)key->dst,
        .colorBlendOp = (VkBlendOp)key->op, .alphaBlendOp = (VkBlendOp)key->op
    };
    const VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = target.colorAttachmentCount, .pAttachments = &attachment
    };
    const VkGraphicsPipelineCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &target,
        .stageCount = 2, .pStages = stages, .pVertexInputState = input,
        .pInputAssemblyState = &assembly, .pViewportState = &viewport,
        .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pDepthStencilState = &tests, .pColorBlendState = &blend, .pDynamicState = &dynamic,
        .layout = vk.pl
    };
    return create ? create(&info,pipe) : vkCreateGraphicsPipelines(vk.dev,VK_NULL_HANDLE,1,&info,NULL,pipe);
}

/* Gamma and area downsampling both overwrite a whole RGBA image. They run
 * after held draws have drained. Make the implicit pass transitions explicit,
 * including the read of this same output by a previous blit or sample. */
static const VkFormat match_rgba = VK_FORMAT_R8G8B8A8_UNORM;
static const VkPipelineRenderingCreateInfo match_output_format = {
    .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
    .colorAttachmentCount = 1, .pColorAttachmentFormats = &match_rgba
};

static void match_output(VkImage image, VkImageView view, VkRect2D area,
                         VkPipeline pipeline, VkPipelineLayout layout, VkDescriptorSet set)
{
    VkCommandBuffer cmd = draw_cmd();
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,0,NULL,0,NULL,1,&barrier);
    const VkRenderingAttachmentInfo attachment = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE
    };
    const VkRenderingInfo info = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = area, .layerCount = 1,
        .colorAttachmentCount = 1, .pColorAttachments = &attachment
    };
    const VkViewport vp = {0,0,(float)area.extent.width,(float)area.extent.height,0,1};
    match_vk.BeginRendering(cmd,&info);
    vkCmdSetViewport(cmd,0,1,&vp);
    vkCmdSetScissor(cmd,0,1,&area);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&set,0,NULL);
    vkCmdDraw(cmd,3,1,0,0);
    sn_touch(image);
    match_vk.EndRendering(cmd);
    ++gpu_work.passes;
    ++match_vk.output;
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0,0,NULL,0,NULL,1,&barrier);
}

static void match_begin(const HeldCommand *c)
{
    const VkImageView color = c->u.pass.color, depth = c->u.pass.depth;
    const int packed = c->u.pass.pass == vk.packed_depth_pass;
    /* The previous pass may have used the same attachments without a
     * layout change. LOAD and depth tests must see all its writes. */
    const VkMemoryBarrier dependency = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
    };
    const VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    vkCmdPipelineBarrier(vk.cmd,stages,stages,VK_DEPENDENCY_BY_REGION_BIT,1,&dependency,0,NULL,0,NULL);

    const VkRenderingAttachmentInfo rgba = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = color,
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = packed ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE
    };
    const VkRenderingAttachmentInfo zeta = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = depth,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE
    };
    const VkRenderingInfo info = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = c->u.pass.area, .layerCount = 1,
        .colorAttachmentCount = color != VK_NULL_HANDLE, .pColorAttachments = color ? &rgba : NULL,
        .pDepthAttachment = depth ? &zeta : NULL, .pStencilAttachment = depth ? &zeta : NULL
    };
    memset(&match_vk.pass,0,sizeof match_vk.pass);
    match_vk.pass.open = 1;
    match_vk.pass.packed = packed;
    match_vk.pass.depth_only = !color;
    match_vk.BeginRendering(vk.cmd,&info);
    ++match_vk.stats.passes;
    ++gpu_work.passes;
}

static void scene_pass_end(void)
{
    if (!match_vk.enabled) {
        vkCmdEndRenderPass(vk.cmd);
        return;
    }
    match_vk.EndRendering(vk.cmd);
    match_vk.pass.open = 0;
}

static void match_bind(const HeldPipeline *p)
{
    const VkPipeline pipeline = held_pipeline(p);
    match_vk.pass.skip = !pipeline;
    if (!pipeline) return;
    if (match_vk.pass.bound != pipeline) {
        vkCmdBindPipeline(vk.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
        match_vk.pass.bound = pipeline;
        ++match_vk.stats.pipeline_binds;
    }
    if (match_vk.pass.packed) return;

    /* The translucent edge repeats the first pass's geometry and tests
     * without writing Z. Its pipeline can now be the very same handle. */
    PipeKey next = p->second ? match_vk.pass.state : p->ordinary;
    if (p->second) next.zwrite = 0;
    const PipeKey *last = &match_vk.pass.state;
    const int first = !match_vk.pass.state_known;
    if (first || next.cull != last->cull)
        match_vk.SetCullMode(vk.cmd,next.cull);
    if (first || next.polygon_offset != last->polygon_offset)
        match_vk.SetDepthBiasEnable(vk.cmd,next.polygon_offset);
    if (first || next.ztest != last->ztest) match_vk.SetDepthTestEnable(vk.cmd,next.ztest);
    if (first || next.zwrite != last->zwrite) match_vk.SetDepthWriteEnable(vk.cmd,next.zwrite);
    if (first || next.zfunc != last->zfunc) match_vk.SetDepthCompareOp(vk.cmd,(VkCompareOp)next.zfunc);
    if (first || next.stencil != last->stencil) match_vk.SetStencilTestEnable(vk.cmd,next.stencil);
    if (first || next.sfunc != last->sfunc || next.sfail != last->sfail ||
        next.szfail != last->szfail || next.spass != last->spass)
        match_vk.SetStencilOp(vk.cmd,VK_STENCIL_FACE_FRONT_AND_BACK,(VkStencilOp)next.sfail,
                              (VkStencilOp)next.spass,(VkStencilOp)next.szfail,(VkCompareOp)next.sfunc);
    match_vk.pass.state = next;
    match_vk.pass.state_known = 1;
}

static void match_record(const HeldCommand *c)
{
    PcVkMatchStats *s = &match_vk.stats;
    if ((c->kind == HELD_PASS) == match_vk.pass.open) {
        if (!s->invalid++) LOG("[MATCH-VK] unexpected command %d at pass boundary",c->kind);
        return;
    }
    switch (c->kind) {
    case HELD_PASS: match_begin(c); break;
    case HELD_PASS_END: scene_pass_end(); break;
    case HELD_PIPELINE: match_bind(&c->u.pipeline); break;
    case HELD_VIEWPORT: vkCmdSetViewport(vk.cmd,0,1,&c->u.viewport); break;
    case HELD_SCISSOR: vkCmdSetScissor(vk.cmd,0,1,&c->u.scissor); break;
    case HELD_SET:
        vkCmdBindDescriptorSets(vk.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,c->u.set.layout,0,1,
                                &c->u.set.set,c->u.set.count,c->u.set.count ? c->u.set.offsets : NULL);
        break;
    case HELD_BIAS: vkCmdSetDepthBias(vk.cmd,c->u.bias.constant,0,c->u.bias.slope); break;
    case HELD_BLEND: vkCmdSetBlendConstants(vk.cmd,c->u.blend); break;
    case HELD_STENCIL:
        vkCmdSetStencilReference(vk.cmd,VK_STENCIL_FACE_FRONT_AND_BACK,c->u.stencil[0]);
        vkCmdSetStencilCompareMask(vk.cmd,VK_STENCIL_FACE_FRONT_AND_BACK,c->u.stencil[1]);
        vkCmdSetStencilWriteMask(vk.cmd,VK_STENCIL_FACE_FRONT_AND_BACK,c->u.stencil[2]);
        break;
    case HELD_VERTICES: vkCmdBindVertexBuffers(vk.cmd,0,1,&c->u.buffer.buf,&c->u.buffer.at); break;
    case HELD_INDICES: vkCmdBindIndexBuffer(vk.cmd,c->u.buffer.buf,c->u.buffer.at,VK_INDEX_TYPE_UINT16); break;
    case HELD_CLEAR: vkCmdClearAttachments(vk.cmd,c->u.clear.count,c->u.clear.att,1,&c->u.clear.rect); break;
    case HELD_DRAW: case HELD_DRAW_INDEXED:
        if (match_vk.pass.skip || !match_vk.pass.bound) {
            ++s->missing;
            break;
        }
        if (c->kind == HELD_DRAW_INDEXED) {
            vkCmdDrawIndexed(vk.cmd,c->u.draw.count,1,0,0,0);
            ++s->indexed;
        } else vkCmdDraw(vk.cmd,c->u.draw.count,c->u.draw.instances,0,0);
        ++s->draws;
        s->intermediate += match_vk.second;
        s->depth_only += match_vk.pass.depth_only;
        if (!match_vk.pass.packed) {
            s->screen += !match_vk.pass.state.layout;
            s->blended += match_vk.pass.state.blend;
            s->stencil += match_vk.pass.state.stencil;
            s->players += !!(c->u.draw.tags & MATCH_PLAYER);
            s->replay += !!(c->u.draw.tags & MATCH_REPLAY);
            s->alpha_test += !!(c->u.draw.tags & MATCH_ALPHA);
        }
        break;
    default: ++s->invalid; break;
    }
}

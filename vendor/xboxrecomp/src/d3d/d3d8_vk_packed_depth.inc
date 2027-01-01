/* Pack the two Vulkan aspects as the original Z24S8 word through a 0x3F
 * linear ABGR view. R is stencil and G, B, A are the three depth bytes in
 * increasing significance. Keep filtering on the resulting color texture.
 * Own work: djultra64. */

static int rt_packed_depth_pipeline(void)
{
    if(vk.packed_depth_pipe) return 1;

    uint32_t vs=shader_make(s_gamma_vs,1,"packed_depth_vs");
    uint32_t fs=shader_make(packed_depth_ps,0,"packed_depth_ps");
    if(!vs || !fs) return 0;
    const VkAttachmentDescription att={
        .format=VK_FORMAT_R8G8B8A8_UNORM,.samples=VK_SAMPLE_COUNT_1_BIT,
        .loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
    };
    const VkAttachmentReference color={0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkSubpassDescription subpass={
        .pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount=1,.pColorAttachments=&color
    };
    const VkRenderPassCreateInfo pass={
        .sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount=1,.pAttachments=&att,.subpassCount=1,.pSubpasses=&subpass
    };
    const VkDescriptorSetLayoutBinding bindings[]={
        {8,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL},
        {9,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL}
    };
    const VkDescriptorSetLayoutCreateInfo descriptors={
        .sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=2,.pBindings=bindings
    };
    const VkPipelineLayoutCreateInfo layout={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&vk.packed_depth_dsl
    };
    const VkPipelineShaderStageCreateInfo stages[]={
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage=VK_SHADER_STAGE_VERTEX_BIT,.module=vk.shaders[vs-1],.pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage=VK_SHADER_STAGE_FRAGMENT_BIT,.module=vk.shaders[fs-1],.pName="main"}
    };
    const VkPipelineVertexInputStateCreateInfo vi={.sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkPipelineInputAssemblyStateCreateInfo ia={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
    };
    const VkPipelineViewportStateCreateInfo viewport={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount=1,.scissorCount=1
    };
    const VkPipelineRasterizationStateCreateInfo raster={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode=VK_POLYGON_MODE_FILL,.lineWidth=1
    };
    const VkPipelineMultisampleStateCreateInfo ms={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples=VK_SAMPLE_COUNT_1_BIT
    };
    const VkPipelineColorBlendAttachmentState cb_att={.colorWriteMask=0xf};
    const VkPipelineColorBlendStateCreateInfo blend={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount=1,.pAttachments=&cb_att
    };
    const VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamic={
        .sType=VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount=2,.pDynamicStates=states
    };

    if(vkCreateRenderPass(vk.dev,&pass,NULL,&vk.packed_depth_pass)!=VK_SUCCESS
       || vkCreateDescriptorSetLayout(vk.dev,&descriptors,NULL,&vk.packed_depth_dsl)!=VK_SUCCESS
       || vkCreatePipelineLayout(vk.dev,&layout,NULL,&vk.packed_depth_pl)!=VK_SUCCESS)
        goto fail;
    const VkPipelineRenderingCreateInfo target = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount=1,.pColorAttachmentFormats=&att.format };
    const VkGraphicsPipelineCreateInfo pipe={
        .pNext=match_vk.enabled ? &target : NULL,
        .sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount=2,.pStages=stages,.pVertexInputState=&vi,.pInputAssemblyState=&ia,
        .pViewportState=&viewport,.pRasterizationState=&raster,.pMultisampleState=&ms,
        .pColorBlendState=&blend,.pDynamicState=&dynamic,
        .layout=vk.packed_depth_pl,.renderPass=match_vk.enabled ? VK_NULL_HANDLE : vk.packed_depth_pass
    };
    if(create_cached_pipeline(&pipe,&vk.packed_depth_pipe)==VK_SUCCESS)
        return 1;
fail:
    vkDestroyPipeline(vk.dev,vk.packed_depth_pipe,NULL);
    vkDestroyPipelineLayout(vk.dev,vk.packed_depth_pl,NULL);
    vkDestroyDescriptorSetLayout(vk.dev,vk.packed_depth_dsl,NULL);
    vkDestroyRenderPass(vk.dev,vk.packed_depth_pass,NULL);
    vk.packed_depth_pipe=VK_NULL_HANDLE;
    vk.packed_depth_pl=VK_NULL_HANDLE;
    vk.packed_depth_dsl=VK_NULL_HANDLE;
    vk.packed_depth_pass=VK_NULL_HANDLE;
    return 0;
}

/* Both aspects of a depth image, for the pass below. */
static void packed_depth_set(VkDescriptorSet set, VkImageView depth, VkImageView stencil)
{
    const VkDescriptorImageInfo views[]={
        {VK_NULL_HANDLE,depth,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {VK_NULL_HANDLE,stencil,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
    };
    const VkWriteDescriptorSet writes[]={
        {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=8,
         .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,.pImageInfo=&views[0]},
        {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=9,
         .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,.pImageInfo=&views[1]}
    };
    vkUpdateDescriptorSets(vk.dev,2,writes,0,NULL);
}

static void packed_depth_pass(VkFramebuffer fb, VkImageView view, VkDescriptorSet set, uint32_t w, uint32_t h)
{
    const VkViewport vp={0,0,(float)w,(float)h,0,1};
    const VkRect2D rect={{0,0},{w,h}};
    put_pass(vk.packed_depth_pass,fb,rect,view,VK_NULL_HANDLE);
    put_viewport(&vp);
    put_scissor(&rect);
    put_pipeline(vk.packed_depth_pipe);
    put_set(vk.packed_depth_pl,set,0,NULL);
    put_draw(3,1);
    put_pass_end();
}

static int rt_packed_depth_make(RtDepth *z)
{
    if(z->packed) return 1;
    if(!rt_packed_depth_pipeline()) return 0;

    RtPackedDepth *packed=calloc(1,sizeof *packed);
    if(!packed) return 0;
    VkTex *t=&packed->tex;
    while(!image_make_layers_budget(z->raster_width,z->raster_height,1,1,0,VK_FORMAT_R8G8B8A8_UNORM,
             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
             &t->img,&t->mem,&t->view,rt_available(),&packed->charge))
        if(!rt_evict(rt_active,z)) goto fail;
    const VkImageViewCreateInfo stencil={
        .sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=z->img,.viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=vk.depth_fmt,.subresourceRange={VK_IMAGE_ASPECT_STENCIL_BIT,0,1,0,1}
    };
    const VkFramebufferCreateInfo fb={
        .sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass=vk.packed_depth_pass,.attachmentCount=1,.pAttachments=&t->view,
        .width=z->raster_width,.height=z->raster_height,.layers=1
    };
    const VkDescriptorPoolSize size={VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,2};
    const VkDescriptorPoolCreateInfo pool={
        .sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&size
    };
    if(vkCreateImageView(vk.dev,&stencil,NULL,&packed->stencil_view)!=VK_SUCCESS
       || vkCreateFramebuffer(vk.dev,&fb,NULL,&packed->framebuffer)!=VK_SUCCESS
       || vkCreateDescriptorPool(vk.dev,&pool,NULL,&packed->pool)!=VK_SUCCESS)
        goto fail;
    const VkDescriptorSetAllocateInfo alloc={
        .sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=packed->pool,.descriptorSetCount=1,.pSetLayouts=&vk.packed_depth_dsl
    };
    if(vkAllocateDescriptorSets(vk.dev,&alloc,&packed->set)!=VK_SUCCESS) goto fail;
    packed_depth_set(packed->set,z->sample.view,packed->stencil_view);
    t->iface.lpVtbl=&g_tex_vtbl;
    t->ref=1;
    t->borrowed=1;
    t->width=z->w;
    t->height=z->h;
    t->format=D3DFMT_LIN_A8B8G8R8;
    packed->written=UINT64_MAX;
    z->packed=packed;
    rt_gpu_bytes+=packed->charge;
    return 1;
fail:
    rt_destroy_packed_depth(packed);
    return 0;
}

static int rt_snapshot_packed_depth(RtDepth *z)
{
    if(!rt_packed_depth_make(z)) return 0;
    RtPackedDepth *packed=z->packed;
    if(packed->written==z->life.written) return 1;

    frame_begin();
    if(!vk.frame_open) return 0;
    kept_copy(&packed->copied);
    pass_end();
    rt_depth_layout(z,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkImageLayout from=packed->written==UINT64_MAX?VK_IMAGE_LAYOUT_UNDEFINED:VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_layout(vk.cmd,packed->tex.img,VK_IMAGE_ASPECT_COLOR_BIT,from,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    packed_depth_pass(packed->framebuffer,packed->tex.view,packed->set,z->raster_width,z->raster_height);
    image_layout(vk.cmd,packed->tex.img,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rt_depth_layout(z,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    packed->written=z->life.written;
    return 1;
}

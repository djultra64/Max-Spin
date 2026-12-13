/* Synthetic 1440p probe. Timestamp the production upload and draw buffers
 * in their original submission, without changing a game binary. djultra64. */
static struct {
    VkDevice device;
    VkPhysicalDevice gpu;
    uint32_t family;
    VkCommandPool commands;
    VkCommandBuffer mark[2];
    VkQueryPool queries;
    uint64_t mask;
    double period;
    int recording, submitted;
} gpu_timer;

WSI_WRAP(VkResult, vkCreateDevice, (VkPhysicalDevice gpu, const VkDeviceCreateInfo *ci,
         const VkAllocationCallbacks *alloc, VkDevice *out))
{
    VkResult r=__real_vkCreateDevice(gpu,ci,alloc,out);
    if(r==VK_SUCCESS && ci->queueCreateInfoCount==1) {
        gpu_timer.device=*out;
        gpu_timer.gpu=gpu;
        gpu_timer.family=ci->pQueueCreateInfos[0].queueFamilyIndex;
    }
    return r;
}

static void gpu_timer_free(void)
{
    gpu_timer.recording=0;
    if(gpu_timer.commands) vkDestroyCommandPool(gpu_timer.device,gpu_timer.commands,NULL);
    if(gpu_timer.queries) vkDestroyQueryPool(gpu_timer.device,gpu_timer.queries,NULL);
    gpu_timer.commands=VK_NULL_HANDLE;
    gpu_timer.queries=VK_NULL_HANDLE;
}

static int gpu_timer_open(void)
{
    VkPhysicalDeviceProperties props;
    uint32_t count=0;
    if(!gpu_timer.gpu || !gpu_timer.device) return 2;
    vkGetPhysicalDeviceProperties(gpu_timer.gpu,&props);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu_timer.gpu,&count,NULL);
    if(count<=gpu_timer.family) return 2;
    VkQueueFamilyProperties *families=calloc(count,sizeof(*families));
    if(!families) return 2;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu_timer.gpu,&count,families);
    const uint32_t bits=count>gpu_timer.family ? families[gpu_timer.family].timestampValidBits : 0;
    free(families);
    gpu_timer.period=props.limits.timestampPeriod;
    if(!bits || bits>64 || !(gpu_timer.period>0.0)) {
        fputs("Timestamp queries unavailable on this graphics queue\n",stderr);
        return 77;
    }
    gpu_timer.mask=UINT64_MAX>>(64-bits);
    const VkQueryPoolCreateInfo qi={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=2};
    const VkCommandPoolCreateInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex=gpu_timer.family};
    VkQueryPool queries;
    VkCommandPool commands;
    if(vkCreateQueryPool(gpu_timer.device,&qi,NULL,&queries)!=VK_SUCCESS) return 2;
    gpu_timer.queries=queries;
    if(vkCreateCommandPool(gpu_timer.device,&ci,NULL,&commands)!=VK_SUCCESS) goto fail;
    gpu_timer.commands=commands;
    VkCommandBufferAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=gpu_timer.commands,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=2};
    if(vkAllocateCommandBuffers(gpu_timer.device,&ai,gpu_timer.mark)!=VK_SUCCESS) goto fail;
    for(unsigned i=0;i<2;i++) {
        VkCommandBuffer cb=gpu_timer.mark[i];
        VkCommandBufferBeginInfo bi={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if(vkBeginCommandBuffer(cb,&bi)!=VK_SUCCESS) goto fail;
        if(!i) vkCmdResetQueryPool(cb,gpu_timer.queries,0,2);
        vkCmdWriteTimestamp(cb,i?VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT:VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            gpu_timer.queries,i);
        if(vkEndCommandBuffer(cb)!=VK_SUCCESS) goto fail;
    }
    printf("Hardware timestamps valid_bits=%u ns_per_tick=%.6f\n",bits,gpu_timer.period);
    gpu_timer.recording=1;
    return 0;
fail:
    gpu_timer_free();
    return 2;
}

/* The renderer has already awaited the fence for this submission. Reading
 * either an old pair or an unready sample is a failure, never a zero time. */
static int gpu_timer_read(uint64_t *elapsed)
{
    uint64_t t[2];
    if(!gpu_timer.submitted ||
       vkGetQueryPoolResults(gpu_timer.device,gpu_timer.queries,0,2,sizeof t,t,
                             sizeof t[0],VK_QUERY_RESULT_64_BIT)!=VK_SUCCESS)
        return 0;
    gpu_timer.submitted=0;
    const double ns=(double)((t[1]-t[0]) & gpu_timer.mask)*gpu_timer.period;
    if(!(ns>0.0 && ns<1.0e19)) return 0;
    *elapsed=(uint64_t)(ns+0.5);
    return 1;
}

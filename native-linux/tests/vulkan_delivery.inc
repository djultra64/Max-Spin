/* Check the queue contract independently of how fast the driver completes
 * work. No delay is inserted into the driver. Own work: djultra64. */
#include "vulkan_gpu_timing.inc"

static struct {
    VkSemaphore acquired, ready, images[32];
    VkFence fence;
    uint32_t index;
    unsigned queued, waited, delivered, early, semaphores, freed;
    int expect_host, reject_present, reject_caps, reject_semaphore, lose_device;
    uint64_t entered_ns;
} delivery;

WSI_WRAP(VkResult, vkCreateSemaphore, (VkDevice dev, const VkSemaphoreCreateInfo *ci,
                                      const VkAllocationCallbacks *alloc, VkSemaphore *out))
{
    if(resize_test.active && resize_test.chains && delivery.reject_semaphore &&
       --delivery.reject_semaphore==0) {
        *out=VK_NULL_HANDLE;
        return delivery.lose_device ? VK_ERROR_DEVICE_LOST : VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    VkResult r=__real_vkCreateSemaphore(dev,ci,alloc,out);
    if(resize_test.active && resize_test.chains && r==VK_SUCCESS) ++delivery.semaphores;
    return r;
}

WSI_WRAP(void, vkDestroySemaphore, (VkDevice dev,VkSemaphore sem,const VkAllocationCallbacks *alloc))
{
    if(resize_test.active && sem) ++delivery.freed;
    __real_vkDestroySemaphore(dev,sem,alloc);
}

WSI_WRAP(VkResult, vkQueueSubmit, (VkQueue q,uint32_t n,const VkSubmitInfo *si,VkFence fence))
{
    if(resize_test.active && delivery.acquired) {
        CHECK(n==1 && si[0].waitSemaphoreCount==1 && si[0].pWaitSemaphores[0]==delivery.acquired,
              "window submission did not wait for its acquired image");
        CHECK(!delivery.fence, "previous submission never finished");
        delivery.fence=fence;
        delivery.acquired=VK_NULL_HANDLE;
        delivery.ready=si[0].signalSemaphoreCount==1?si[0].pSignalSemaphores[0]:VK_NULL_HANDLE;
        CHECK((delivery.ready!=VK_NULL_HANDLE)==!delivery.expect_host,
              "unexpected GPU or host synchronization for present");
        if(delivery.ready && delivery.index<32) {
            VkSemaphore *previous=&delivery.images[delivery.index];
            CHECK(!*previous || *previous==delivery.ready,"ready semaphore changed within a chain");
            for(unsigned i=0;i<32;i++) if(i!=delivery.index)
                CHECK(delivery.images[i]!=delivery.ready,"semaphore reused across images %u and %u",
                      i,delivery.index);
            *previous=delivery.ready;
        }
        ++delivery.queued;
    }
    if(gpu_timer.recording) {
        /* A single offscreen submission must cover this whole frame. Keep
         * its original fence and commands in queue order. */
        if(gpu_timer.submitted || !fence || n!=1 || si->commandBufferCount!=2 ||
           si->waitSemaphoreCount || si->signalSemaphoreCount || si->pNext) {
            fputs("Unexpected submission while recording GPU time\n",stderr);
            exit(2);
        }
        VkSubmitInfo timed=*si;
        VkCommandBuffer buffers[]={gpu_timer.mark[0],si->pCommandBuffers[0],
                                   si->pCommandBuffers[1],gpu_timer.mark[1]};
        timed.commandBufferCount=4;
        timed.pCommandBuffers=buffers;
        VkResult r=__real_vkQueueSubmit(q,1,&timed,fence);
        gpu_timer.submitted=r==VK_SUCCESS;
        return r;
    }
    return __real_vkQueueSubmit(q,n,si,fence);
}

WSI_WRAP(VkResult, vkWaitForFences, (VkDevice dev,uint32_t n,const VkFence *fences,VkBool32 all,
                                    uint64_t timeout))
{
    if(resize_test.active && n && delivery.fence && delivery.fence==fences[0]) {
        if(delivery.delivered<delivery.queued) ++delivery.early;
        CHECK((delivery.delivered<delivery.queued)==delivery.expect_host,
              "host fence wait in the wrong position");
        delivery.fence=VK_NULL_HANDLE;
        ++delivery.waited;
    }
    return __real_vkWaitForFences(dev,n,fences,all,timeout);
}

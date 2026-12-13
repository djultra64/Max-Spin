/* Submit failures must never be followed by a wait on an unsignaled fence.
 * Detached synthetic devices only. No game, save, audio or window. djultra64. */
#include "d3d8_xbox.h"
#include "d3d8_vk.h"
#include "d3d8_vk_rt.h"
#include "d3d8_readback.h"
#include "pc_vulkan.h"
#include "resource_epoch_api.h"
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int nv2a_executor_is_owner(void) { return 0; }
static uint64_t epoch;
int xbox_ContiguousEpoch(uint32_t a,uint32_t b,uint32_t *c,uint32_t *d,uint64_t *e)
{
    if (!epoch || a!=0x80100000u || b!=1) return 0;
    *c=a; *d=1536*1536*4; *e=epoch; return 1;
}
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *s) { (void)s;abort(); }

static int failure, submissions, waits, rejected, notices, pending, mapped_all;
static int32_t observed_result;
static void failed(const char *operation, int32_t result, void *user)
{
    (void)user;
    if (!operation || !*operation) abort();
    ++notices;
    observed_result = result;
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkQueueSubmit(VkQueue,uint32_t,const VkSubmitInfo*,VkFence);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkQueueSubmit(VkQueue queue,uint32_t n,
                                                   const VkSubmitInfo *si,VkFence fence)
{
    ++submissions;
    if ((failure == 1 && submissions == 1) ||
        ((failure == 2 || failure == 4) && submissions == 2) ||
        (failure == 6 && submissions == 3)) {
        rejected = 1;
        return VK_ERROR_DEVICE_LOST;
    }
    return __real_vkQueueSubmit(queue,n,si,fence);
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkWaitForFences(VkDevice,uint32_t,const VkFence*,VkBool32,uint64_t);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkWaitForFences(VkDevice dev,uint32_t n,const VkFence *f,
                                                    VkBool32 all,uint64_t ns)
{
    ++waits;
    if (rejected) {
        fputs("FAIL waited for a rejected submission\n",stderr);
        exit(90);
    }
    if ((failure == 3 || failure == 5 || failure == 8 || failure == 9 || failure == 14) && waits == 2) {
        if (ns == UINT64_MAX) {
            fputs("FAIL unbounded frame wait\n",stderr);
            exit(91);
        }
        pending = 1;
        return VK_TIMEOUT;
    }
    return __real_vkWaitForFences(dev,n,f,all,ns);
}

VKAPI_ATTR void VKAPI_CALL __real_vkDestroyBuffer(VkDevice,VkBuffer,const VkAllocationCallbacks *);
VKAPI_ATTR void VKAPI_CALL __real_vkDestroyImage(VkDevice,VkImage,const VkAllocationCallbacks *);
VKAPI_ATTR void VKAPI_CALL __wrap_vkDestroyImage(VkDevice dev,VkImage image,const VkAllocationCallbacks *cb)
{
    if (pending) {
        fputs("FAIL destroyed an image after a fence timeout\n",stderr);
        exit(93);
    }
    __real_vkDestroyImage(dev,image,cb);
}

static int pool_failure;
VKAPI_ATTR VkResult VKAPI_CALL __real_vkResetCommandPool(VkDevice,VkCommandPool,VkCommandPoolResetFlags);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkResetCommandPool(VkDevice d,VkCommandPool p,VkCommandPoolResetFlags f)
{
    if (pool_failure) return VK_ERROR_DEVICE_LOST;
    return __real_vkResetCommandPool(d,p,f);
}

#define BARRIER_ARGS VkCommandBuffer cmd,VkPipelineStageFlags src,VkPipelineStageFlags dst, \
    VkDependencyFlags flags,uint32_t n,const VkMemoryBarrier *m,uint32_t nb, \
    const VkBufferMemoryBarrier *b,uint32_t ni,const VkImageMemoryBarrier *i
VKAPI_ATTR void VKAPI_CALL __real_vkCmdPipelineBarrier(BARRIER_ARGS);
VKAPI_ATTR void VKAPI_CALL __wrap_vkCmdPipelineBarrier(BARRIER_ARGS)
{
    if (notices) {
        fputs("FAIL recorded another barrier after a device error\n",stderr);
        exit(94);
    }
    __real_vkCmdPipelineBarrier(cmd,src,dst,flags,n,m,nb,b,ni,i);
}
#undef BARRIER_ARGS

VKAPI_ATTR void VKAPI_CALL __wrap_vkDestroyBuffer(VkDevice dev,VkBuffer buffer,const VkAllocationCallbacks *cb)
{
    if (pending) {
        fputs("FAIL destroyed a buffer after a fence timeout\n",stderr);
        exit(92);
    }
    __real_vkDestroyBuffer(dev,buffer,cb);
}

VKAPI_ATTR VkResult VKAPI_CALL __real_vkMapMemory(VkDevice,VkDeviceMemory,VkDeviceSize,
                                                  VkDeviceSize,VkMemoryMapFlags,void **);
VKAPI_ATTR VkResult VKAPI_CALL __wrap_vkMapMemory(VkDevice dev,VkDeviceMemory mem,VkDeviceSize off,
                                                  VkDeviceSize size,VkMemoryMapFlags flags,void **p)
{
    mapped_all = !off && size == VK_WHOLE_SIZE;
    return __real_vkMapMemory(dev,mem,off,size,flags,p);
}

static int test_readback(void)
{
    if (failure==6) {
        PcVkFrame frame;
        PcVkPixels pixels={(const unsigned char *)"old",1};
        if (pc_vk_present(&frame)!=PC_VK_OFFSCREEN || pc_vk_read_rgba(&frame,&pixels)
            || pixels.rgba || pixels.pitch) return 8;
        return 0;
    }
    D3D8VkTarget desc={.color=0x80100000u,.format=0x0128,.width=33,.height=17,.color_pitch=192};
    if (d3d8_vk_rt_select(&desc)!=1) return 9;
    unsigned char dest[33*17*4];
    memset(dest,0xa5,sizeof dest);
    mapped_all=0;
    int rc=d3d8_vk_rt_readback(desc.color,dest,33*4);
    if (failure==7) return rc==1 && mapped_all ? 0 : 10;
    if (rc!=-1) {
        fputs("FAIL readback reported success on an incomplete transfer\n",stderr);
        return 11;
    }
    for (size_t i=0;i<sizeof dest;++i) if (dest[i]!=0xa5) return 12;
    if (d3d8_vk_rt_readback(desc.color,dest,33*4)!=-1) return 13;
    return 0;
}

static int test_retirement(void)
{
    const int ok = failure == 12 || failure == 13;
    const int reset = failure == 10 || failure == 11;
    D3D8VkTarget desc={.color=0x80100000u,.format=0x0128,.width=1536,.height=1536,.color_pitch=6144};
    if (failure == 8 || failure == 12 || failure == 14) {
        if (d3d8_readback_begin(3) != 1) return 20;
        if (failure == 14 && pc_vk_present(NULL) != PC_VK_FAILED) return 21;
        d3d8_readback_reset();
        d3d8_readback_reset();
    } else if (reset) {
        if (failure == 11 && (d3d8_vk_rt_select(&desc) != 1 ||
                              pc_vk_present(NULL) != PC_VK_OFFSCREEN)) return 22;
        pool_failure = 1;
        if (d3d8_vk_rt_select(failure == 10 ? &desc : NULL) != -1) return 23;
    } else {
        /* Two 9 MiB images in a 16 MiB pool force retirement. The first is
         * no longer a current allocation but its clear still names it. */
        epoch = 1;
        if (d3d8_vk_rt_select(&desc) != 1 || d3d8_vk_rt_select(NULL) != 1) return 24;
        epoch = 2;
        desc.color=0x81100000u;
        if (d3d8_vk_rt_select(&desc) != (ok ? 1 : -1)) return 25;
    }
    if (submissions != (failure == 10 ? 1 : 2) || waits != submissions) return 26;
    if (notices != !ok || observed_result != (ok ? VK_SUCCESS : reset ? VK_ERROR_DEVICE_LOST : VK_TIMEOUT)
        || pc_vk_ready() != ok) return 27;
    printf("PASS retirement case %d, %d submissions, %d waits, result %d\n",
           failure,submissions,waits,observed_result);
    return 0;
}

int main(int argc,char **argv)
{
    if (argc != 2) return 2;
    failure=atoi(argv[1]);
    if (failure < 0 || failure > 14) return 2;
    if (failure >= 8) {
#ifdef _WIN32
        if (_putenv_s("RECOMP_RT_BUDGET_MB","16")) return 2;
#else
        if (setenv("RECOMP_RT_BUDGET_MB","16",1)) return 2;
#endif
    }
    D3D8VkHost host={0};
    host.device_error=failed;
    d3d8_vk_set_host(&host);
    D3DPRESENT_PARAMETERS pp={.BackBufferWidth=96,.BackBufferHeight=54};
    IDirect3D8 *d3d=xbox_Direct3DCreate8(0);
    IDirect3DDevice8 *device=NULL;
    int made=d3d && !d3d->lpVtbl->CreateDevice(d3d,0,0,NULL,0,&pp,&device);
    if (made != (failure != 1)) return 3;
    if (made && failure >= 8) return test_retirement();
    if (made && failure>=4) {
        int rc=test_readback();
        if (rc) return rc;
    } else if (made) {
        int ok=!device->lpVtbl->Present(device,NULL,NULL,NULL,NULL);
        if (ok != (failure==0)) return 4;
        if (!ok && !device->lpVtbl->Present(device,NULL,NULL,NULL,NULL)) return 5;
    }
    if (submissions != (failure==1 ? 1:failure==6 ? 3:2) ||
        waits != (failure==1 ? 0:failure==2 || failure==4 ? 1:2)) return 6;
    int success=failure==0 || failure==7;
    if (notices != !success ||
        observed_result != (success ? VK_SUCCESS:failure==3 || failure==5 ? VK_TIMEOUT:VK_ERROR_DEVICE_LOST)) return 7;
    printf("PASS submit case %d, %d submissions, %d waits, result %d\n",failure,submissions,waits,observed_result);
    return 0;
}

/* Vulkan inventory only. No device, window, command or rendering. djultra64. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
typedef struct {
    VkPhysicalDeviceType type;
    uint32_t graphics, present;
    int swapchain;
} Adapter;
static Adapter adapters[16];
static uint32_t adapter_count, requests, versions[16];
static int changed, failed;
static Adapter *lookup(VkPhysicalDevice p) { return (Adapter *)(uintptr_t)p; }

VKAPI_ATTR VkResult VKAPI_CALL vkEnumeratePhysicalDevices(
    VkInstance instance, uint32_t *count, VkPhysicalDevice *devices)
{
    (void)instance;
    if (failed) return VK_ERROR_INITIALIZATION_FAILED;
    if (!devices) { *count = adapter_count; return VK_SUCCESS; }
    CHECK(*count >= adapter_count);
    for (uint32_t i=0; i<adapter_count; ++i) devices[i]=(VkPhysicalDevice)(uintptr_t)&adapters[i];
    *count=adapter_count;
    if (changed) { --changed; return VK_INCOMPLETE; }
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice p, VkPhysicalDeviceProperties *out)
{
    memset(out,0,sizeof *out);
    out->deviceType=lookup(p)->type;
    out->deviceID=(uint32_t)(lookup(p)-adapters);
    out->apiVersion=versions[out->deviceID];
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice p, uint32_t *n, VkQueueFamilyProperties *out)
{
    Adapter *a=lookup(p);
    CHECK(a->type==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || a->type==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU);
    if (out) {
        CHECK(*n>=20);
        memset(out,0,20*sizeof *out);
        for (uint32_t i=0;i<20;++i) {
            out[i].queueCount=1;
            out[i].queueFlags=(a->graphics & (1u<<i)) ? VK_QUEUE_GRAPHICS_BIT : VK_QUEUE_TRANSFER_BIT;
        }
    }
    *n=20;
}
VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceSupportKHR(
    VkPhysicalDevice p, uint32_t family, VkSurfaceKHR surface, VkBool32 *present)
{
    CHECK(surface!=VK_NULL_HANDLE && family<20);
    ++requests;
    *present=(lookup(p)->present >> family) & 1u;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(
    VkPhysicalDevice p, const char *layer, uint32_t *count, VkExtensionProperties *out)
{
    CHECK(!layer);
    if (out && lookup(p)->swapchain) {
        CHECK(*count);
        strcpy(out->extensionName,VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    *count=lookup(p)->swapchain ? 1 : 0;
    return VK_SUCCESS;
}
#include "pc_gpu.h"

static unsigned cases;
static void expect(int window, int surface, int index, uint32_t family)
{
    PcGpu gpu;
    requests=0;
    VkSurfaceKHR screen=surface ? (VkSurfaceKHR)(uintptr_t)1 : VK_NULL_HANDLE;
    int ok=pc_gpu_select(VK_NULL_HANDLE,screen,window,&gpu);
    if (!surface) CHECK(!requests);
    CHECK(ok==(index>=0));
    if (ok) {
        CHECK(lookup(gpu.device)==adapters+index);
        CHECK(gpu.properties.deviceID==(uint32_t)index);
        CHECK(gpu.family==family);
    } else CHECK(gpu.device==VK_NULL_HANDLE);
    ++cases;
}

int main(void)
{
    for (size_t i=0; i<16; ++i) versions[i]=VK_API_VERSION_1_1;
    const VkPhysicalDeviceType discrete=VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    const VkPhysicalDeviceType integrated=VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    expect(0,0,-1,0);
    adapters[0]=(Adapter){VK_PHYSICAL_DEVICE_TYPE_CPU,1,1,1};
    adapters[1]=(Adapter){VK_PHYSICAL_DEVICE_TYPE_OTHER,1,1,1};
    adapters[2]=(Adapter){VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU,1,1,1};
    adapter_count=3;
    expect(0,0,-1,0);
    expect(1,1,-1,0);
    adapters[3]=(Adapter){integrated,5,4,1};
    adapter_count=4;
    expect(0,0,3,0);
    expect(1,1,3,2);
    adapters[11]=(Adapter){discrete,1u<<19,1u<<19,1};
    adapter_count=12;
    expect(1,1,11,19);
    changed=1;
    expect(1,1,11,19);
    adapters[11].present=1;
    expect(1,1,3,2);
    expect(0,0,11,19);
    adapters[11].swapchain=0;
    expect(1,0,3,0);
    expect(0,0,11,19);
    adapters[11].graphics=0;
    expect(0,0,3,0);
    adapters[3].graphics=0;
    expect(0,0,-1,0);
    adapters[3]=(Adapter){integrated,1,1,1};
    adapters[7]=(Adapter){discrete,1,1,1};
    adapters[8]=(Adapter){discrete,2,2,1};
    expect(1,1,7,0);
    /* The runtime supplies a negative viewport height and does not enable
     * the Vulkan 1.0 maintenance or negative-height extensions. */
    versions[7]=VK_MAKE_VERSION(1,0,280);
    expect(1,1,8,1);
    versions[8]=VK_API_VERSION_1_0;
    expect(1,1,3,0);
    versions[3]=VK_API_VERSION_1_0;
    expect(0,0,-1,0);
    versions[7]=VK_MAKE_VERSION(1,3,0);
    expect(1,1,7,0);
    failed=1;
    expect(0,0,-1,0);
    printf("PASS %u GPU selection cases (inventory only)\n",cases);
    return 0;
}

/* Shared Vulkan adapter policy for Max Spin and its rendering tests.
 * Only physical graphics devices may render. Own work by djultra64. */
#ifndef MAXSPIN_PC_GPU_H
#define MAXSPIN_PC_GPU_H

#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    VkPhysicalDevice device;
    VkPhysicalDeviceProperties properties;
    uint32_t family;
    int portability;
} PcGpu;

/* A window may still be waiting for its first surface. The selected device
 * must support creating a swapchain when that surface becomes available. */
static inline int pc_gpu_extensions(VkPhysicalDevice device, int window, int *portability)
{
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(device, NULL, &count, NULL) != VK_SUCCESS)
        return 0;
    *portability = 0;
    if (!count) return !window;
    VkExtensionProperties *extensions = calloc(count, sizeof *extensions);
    if (!extensions) return 0;
    int swapchain = 0;
    VkResult status = vkEnumerateDeviceExtensionProperties(device, NULL, &count, extensions);
    if (status == VK_SUCCESS) {
        for (uint32_t i = 0; i < count; ++i) {
            const char *name = extensions[i].extensionName;
            if (!strcmp(name, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) swapchain = 1;
            if (!strcmp(name, "VK_KHR_portability_subset")) *portability = 1;
        }
    }
    free(extensions);
    return status == VK_SUCCESS && (!window || swapchain);
}

static inline uint32_t pc_gpu_queue(VkPhysicalDevice device, VkSurfaceKHR surface)
{
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, NULL);
    if (!count) return UINT32_MAX;
    VkQueueFamilyProperties *queues = calloc(count, sizeof *queues);
    if (!queues) return UINT32_MAX;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, queues);
    uint32_t index = UINT32_MAX;
    for (uint32_t i = 0; i < count; ++i) {
        if (!queues[i].queueCount || !(queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            continue;
        VkBool32 presents = VK_FALSE;
        if (surface && (vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &presents)
                        != VK_SUCCESS || !presents))
            continue;
        index = i;
        break;
    }
    free(queues);
    return index;
}

/* Keep loader order within a class. A discrete device that cannot present
 * on this output must not hide a capable integrated GPU. */
static inline int pc_gpu_select(VkInstance instance, VkSurfaceKHR surface, int window,
                                PcGpu *out)
{
    *out = (PcGpu){0};
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        uint32_t count = 0;
        if (vkEnumeratePhysicalDevices(instance, &count, NULL) != VK_SUCCESS || !count)
            return 0;
        VkPhysicalDevice *devices = calloc(count, sizeof *devices);
        if (!devices) return 0;
        VkResult status = vkEnumeratePhysicalDevices(instance, &count, devices);
        if (status != VK_SUCCESS) {
            free(devices);
            if (status == VK_INCOMPLETE) continue;
            return 0;
        }
        for (uint32_t i = 0; i < count; ++i) {
            PcGpu candidate = {.device = devices[i]};
            vkGetPhysicalDeviceProperties(candidate.device, &candidate.properties);
            VkPhysicalDeviceType type = candidate.properties.deviceType;
            if (type != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU &&
                (type != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU || out->device))
                continue;
            /* The renderer uses negative viewport heights without enabling
             * VK_KHR_maintenance1. Require the core behavior on the actual
             * adapter, even when the loader supports a newer Vulkan API. */
            if (candidate.properties.apiVersion < VK_API_VERSION_1_1)
                continue;
            if (!pc_gpu_extensions(candidate.device, window || surface, &candidate.portability))
                continue;
            candidate.family = pc_gpu_queue(candidate.device, surface);
            if (candidate.family == UINT32_MAX) continue;
            *out = candidate;
            if (type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) break;
        }
        free(devices);
        return out->device != VK_NULL_HANDLE;
    }
    return 0;
}

static inline int pc_gpu_choose(VkInstance instance, VkSurfaceKHR surface, int window,
                                PcGpu *out)
{
    if (!pc_gpu_select(instance, surface, window, out)) {
        fputs("[PC-GPU] Max Spin requires a discrete or integrated GPU with Vulkan 1.1 or newer. "
              "Check the graphics driver and display support.\n", stderr);
        return 0;
    }
    const VkPhysicalDeviceProperties *p = &out->properties;
    fprintf(stderr, "[PC-GPU] %s adapter=%s vendor=%04x device=%04x driver=%08x queue=%u\n",
            p->deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete" : "integrated",
            p->deviceName, p->vendorID, p->deviceID, p->driverVersion, out->family);
    return 1;
}

#endif

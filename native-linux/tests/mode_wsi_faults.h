/* Link-time failures, restricted to the window supervisor fixture. djultra64.
 * The only successful presents are submitted to the real driver. */
static int fault = -1, injected, surface_attempts, chains, formats_seen, caps_seen;
static int (*make_surface)(void *, void *, void *);
static VkCompositeAlphaFlagBitsKHR actual_alpha;

static int test_surface(void *instance, void *surface, void *user)
{
    ++surface_attempts;
    if (fault == 5 && !injected) { injected = 1; return 0; }
    return make_surface(instance, surface, user);
}

#define REAL_AND_WRAP(name, args) \
    VKAPI_ATTR VkResult VKAPI_CALL __real_##name args; \
    VKAPI_ATTR VkResult VKAPI_CALL __wrap_##name args

REAL_AND_WRAP(vkAcquireNextImageKHR, (VkDevice device, VkSwapchainKHR swap, uint64_t timeout,
                                     VkSemaphore semaphore, VkFence fence, uint32_t *index))
{
    if (fault == 0 && surface_attempts == 1) {
        injected = 1;
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    if (fault == 2 && !injected) { injected = 1; return VK_ERROR_OUT_OF_DATE_KHR; }
    return __real_vkAcquireNextImageKHR(device, swap, timeout, semaphore, fence, index);
}

REAL_AND_WRAP(vkGetPhysicalDeviceSurfaceFormatsKHR, (VkPhysicalDevice device, VkSurfaceKHR surface,
                                                   uint32_t *count, VkSurfaceFormatKHR *formats))
{
    ++formats_seen;
    if (fault == 4 && !injected) { injected = 1; *count = 0; return VK_SUCCESS; }
    return __real_vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, count, formats);
}

REAL_AND_WRAP(vkGetPhysicalDeviceSurfaceCapabilitiesKHR, (VkPhysicalDevice device, VkSurfaceKHR surface,
                                                         VkSurfaceCapabilitiesKHR *caps))
{
    VkResult r = __real_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, surface, caps);
    if (r != VK_SUCCESS) return r;
    ++caps_seen;
    if (fault == 6) {
        injected = 1;
        VkFlags bits = caps->supportedCompositeAlpha;
        actual_alpha = (VkCompositeAlphaFlagBitsKHR)(bits & (0u - bits));
        caps->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    } else if (fault == 7 && !injected) {
        injected = 1;
        return VK_ERROR_SURFACE_LOST_KHR;
    } else if (fault == 8 && !injected) {
        injected = 1;
        caps->currentExtent = (VkExtent2D){0,0};
    }
    return VK_SUCCESS;
}

REAL_AND_WRAP(vkCreateSwapchainKHR, (VkDevice device, const VkSwapchainCreateInfoKHR *info,
                                    const VkAllocationCallbacks *alloc, VkSwapchainKHR *swap))
{
    ++chains;
    VkSwapchainCreateInfoKHR ci = *info;
    if (fault == 3 && (!injected || info->presentMode != VK_PRESENT_MODE_FIFO_KHR)) {
        injected = 1;
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (fault == 4 && formats_seen < 2) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    if (fault == 6) {
        if (ci.compositeAlpha != VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)
            return VK_ERROR_INITIALIZATION_FAILED;
        ci.compositeAlpha = actual_alpha; /* translate back to the real display */
    }
    if (fault == 10 && !injected) { injected = 1; return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR; }
    return __real_vkCreateSwapchainKHR(device, &ci, alloc, swap);
}

REAL_AND_WRAP(vkGetSwapchainImagesKHR, (VkDevice device, VkSwapchainKHR swap, uint32_t *count,
                                       VkImage *images))
{
    if (fault == 9 && !injected && images) { injected = 1; return VK_INCOMPLETE; }
    return __real_vkGetSwapchainImagesKHR(device, swap, count, images);
}
#undef REAL_AND_WRAP

static int recovery_ok(void)
{
    if (fault < 0) return 1;
    fprintf(stderr, "MODE-WSI %d injected=%d surfaces=%d chains=%d\n",
            fault, injected, surface_attempts, chains);
    if (fault < 11 && !injected) return 0;
    switch (fault) {
    case 0: case 1: case 5: case 7: return surface_attempts >= 2;
    case 2: case 3: case 9: case 10: return chains >= 2;
    case 4: return formats_seen >= 2 && chains == 1;
    case 8: return caps_seen >= 2 && chains == 1;
    default: return 1;
    }
}

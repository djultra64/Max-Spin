/* When the images really reached the display, from VK_EXT_present_timing, and
 * the place of the 60 Hz clock that follows from it. Own work: djultra64.
 *
 * vkQueuePresentKHR returns long before the refresh that shows its image, and
 * a driver can keep one more image waiting without any sign of it in the times
 * of the queue. The results are collected once for each presentation, with no
 * wait and no thread. Without the extension, or for a window that does not
 * offer it, everything here stays unknown and presentation is as before. */

#include "pc_scanout_lock.h"

#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2) && defined(VK_KHR_get_surface_capabilities2)
#define SCANOUT_API 1
static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name);
#endif

enum { SCANOUT_FRAMES = 64, SCANOUT_WAITING = 48, SCANOUT_BATCH = 16 };

static struct {
    int device, chain;              /* available on each */
    int steer;                      /* the clock may follow the display */
    unsigned waiting;               /* presentations without a result */
    int local;                      /* times are on a clock of the display stage, */
    int64_t offset;                 /* this far behind the clock of the host, */
    uint64_t calibrated;            /* as compared then */
    uint64_t domain, serial;
    int64_t shift;                  /* of the clock, for the presentation being made */
    struct { uint64_t serial, present_id, queued, ready; int64_t shift; } frames[SCANOUT_FRAMES];
    PcScanoutLock lock;
    /* Since the last line. */
    PcPresentStats gaps;
    uint64_t delay_sum, delay_max, since;
    uint32_t shown, unseen, held, unasked, corrected;
    FILE *trace;                    /* RECOMP_SCANOUT_TRACE names a file with one row per image */
} scanout;

int64_t pc_vk_pace(int64_t shift_ns)
{
    scanout.shift = shift_ns;
    return scanout.chain && scanout.steer ? scanout.lock.wanted : shift_ns;
}

#ifdef SCANOUT_API
static PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR scanout_caps;
static PFN_vkSetSwapchainPresentTimingQueueSizeEXT scanout_size;
static PFN_vkGetSwapchainTimeDomainPropertiesEXT scanout_domains;
static PFN_vkGetSwapchainTimingPropertiesEXT scanout_refresh;
static PFN_vkGetPastPresentationTimingEXT scanout_times;
static PFN_vkGetCalibratedTimestampsKHR scanout_clocks;
#ifdef _WIN32
#define SCANOUT_CLOCK VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_KHR
#define SCANOUT_HOST_NS(t) ticks_ns((int64_t)(t))
#else
#define SCANOUT_CLOCK VK_TIME_DOMAIN_CLOCK_MONOTONIC_KHR
#define SCANOUT_HOST_NS(t) (t)
#endif

/* What a device needs, chained to its creation. RECOMP_SCANOUT=0 leaves it out. */
static struct {
    VkPhysicalDevicePresentId2FeaturesKHR id;
    VkPhysicalDevicePresentTimingFeaturesEXT timing;
} scanout_features = {
    { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR },
    { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT }
};

static unsigned scanout_extensions(const char **names, unsigned room)
{
    static const char *const needed[] = {
        VK_KHR_PRESENT_ID_2_EXTENSION_NAME, VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME,
        VK_EXT_PRESENT_TIMING_EXTENSION_NAME
    };
    enum { NEEDED = sizeof needed / sizeof needed[0] };
    const char *option = getenv("RECOMP_SCANOUT");
    if ((option && !strcmp(option, "0")) || room < NEEDED) return 0;
    scanout_caps = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)
        vkGetInstanceProcAddr(vk.inst, "vkGetPhysicalDeviceSurfaceCapabilities2KHR");
    const PFN_vkGetPhysicalDeviceFeatures2 features = (PFN_vkGetPhysicalDeviceFeatures2)
        vkGetInstanceProcAddr(vk.inst, "vkGetPhysicalDeviceFeatures2");
    if (!scanout_caps || !features) return 0;
    uint32_t count = 0;
    unsigned found = 0;
    vkEnumerateDeviceExtensionProperties(vk.phys, NULL, &count, NULL);
    VkExtensionProperties *all = count ? calloc(count, sizeof *all) : NULL;
    if (!all) return 0;
    vkEnumerateDeviceExtensionProperties(vk.phys, NULL, &count, all);
    for (unsigned i = 0; i < NEEDED; ++i) found += !!has_ext(all, count, needed[i]);
    free(all);
    if (found != NEEDED) return 0;
    VkPhysicalDeviceFeatures2 query = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &scanout_features.timing, {0} };
    scanout_features.timing.pNext = &scanout_features.id;
    scanout_features.id.pNext = NULL;
    features(vk.phys, &query);
    if (!scanout_features.id.presentId2 || !scanout_features.timing.presentTiming) return 0;
    scanout_features.timing.presentAtAbsoluteTime = scanout_features.timing.presentAtRelativeTime = VK_FALSE;
    memcpy(names, needed, sizeof needed);
    return NEEDED;
}

static void scanout_device(void)
{
    scanout_size = (PFN_vkSetSwapchainPresentTimingQueueSizeEXT)
        vkGetDeviceProcAddr(vk.dev, "vkSetSwapchainPresentTimingQueueSizeEXT");
    scanout_domains = (PFN_vkGetSwapchainTimeDomainPropertiesEXT)
        vkGetDeviceProcAddr(vk.dev, "vkGetSwapchainTimeDomainPropertiesEXT");
    scanout_refresh = (PFN_vkGetSwapchainTimingPropertiesEXT)
        vkGetDeviceProcAddr(vk.dev, "vkGetSwapchainTimingPropertiesEXT");
    scanout_times = (PFN_vkGetPastPresentationTimingEXT)
        vkGetDeviceProcAddr(vk.dev, "vkGetPastPresentationTimingEXT");
    scanout_clocks = (PFN_vkGetCalibratedTimestampsKHR)
        vkGetDeviceProcAddr(vk.dev, "vkGetCalibratedTimestampsKHR");
    scanout.device = scanout_size && scanout_domains && scanout_refresh && scanout_times && scanout_clocks;
    const char *trace = getenv("RECOMP_SCANOUT_TRACE");
    if (scanout.device && trace && *trace && (scanout.trace = fopen(trace, "a")) != NULL)
        fputs("serial,present_id,queued_ns,ready_ns,flip_ns,shift_ns,wanted_ns,told_ns\n", scanout.trace);
    /* Proven on Windows only. RECOMP_SCANOUT_CLOCK overrides either default. */
    const char *option = getenv("RECOMP_SCANOUT_CLOCK");
#ifdef _WIN32
    scanout.steer = !option || strcmp(option, "0");
#else
    scanout.steer = option && !strcmp(option, "1");
#endif
}

/* Flags for a new window chain, 0 if its surface cannot tell. */
static VkSwapchainCreateFlagsKHR scanout_flags(void)
{
    VkPresentTimingSurfaceCapabilitiesEXT timing = { .sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_SURFACE_CAPABILITIES_EXT };
    VkSurfaceCapabilitiesPresentId2KHR id = { VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_ID_2_KHR, &timing, VK_FALSE };
    VkSurfaceCapabilities2KHR caps = { .sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, .pNext = &id };
    const VkPhysicalDeviceSurfaceInfo2KHR info = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, NULL, vk.surface };
    if (!scanout.device || scanout_caps(vk.phys, &info, &caps) != VK_SUCCESS || !id.presentId2Supported
        || !timing.presentTimingSupported
        || !(timing.presentStageQueries & VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT)) return 0;
    return VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT | VK_SWAPCHAIN_CREATE_PRESENT_ID_2_BIT_KHR;
}

/* Compare the clock of the display stage with the one of the host. */
static int scanout_calibrate(uint64_t now)
{
    const VkSwapchainCalibratedTimestampInfoEXT stage = {
        VK_STRUCTURE_TYPE_SWAPCHAIN_CALIBRATED_TIMESTAMP_INFO_EXT, NULL, vk.swap,
        VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT, scanout.domain };
    const VkCalibratedTimestampInfoKHR clocks[2] = {
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, &stage, VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT },
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, NULL, SCANOUT_CLOCK } };
    uint64_t times[2] = {0}, deviation = 0;
    if (scanout_clocks(vk.dev, 2, clocks, times, &deviation) != VK_SUCCESS || !times[0] || deviation > 1000000)
        return 0;
    scanout.offset = (int64_t)(SCANOUT_HOST_NS(times[1]) - times[0]);
    scanout.calibrated = now;
    return 1;
}

/* The new chain is ready, made with these flags. */
static void scanout_begin(VkSwapchainCreateFlagsKHR flags)
{
    scanout.chain = 0;
    scanout.waiting = 0;
    scanout.gaps.last = 0;
    memset(scanout.frames, 0, sizeof scanout.frames);
    memset(&scanout.lock, 0, sizeof scanout.lock);
    if (!flags) return;
    VkTimeDomainKHR domains[16];
    uint64_t ids[16], counter;
    VkSwapchainTimeDomainPropertiesEXT list = {
        VK_STRUCTURE_TYPE_SWAPCHAIN_TIME_DOMAIN_PROPERTIES_EXT, NULL, 16, domains, ids };
    VkSwapchainTimingPropertiesEXT timing = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_TIMING_PROPERTIES_EXT };
    if (scanout_size(vk.dev, vk.swap, SCANOUT_FRAMES) != VK_SUCCESS
        || scanout_domains(vk.dev, vk.swap, &list, &counter) < VK_SUCCESS) return;
    for (uint32_t i = 0; i < list.timeDomainCount && !scanout.chain; ++i) {
        if (domains[i] != SCANOUT_CLOCK && domains[i] != VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT) continue;
        scanout.domain = ids[i];
        scanout.local = domains[i] != SCANOUT_CLOCK;
        scanout.offset = 0;
        scanout.chain = !scanout.local || scanout_calibrate(clock_ns());
    }
    if (!scanout.chain) {
        LOG("display times have no clock in common with the host");
        return;
    }
    /* The driver may not know it yet. The display mode is close enough. */
    if (scanout_refresh(vk.dev, vk.swap, &timing, &counter) != VK_SUCCESS) timing.refreshDuration = 0;
    uint64_t refresh = timing.refreshDuration;
    if (!refresh) {
        unsigned hz = s_have_host && s_host.refresh_hz ? s_host.refresh_hz(s_host.user) : 0;
        const unsigned nearest = (hz + 30u) / 60u * 60u;
        if (hz + 1u >= nearest && hz <= nearest + 1u) hz = nearest;     /* 59.94 is often 59 */
        refresh = hz ? UINT64_C(1000000000) / hz : 0;
    }
    pc_scanout_begin(&scanout.lock, refresh, scanout.shift);
    LOG("display times available, refresh %.3f ms, clock %s", (double)refresh / 1e6,
        scanout.steer ? pc_scanout_state(scanout.lock.state) : "off");
}

typedef struct {
    uint64_t id;
    VkPresentId2KHR ids;
    VkPresentTimingInfoEXT timing;
    VkPresentTimingsInfoEXT timings;
} ScanoutRequest;

/* Ask for the display time of the image about to be presented. */
static const void *scanout_request(ScanoutRequest *request)
{
    if (!scanout.chain) return NULL;
    if (scanout.waiting >= SCANOUT_WAITING) {   /* the driver would refuse the image itself */
        scanout.unasked++;
        return NULL;
    }
    *request = (ScanoutRequest){
        .id = ++scanout.serial,
        .ids = { VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR, NULL, 1, &request->id },
        .timing = { .sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT, .timeDomainId = scanout.domain,
                    .presentStageQueries = VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT },
        .timings = { VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT, &request->ids, 1, &request->timing }
    };
    return &request->timings;
}

/* The image was queued and, with one slot, its work has finished. */
static void scanout_queued(const ScanoutRequest *request, uint64_t queued_ns, uint64_t gpu_ns, int finished)
{
    if (!request->id || queued_ns == PC_VK_NS_UNKNOWN) return;
    const uint64_t now = clock_ns();
    /* With an image too many in the driver the fence also waits for the
     * display, so the time of the work itself is the better limit. */
    if (gpu_ns == PC_VK_NS_UNKNOWN || !gpu_ns) gpu_ns = atomic_load_explicit(&gpu_recent_ns, memory_order_relaxed);
    uint64_t ready = queued_ns + gpu_ns;
    if (finished && (!gpu_ns || now < ready)) ready = now;
    const unsigned i = request->id % SCANOUT_FRAMES;
    scanout.frames[i].serial = request->id;
    scanout.frames[i].present_id = gpu_present_id;
    scanout.frames[i].queued = queued_ns;
    scanout.frames[i].ready = ready;
    scanout.frames[i].shift = scanout.shift;
    scanout.waiting++;
}

static void scanout_result(uint64_t serial, uint64_t flip)
{
    const unsigned i = serial % SCANOUT_FRAMES;
    if (!serial || scanout.frames[i].serial != serial) return;
    scanout.frames[i].serial = 0;
    if (scanout.waiting) scanout.waiting--;
    const uint64_t told = flip;
    int wrong = 0;
    if (flip == PC_VK_NS_UNKNOWN) flip = 0;
    if (flip) {
        flip = pc_scanout_grid(&scanout.lock, flip, scanout.frames[i].ready, &wrong);
        scanout.corrected += flip != told;
        if (flip < scanout.frames[i].queued) flip = scanout.frames[i].queued;   /* the call returned late */
    }
    if (scanout.trace)
        fprintf(scanout.trace, "%llu,%llu,%llu,%llu,%llu,%lld,%lld,%llu\n", (unsigned long long)serial,
                (unsigned long long)scanout.frames[i].present_id, (unsigned long long)scanout.frames[i].queued,
                (unsigned long long)scanout.frames[i].ready, (unsigned long long)flip,
                (long long)scanout.frames[i].shift, (long long)scanout.lock.wanted, (unsigned long long)told);
    PcVkFrameEvent event = { .version = PC_VK_FRAME_EVENT_VERSION, .result = PC_VK_QUEUED,
                             .present_id = scanout.frames[i].present_id, .time_ns = PC_VK_NS_UNKNOWN,
                             .waited_ns = PC_VK_NS_UNKNOWN };
    if (!flip) {
        scanout.unseen++;
        event.kind = PC_VK_EVENT_UNSEEN;
    } else {
        const uint64_t ready = scanout.frames[i].ready, delay = flip - scanout.frames[i].queued;
        event.kind = PC_VK_EVENT_DISPLAYED;
        event.time_ns = flip;
        event.waited_ns = flip > ready ? flip - ready : 0;
        scanout.shown++;
        scanout.delay_sum += delay;
        if (delay > scanout.delay_max) scanout.delay_max = delay;
        scanout.held += scanout.lock.refresh
            && event.waited_ns > (uint64_t)(scanout.lock.refresh + pc_scanout_margin(&scanout.lock) / 2);
        pc_present_observe(&scanout.gaps, 1, (int64_t)flip);
        if (scanout.steer && (!wrong || scanout.lock.state == PC_SCANOUT_VARIABLE))
            pc_scanout_flip(&scanout.lock, flip, ready, scanout.frames[i].shift, scanout.shift);
    }
    pthread_mutex_lock(&gpu_lock);
    gpu_event(&event);
    pthread_mutex_unlock(&gpu_lock);
}

/* Take what the driver knows by now. Never waits. */
static void scanout_collect(void)
{
    if (!scanout.chain || !vk.swap || !scanout.waiting) return;
    VkPresentStageTimeEXT stages[SCANOUT_BATCH][4];
    VkPastPresentationTimingEXT times[SCANOUT_BATCH];
    for (unsigned i = 0; i < SCANOUT_BATCH; ++i)
        times[i] = (VkPastPresentationTimingEXT){ .sType = VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_EXT,
                                                  .presentStageCount = 4, .pPresentStages = stages[i] };
    const VkPastPresentationTimingInfoEXT info = { VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_INFO_EXT, NULL,
        VK_PAST_PRESENTATION_TIMING_ALLOW_OUT_OF_ORDER_RESULTS_BIT_EXT, vk.swap };
    VkPastPresentationTimingPropertiesEXT list = { .sType = VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_PROPERTIES_EXT,
        .presentationTimingCount = SCANOUT_BATCH, .pPresentationTimings = times };
    const uint64_t now = clock_ns();
    if (scanout.local && now - scanout.calibrated > UINT64_C(2000000000)) (void)scanout_calibrate(now);
    const VkResult result = scanout_times(vk.dev, &info, &list);
    if (result < VK_SUCCESS) {      /* the image itself is not affected */
        scanout.chain = 0;
        LOG("display times stopped (%d)", (int)result);
        return;
    }
    for (uint32_t i = 0; i < list.presentationTimingCount; ++i) {
        uint64_t flip = 0;
        if (times[i].timeDomainId == scanout.domain)
            for (uint32_t j = 0; j < times[i].presentStageCount && j < 4; ++j)
                if (stages[i][j].stage == VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT) flip = stages[i][j].time;
        if (flip) flip = scanout.local ? flip + (uint64_t)scanout.offset : SCANOUT_HOST_NS(flip);
        scanout_result(times[i].presentId, flip);
    }
}
#else
typedef struct { uint64_t id; } ScanoutRequest;
static unsigned scanout_extensions(const char **names, unsigned room) { (void)names; (void)room; return 0; }
static void scanout_device(void) {}
static VkSwapchainCreateFlagsKHR scanout_flags(void) { return 0; }
static void scanout_begin(VkSwapchainCreateFlagsKHR flags) { (void)flags; }
static const void *scanout_request(ScanoutRequest *request) { (void)request; return NULL; }
static void scanout_queued(const ScanoutRequest *request, uint64_t queued_ns, uint64_t gpu_ns, int finished)
{
    (void)request; (void)queued_ns; (void)gpu_ns; (void)finished;
}
static void scanout_collect(void) {}
#endif

/* The second half of the renderer's pacing line: what the display showed. */
static void scanout_text(char *text, size_t size)
{
    const uint64_t now = clock_ns();
    if (scanout.trace) fflush(scanout.trace);
    if (!scanout.chain) {
        snprintf(text, size, " screen=unknown");
        return;
    }
    const double seconds = scanout.since && now > scanout.since ? (double)(now - scanout.since) / 1e9 : 0;
    const PcPresentReport gaps = pc_present_finish(&scanout.gaps);
    snprintf(text, size, " screen=%.1f/s shown=%u unseen=%u screen_interval_ms p50=%.2f p95=%.2f max=%.2f"
             " delay_ms mean=%.2f max=%.2f held=%u unasked=%u corrected=%u clock=%s shift_ms=%.2f corrections=%u",
             seconds > 0 ? scanout.shown / seconds : 0, scanout.shown, scanout.unseen,
             (double)gaps.p50 / 1e6, (double)gaps.p95 / 1e6, (double)gaps.high / 1e6,
             scanout.shown ? (double)scanout.delay_sum / scanout.shown / 1e6 : 0, (double)scanout.delay_max / 1e6,
             scanout.held, scanout.unasked, scanout.corrected, scanout.steer ? pc_scanout_state(scanout.lock.state) : "off",
             (double)scanout.shift / 1e6, scanout.lock.corrections);
    scanout.since = now;
    scanout.delay_sum = scanout.delay_max = 0;
    scanout.shown = scanout.unseen = scanout.held = scanout.unasked = scanout.corrected = 0;
}

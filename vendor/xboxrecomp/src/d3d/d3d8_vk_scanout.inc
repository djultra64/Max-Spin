/* When the images left for the display, from VK_EXT_present_timing, and what
 * follows from it for the 60 Hz host clock. Own work: djultra64.
 *
 * vkQueuePresentKHR returns long before the refresh that shows its image, and a
 * driver can keep one more image waiting without any sign of it in the times of
 * the queue. The results are collected once for each presentation, with no wait
 * and no thread. Without the extension, or for a window that does not offer it,
 * everything here stays unknown and presentation is as before. So it is after
 * any failure that only concerns these times.
 *
 * The time is that of the first pixel leaving for the display. What the panel
 * does later, and whether the image differs from the last one, is not known. */

#include "pc_scanout_lock.h"

#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2) && defined(VK_KHR_get_surface_capabilities2) \
    && defined(VK_KHR_calibrated_timestamps)
#if VK_EXT_PRESENT_TIMING_SPEC_VERSION >= 3
#define SCANOUT_API 1
#endif
#endif

enum { SCANOUT_RECORDS = 64, SCANOUT_WAITING = 48, SCANOUT_BATCH = 16, SCANOUT_HELD = 8, SCANOUT_ROWS = 1000000 };
enum { RECORD_ASKED, RECORD_TIMED, RECORD_EMPTY };

typedef struct {
    uint64_t serial, present_id, source_id;
    uint64_t generation, expires;
    uint64_t called, queued, done;  /* done: when its work had finished at the latest, 0 if not known */
    uint64_t flip;                  /* as the driver gave it, on the clock of the host */
    int64_t shift;
    uint32_t picture;               /* PcVkPicture */
    uint8_t state, dead;            /* dead: its window chain is gone */
    uint8_t skipped;                /* images before it for which nobody asked */
} ScanoutRecord;

static struct {
    int device, chain;              /* available on each */
    int steer;                      /* the clock may be moved */
    VkSurfaceKHR refused;           /* a surface that failed with it */
    int local;                      /* times are on a clock of the display stage, */
    int64_t offset;                 /* this far behind the clock of the host, */
    uint64_t compared, retry;       /* as compared then. Not before retry again */
    unsigned retries;
    uint64_t domain, serial, generation;
    uint64_t asked, returned;       /* of this chain, by the driver */
    uint64_t mode_count, domain_count, mode_read;
    int64_t shift;                  /* of the clock, for the presentation being made */
    ScanoutRecord ring[SCANOUT_RECORDS];
    unsigned first, count;
    ScanoutRecord held[SCANOUT_HELD];   /* without a time, until the next one tells why */
    unsigned held_count;
    ScanoutRecord sure;             /* the last image with a certain time, serial 0 if none */
    PcScanoutLock lock;
    unsigned told, lines;
    /* Since the last line. */
    PcPresentStats gaps;
    uint64_t delay_sum, delay_max;
    uint64_t from, span_ns;         /* the last certain time, if all is known since then, */
    uint32_t span, tail;            /* images in span_ns, and doubtful ones after from */
    int skipped;
    uint32_t shown, doubtful, untimed, replaced, lost, unasked, extra;
    FILE *trace;                    /* RECOMP_SCANOUT_TRACE names a file with one row per image */
    unsigned rows;
} scanout;
static atomic_int scanout_hidden;
static atomic_int scanout_slow;     /* belongs to the display, survives a chain replacement */
static _Atomic uintptr_t scanout_output;
static _Atomic uint64_t scanout_local_generation;
static uint64_t (*scanout_generation_source)(int);
/* What the display did with the title's last images, by their numbers. */
enum { SCANOUT_TITLES = 32 };
static struct { uint64_t id, flip, generation; int outcome; } scanout_title[SCANOUT_TITLES];

void pc_vk_clock_connect(uint64_t (*generation)(int))
{
    scanout_generation_source = generation;
}

static uint64_t scanout_generation(int invalidate)
{
    if (scanout_generation_source) return scanout_generation_source(invalidate);
    if (invalidate) return ++scanout_local_generation;
    return scanout_local_generation;
}

void pc_vk_display_changed(void) { (void)scanout_generation(1); }
void pc_vk_display_mode(uint32_t num, uint32_t den, uintptr_t output)
{
    atomic_store(&scanout_output, output);
    atomic_store(&scanout_slow, pc_scanout_slow_mode(num, den));
    pc_vk_display_changed();
}
uintptr_t pc_vk_display_output(void) { return atomic_load(&scanout_output); }
uint64_t pc_vk_display_generation(void) { return scanout_generation(0); }

/* A nominally fixed mode can still have a variable measured rate. One flip
 * that happens to land on the grid does not make that grid reliable. */
static int scanout_fixed(void)
{
    return scanout.chain && !atomic_load(&scanout_hidden) && !scanout.lock.offered &&
           scanout.lock.mode == PC_SCANOUT_WAITING && scanout.lock.state != PC_SCANOUT_VARIABLE;
}

int pc_vk_title_shown(uint64_t present_id, uint64_t *flip_ns)
{
    const unsigned at = present_id % SCANOUT_TITLES;
    if (!present_id || !scanout_fixed()) return -1;
    if (scanout_title[at].id != present_id) return 0;
    if (scanout_title[at].generation != scanout_generation(0)) return -1;
    if (scanout_title[at].outcome != 1) return scanout_title[at].outcome;
    *flip_ns = scanout_title[at].flip;
    return 1;
}

int pc_vk_next_refresh(uint64_t after_ns, uint64_t *at_ns, uint64_t *refresh_ns)
{
    const PcScanoutLock *lock = &scanout.lock;
    const uint64_t refresh = lock->refresh > 0 ? (uint64_t)lock->refresh : 0, flip = scanout.sure.flip, now = clock_ns();
    if (!scanout_fixed() || !scanout.sure.serial || !refresh || scanout.sure.generation != scanout_generation(0) ||
        now > flip + PC_SCANOUT_FRESH) return 0;
    *refresh_ns = refresh;
    *at_ns = after_ns < flip ? flip - (flip - after_ns) / refresh * refresh : flip + ((after_ns - flip) / refresh + 1u) * refresh;
    return 1;
}

void pc_vk_display_visible(int visible)
{
    if (atomic_exchange(&scanout_hidden, !visible) != !visible) pc_vk_display_changed();
}

static int scanout_wanted(void)
{
    const char *option = getenv("RECOMP_SCANOUT");
    return !option || strcmp(option, "0");
}

/* One line for each change of what the clock does, and why. */
static void scanout_tell(void)
{
    if (scanout.told == scanout.lock.changes) return;
    scanout.told = scanout.lock.changes;
    if (!scanout.steer || scanout.lines >= 400) return;
    LOG("[SCANOUT-CLOCK] %s: %s, clock moved %.2f ms, refresh %.3f ms%s", pc_scanout_state(scanout.lock.state),
        scanout.lock.reason ? scanout.lock.reason : "", (double)scanout.shift / 1e6, (double)scanout.lock.refresh / 1e6,
        ++scanout.lines == 400 ? " (no more of these lines)" : "");
}

int pc_vk_pace(int64_t shift_ns, int64_t spent_ns, PcVkClockTarget *target)
{
    scanout.shift = shift_ns;
    scanout.lock.spent = spent_ns;
    if (!scanout.chain || !scanout.steer || scanout_hidden ||
        scanout.generation != scanout_generation(0)) return 0;
    const int move = pc_scanout_pace(&scanout.lock, shift_ns, clock_ns(), &target->shift_ns);
    scanout_tell();
    if (!move || !scanout.lock.good) return 0;
    target->generation = scanout.generation;
    target->expires_ns = scanout.lock.good + PC_SCANOUT_FRESH;
    return 1;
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
static int scanout_comparable;      /* the device can compare both clocks */

/* What a device needs, chained to its creation. RECOMP_SCANOUT=0 leaves it out. */
static struct {
    VkPhysicalDevicePresentId2FeaturesKHR id;
    VkPhysicalDevicePresentTimingFeaturesEXT timing;
} scanout_features = {
    { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR },
    { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT }
};

static int scanout_has(const VkExtensionProperties *all, uint32_t count, const char *name, uint32_t revision)
{
    for (uint32_t i = 0; i < count; ++i)
        if (!strcmp(all[i].extensionName, name)) return all[i].specVersion >= revision;
    return 0;
}

/* instance: VK_KHR_get_surface_capabilities2 was enabled. */
static unsigned scanout_extensions(int instance, const char **names, unsigned room)
{
    static const struct { const char *name; uint32_t revision; } needed[] = {
        { VK_KHR_PRESENT_ID_2_EXTENSION_NAME, 1 }, { VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME, 1 },
        { VK_EXT_PRESENT_TIMING_EXTENSION_NAME, 3 }
    };
    enum { NEEDED = sizeof needed / sizeof needed[0] };
    if (!instance || !scanout_wanted() || room < NEEDED) return 0;
    scanout_caps = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)
        vkGetInstanceProcAddr(vk.inst, "vkGetPhysicalDeviceSurfaceCapabilities2KHR");
    const PFN_vkGetPhysicalDeviceFeatures2 features = (PFN_vkGetPhysicalDeviceFeatures2)
        vkGetInstanceProcAddr(vk.inst, "vkGetPhysicalDeviceFeatures2");
    const PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR comparable =
        (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR)
        vkGetInstanceProcAddr(vk.inst, "vkGetPhysicalDeviceCalibrateableTimeDomainsKHR");
    if (!scanout_caps || !features) return 0;
    uint32_t count = 0;
    unsigned found = 0;
    if (vkEnumerateDeviceExtensionProperties(vk.phys, NULL, &count, NULL) != VK_SUCCESS) return 0;
    VkExtensionProperties *all = count ? calloc(count, sizeof *all) : NULL;
    if (!all) return 0;
    if (vkEnumerateDeviceExtensionProperties(vk.phys, NULL, &count, all) == VK_SUCCESS)
        for (unsigned i = 0; i < NEEDED; ++i) found += scanout_has(all, count, needed[i].name, needed[i].revision);
    free(all);
    if (found != NEEDED) return 0;
    VkPhysicalDeviceFeatures2 query = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &scanout_features.timing, {0} };
    scanout_features.timing.pNext = &scanout_features.id;
    scanout_features.id.pNext = NULL;
    features(vk.phys, &query);
    if (!scanout_features.id.presentId2 || !scanout_features.timing.presentTiming) return 0;
    scanout_features.timing.presentAtAbsoluteTime = scanout_features.timing.presentAtRelativeTime = VK_FALSE;
    VkTimeDomainKHR domains[16];
    uint32_t n = 16;
    int host = 0, stage = 0;
    if (comparable && comparable(vk.phys, &n, domains) == VK_SUCCESS)
        for (uint32_t i = 0; i < n; ++i) {
            host |= domains[i] == SCANOUT_CLOCK;
            stage |= domains[i] == VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT;
        }
    scanout_comparable = host && stage;
    for (unsigned i = 0; i < NEEDED; ++i) names[i] = needed[i].name;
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
    scanout.device = scanout_size && scanout_domains && scanout_refresh && scanout_times;
    scanout_comparable = scanout_comparable && scanout_clocks;
    const char *trace = getenv("RECOMP_SCANOUT_TRACE");
    if (scanout.device && trace && *trace && (scanout.trace = fopen(trace, "a")) != NULL)
        fputs("serial,present_id,called_ns,queued_ns,done_ns,flip_ns,shift_ns,picture,outcome\n", scanout.trace);
    const char *option = getenv("RECOMP_SCANOUT_CLOCK");
    scanout.steer = option && !strcmp(option, "1");
}

/* Flags for a new window chain, 0 if its surface cannot tell. */
static VkSwapchainCreateFlagsKHR scanout_flags(void)
{
    VkPresentTimingSurfaceCapabilitiesEXT timing = { .sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_SURFACE_CAPABILITIES_EXT };
    VkSurfaceCapabilitiesPresentId2KHR id = { VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_ID_2_KHR, &timing, VK_FALSE };
    VkSurfaceCapabilities2KHR caps = { .sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, .pNext = &id };
    const VkPhysicalDeviceSurfaceInfo2KHR info = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, NULL, vk.surface };
    if (!scanout.device || scanout.refused == vk.surface || scanout_caps(vk.phys, &info, &caps) != VK_SUCCESS
        || !id.presentId2Supported || !timing.presentTimingSupported
        || !(timing.presentStageQueries & VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT)) return 0;
    return VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT | VK_SWAPCHAIN_CREATE_PRESENT_ID_2_BIT_KHR;
}

static void scanout_release(const ScanoutRecord *replacement);

/* Retain the driver's outstanding credit count until the reports arrive.
 * Retire their host records as untimed, without crossing a timing boundary. */
static void scanout_reset_records(uint64_t generation)
{
    scanout.generation = generation;
    scanout_release(NULL);
    scanout.sure.serial = scanout.from = 0;
    scanout.tail = 0;
    scanout.skipped = 0;
    for (unsigned i = 0; i < scanout.count; ++i)
        scanout.ring[(scanout.first + i) % SCANOUT_RECORDS].dead = 1;
}

static void scanout_sync(void)
{
    const uint64_t generation = scanout_generation(0);
    if (generation == scanout.generation) return;
    scanout_reset_records(generation);
    pc_scanout_begin(&scanout.lock, "the window or its display changed");
    scanout_tell();
    scanout.mode_read = scanout.compared = scanout.retry = 0;
}

/* These times failed in some way. This surface goes on without them. */
static void scanout_refuse(const char *what, int result)
{
    if (scanout.refused == vk.surface) return;
    scanout.refused = vk.surface;
    scanout.chain = 0;
    scanout_reset_records(scanout_generation(1));
    LOG("display times are off for this window: %s (%d)", what, result);
}

/* Compare the clock of the display stage with the one of the host. */
static int scanout_compare(uint64_t now)
{
    const VkSwapchainCalibratedTimestampInfoEXT stage = {
        VK_STRUCTURE_TYPE_SWAPCHAIN_CALIBRATED_TIMESTAMP_INFO_EXT, NULL, vk.swap,
        VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT, scanout.domain };
    const VkCalibratedTimestampInfoKHR clocks[2] = {
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, &stage, VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT },
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, NULL, SCANOUT_CLOCK } };
    uint64_t times[2] = {0}, deviation = 0;
    if (scanout_clocks(vk.dev, 2, clocks, times, &deviation) == VK_SUCCESS && times[0] && deviation <= 1000000) {
        scanout.offset = (int64_t)(SCANOUT_HOST_NS(times[1]) - times[0]);
        scanout.compared = now;
        scanout.retries = 0;
        scanout.retry = now + UINT64_C(2000000000);
        return 1;
    }
    scanout.retries += scanout.retries < 5;
    scanout.retry = now + (UINT64_C(1000000000) << scanout.retries);
    return 0;
}

/* The clock the driver uses for its times. One of the host needs no comparison. */
static int scanout_domain(void)
{
    VkTimeDomainKHR domains[16];
    uint64_t ids[16];
    VkSwapchainTimeDomainPropertiesEXT list = {
        VK_STRUCTURE_TYPE_SWAPCHAIN_TIME_DOMAIN_PROPERTIES_EXT, NULL, 16, domains, ids };
    if (scanout_domains(vk.dev, vk.swap, &list, &scanout.domain_count) < VK_SUCCESS) return 0;
    for (int local = 0; local < 2; ++local)
        for (uint32_t i = 0; i < list.timeDomainCount; ++i) {
            if (domains[i] != (local ? VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT : SCANOUT_CLOCK)
                || (local && !scanout_comparable)) continue;
            scanout.domain = ids[i];
            scanout.local = local;
            scanout.offset = 0;
            if (!local || scanout_compare(clock_ns())) return 1;
        }
    return 0;
}

static void scanout_mode(uint64_t now)
{
    VkSwapchainTimingPropertiesEXT mode = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_TIMING_PROPERTIES_EXT };
    uint64_t counter = scanout.mode_count;
    const VkResult result = scanout_refresh(vk.dev, vk.swap, &mode, &counter);
    scanout.mode_read = now;
    if (result == VK_SUCCESS) scanout.mode_count = counter;
    else mode.refreshDuration = mode.refreshInterval = 0;   /* VK_NOT_READY: asked again later */
    const int moving = pc_scanout_moving(&scanout.lock);
    const int64_t offered = scanout.lock.offered, refresh = scanout.lock.refresh;
    pc_scanout_mode(&scanout.lock, mode.refreshDuration, mode.refreshInterval);
    if ((moving && !pc_scanout_moving(&scanout.lock)) || offered != scanout.lock.offered ||
        (refresh && !scanout.lock.refresh)) {
        scanout_reset_records(scanout_generation(1));
        scanout.lock.flip = 0;
    }
    scanout_tell();
}

/* The new chain is ready, made with these flags. */
static void scanout_begin(VkSwapchainCreateFlagsKHR flags)
{
    const int before = scanout.chain;
    scanout.chain = 0;
    scanout_reset_records(scanout_generation(1));
    scanout.asked = scanout.returned = 0;
    scanout.mode_count = scanout.domain_count = scanout.mode_read = 0;
    scanout.compared = scanout.retry = 0;
    if (!flags) {
        if (before) LOG("display times are not offered for this window");
        return;
    }
    const VkResult size = scanout_size(vk.dev, vk.swap, SCANOUT_RECORDS);
    if (size != VK_SUCCESS) {
        scanout_refuse("no room for them", (int)size);
        return;
    }
    if (!scanout_domain()) {
        scanout_refuse("no clock in common with the host", 0);
        return;
    }
    scanout.chain = 1;
    pc_scanout_begin(&scanout.lock, "new window images");
    const uint64_t now = clock_ns();
    LOG("display times available, first pixel out, %s clock, steering %s",
        scanout.local ? "compared" : "host", scanout.steer ? "on" : "off");
    scanout_mode(now);
    LOG("display refresh %.3f ms, %s", (double)scanout.lock.refresh / 1e6,
        scanout.lock.refresh ? "fixed" : scanout.lock.mode == PC_SCANOUT_VARIABLE ? "variable" : "not known yet");
    scanout.mode_read = 0;          /* again after the first image */
}

typedef struct {
    uint64_t id, called, generation;
    VkPresentId2KHR ids;
    VkPresentTimingInfoEXT timing;
    VkPresentTimingsInfoEXT timings;
} ScanoutRequest;

/* Ask for the display time of the image about to be presented. */
static const void *scanout_request(ScanoutRequest *request)
{
    if (!scanout.chain || scanout_hidden) return NULL;
    scanout_sync();
    if (scanout.count == SCANOUT_RECORDS || scanout.asked - scanout.returned >= SCANOUT_WAITING) {
        scanout.unasked++;          /* the driver would refuse the image itself */
        scanout.skipped = 1;
        return NULL;
    }
    *request = (ScanoutRequest){
        .id = ++scanout.serial, .generation = scanout.generation,
        .called = clock_ns(),
        .ids = { VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR, NULL, 1, &request->id },
        .timing = { .sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT, .timeDomainId = scanout.domain,
                    .presentStageQueries = VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT },
        .timings = { VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT, &request->ids, 1, &request->timing }
    };
    return &request->timings;
}

/* The image was queued. gpu_ns is the measured time of its work, if its fence
 * was awaited here. Work that did not have to wait began before the call, so it
 * was done at the latest that long after the call returned. */
static void scanout_queued(const ScanoutRequest *request, uint64_t queued_ns, uint64_t gpu_ns, int finished)
{
    if (!scanout.chain) return;
    const uint64_t now = clock_ns();
    pc_scanout_queued(&scanout.lock, queued_ns == PC_VK_NS_UNKNOWN ? now : queued_ns);
    if (!request->id) return;
    scanout.asked++;
    if (scanout.count == SCANOUT_RECORDS) return;
    const int measured = finished && gpu_ns && gpu_ns != PC_VK_NS_UNKNOWN && queued_ns != PC_VK_NS_UNKNOWN;
    scanout.ring[(scanout.first + scanout.count++) % SCANOUT_RECORDS] = (ScanoutRecord){
        .generation = request->generation, .expires = request->called + PC_SCANOUT_FRESH,
        .serial = request->id, .present_id = gpu_present_id, .source_id = gpu_source_id,
        .called = request->called, .queued = queued_ns == PC_VK_NS_UNKNOWN ? now : queued_ns,
        .done = !measured ? 0 : queued_ns + gpu_ns < now ? queued_ns + gpu_ns : now,
        .shift = scanout.shift, .picture = gpu_picture, .state = RECORD_ASKED, .skipped = (uint8_t)scanout.skipped
    };
    scanout.skipped = 0;
}

static void scanout_emit(uint32_t kind, const ScanoutRecord *r, int certain, uint64_t gap,
                         const ScanoutRecord *replacement)
{
    static const char *const names[] = { "replaced", "no_time" };
    PcVkFrameEvent event = { .version = PC_VK_FRAME_EVENT_VERSION, .result = PC_VK_QUEUED, .kind = kind,
                             .present_id = r->present_id, .serial = r->serial, .source_id = r->source_id,
                             .picture = r->picture, .certain = (uint32_t)certain, .time_ns = PC_VK_NS_UNKNOWN,
                             .queued_ns = r->queued, .waited_ns = PC_VK_NS_UNKNOWN, .display_gap_ns = gap };
    if (kind == PC_VK_EVENT_DISPLAYED) {
        event.time_ns = r->flip;
        if (certain && r->done) event.waited_ns = r->flip > r->done ? r->flip - r->done : 0;
    }
    if (r->picture == PC_VK_PICTURE_TITLE && r->present_id) {
        const unsigned at = r->present_id % SCANOUT_TITLES;
        scanout_title[at].id = r->present_id;
        scanout_title[at].flip = r->flip;
        scanout_title[at].generation = r->generation;
        scanout_title[at].outcome = kind == PC_VK_EVENT_DISPLAYED && certain ? 1 : -1;
        /* The following intermediate names this original. Do not infer
         * which image replaced which across an untimed run or a cut. */
        if (replacement && replacement->picture == PC_VK_PICTURE_BETWEEN &&
            replacement->source_id == r->present_id && replacement->generation == r->generation &&
            scanout_fixed()) scanout_title[at].outcome = PC_VK_TITLE_REPLACED;
    }
    if (scanout.trace && scanout.rows < SCANOUT_ROWS) {
        scanout.rows++;
        fprintf(scanout.trace, "%llu,%llu,%llu,%llu,%llu,%llu,%lld,%u,%s\n", (unsigned long long)r->serial,
                (unsigned long long)r->present_id, (unsigned long long)r->called, (unsigned long long)r->queued,
                (unsigned long long)r->done, (unsigned long long)r->flip, (long long)r->shift, r->picture,
                kind == PC_VK_EVENT_DISPLAYED ? certain ? "certain" : "doubtful"
                                              : names[kind == PC_VK_EVENT_UNTIMED]);
    }
    pthread_mutex_lock(&gpu_lock);
    gpu_event(&event);
    pthread_mutex_unlock(&gpu_lock);
}

/* Images without a time. They were replaced only if the ones around them were
 * shown at two refreshes in a row, which leaves none for them. */
static void scanout_release(const ScanoutRecord *replacement)
{
    for (unsigned i = 0; i < scanout.held_count; ++i)
        scanout_emit(replacement ? PC_VK_EVENT_UNSEEN : PC_VK_EVENT_UNTIMED, &scanout.held[i], 0, PC_VK_NS_UNKNOWN,
                     scanout.held_count == 1 ? replacement : NULL);
    if (replacement) scanout.replaced += scanout.held_count;
    else if (scanout.held_count) {
        scanout.untimed += scanout.held_count;
        scanout.from = 0;           /* perhaps shown, perhaps not: no rate over this */
        scanout.tail = 0;
    }
    scanout.held_count = 0;
}

/* One image, in the order they were presented. */
static void scanout_result(const ScanoutRecord *r, uint64_t now)
{
    int certain = 0;
    if (r->dead || r->generation != scanout_generation(0) || now >= r->expires || scanout_hidden) {
        scanout_release(NULL);
        scanout.sure.serial = scanout.from = 0;
        scanout.tail = 0;
        scanout_emit(PC_VK_EVENT_UNTIMED, r, 0, PC_VK_NS_UNKNOWN, NULL);
        ++scanout.untimed;
        if (!r->dead) pc_scanout_expire(&scanout.lock);
        return;
    }
    if (r->skipped) {
        scanout_release(NULL);
        scanout.sure.serial = scanout.from = 0;
        scanout.tail = 0;
    }
    if (r->state != RECORD_TIMED) {
        if (scanout.held_count == SCANOUT_HELD) {
            scanout_release(NULL);
            scanout.sure.serial = 0;
        }
        scanout.held[scanout.held_count++] = *r;
    } else {
        const uint64_t done = r->done ? r->done : r->queued;
        certain = pc_scanout_certain(&scanout.lock, r->flip, r->called, done, now)
            && (!scanout.sure.serial || r->flip > scanout.sure.flip);
        uint64_t gap = PC_VK_NS_UNKNOWN;
        if (certain && scanout.sure.serial && scanout.sure.serial + 1u + scanout.held_count == r->serial)
            gap = r->flip - scanout.sure.flip;
        const int replaced = gap != PC_VK_NS_UNKNOWN && scanout.lock.refresh
            && gap < (uint64_t)scanout.lock.refresh * 3u / 2u;
        if (scanout.held_count && !replaced) gap = PC_VK_NS_UNKNOWN;
        scanout_release(replaced ? r : NULL);
        scanout.shown += (uint32_t)certain;
        scanout.doubtful += (uint32_t)!certain;
        scanout.tail += scanout.from && !certain;
        if (certain) {
            if (scanout.from) {
                scanout.span_ns += r->flip - scanout.from;
                scanout.span += scanout.tail + 1u;
            }
            scanout.from = r->flip;
            scanout.tail = 0;
            const uint64_t delay = r->flip > r->queued ? r->flip - r->queued : 0;
            scanout.delay_sum += delay;
            if (delay > scanout.delay_max) scanout.delay_max = delay;
            if (r->done && scanout.lock.refresh && r->flip > r->done
                && r->flip - r->done > (uint64_t)scanout.lock.refresh + PC_SCANOUT_EXTRA) scanout.extra++;
            if (gap != PC_VK_NS_UNKNOWN) {
                scanout.gaps.last = (int64_t)scanout.sure.flip;
                pc_present_observe(&scanout.gaps, 1, (int64_t)r->flip);
            }
            scanout.sure = *r;
        } else scanout.sure.serial = 0;
        scanout_emit(PC_VK_EVENT_DISPLAYED, r, certain, gap, NULL);
    }
    if (!scanout.steer) return;
    pc_scanout_image(&scanout.lock, certain && r->done, r->queued,
                     r->flip > r->done ? (int64_t)(r->flip - r->done) : 0, scanout.shift, now);
    scanout_tell();
}

/* Take what the driver knows by now, after the presentation itself was
 * reported. Never waits. */
static void scanout_poll(uint64_t now)
{
    VkPresentStageTimeEXT stages[SCANOUT_BATCH][4];
    VkPastPresentationTimingEXT times[SCANOUT_BATCH];
    for (unsigned i = 0; i < SCANOUT_BATCH; ++i)
        times[i] = (VkPastPresentationTimingEXT){ .sType = VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_EXT,
                                                  .presentStageCount = 4, .pPresentStages = stages[i] };
    const VkPastPresentationTimingInfoEXT info = { VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_INFO_EXT, NULL,
        VK_PAST_PRESENTATION_TIMING_ALLOW_OUT_OF_ORDER_RESULTS_BIT_EXT, vk.swap };
    VkPastPresentationTimingPropertiesEXT list = { .sType = VK_STRUCTURE_TYPE_PAST_PRESENTATION_TIMING_PROPERTIES_EXT,
        .presentationTimingCount = SCANOUT_BATCH, .pPresentationTimings = times };
    const VkResult result = scanout_times(vk.dev, &info, &list);
    if (result == VK_ERROR_DEVICE_LOST) {
        pc_vk_display_changed();
        device_ok(result, "read display times");
        return;
    }
    if (result < VK_SUCCESS) {      /* the images themselves are not affected */
        scanout_refuse("they cannot be read", (int)result);
        return;
    }
    scanout_sync();
    if (list.timeDomainsCounter != scanout.domain_count) {
        scanout_reset_records(scanout_generation(1));
        pc_scanout_begin(&scanout.lock, "display clock changed");
        scanout.mode_read = scanout.compared = 0;
        if (!scanout_domain()) {
            scanout_refuse("no clock in common with the host any more", 0);
            return;
        }
    }
    if (!scanout.mode_read || list.timingPropertiesCounter != scanout.mode_count ||
        now - scanout.mode_read > UINT64_C(2000000000)) scanout_mode(now);
    if (scanout.local && now >= scanout.retry && !scanout_compare(now)) {
        scanout.compared = 0;
        scanout_reset_records(scanout_generation(1));
        pc_scanout_reset(&scanout.lock, "clock comparison failed");
    }
    for (uint32_t i = 0; i < list.presentationTimingCount; ++i) {
        if (!times[i].reportComplete) continue;
        scanout.returned += scanout.returned < scanout.asked;
        ScanoutRecord *r = NULL;
        for (unsigned j = 0; j < scanout.count && !r; ++j) {
            ScanoutRecord *at = &scanout.ring[(scanout.first + j) % SCANOUT_RECORDS];
            if (!at->dead && at->state == RECORD_ASKED && at->serial == times[i].presentId) r = at;
        }
        if (!r) continue;           /* given up before */
        r->state = RECORD_EMPTY;
        if (times[i].timeDomainId != scanout.domain
            || (scanout.local && !scanout.compared)) continue;
        for (uint32_t j = 0; j < times[i].presentStageCount && j < 4; ++j)
            if (stages[i][j].stage == VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT && stages[i][j].time) {
                r->flip = scanout.local ? stages[i][j].time + (uint64_t)scanout.offset : SCANOUT_HOST_NS(stages[i][j].time);
                r->state = RECORD_TIMED;
            }
    }
}

static void scanout_collect(void)
{
    scanout_sync();
    if (scanout.chain && vk.swap && !vk.device_failed && scanout.asked) scanout_poll(clock_ns());
    const uint64_t now = clock_ns();
    while (scanout.count) {
        ScanoutRecord *r = &scanout.ring[scanout.first];
        if (r->state == RECORD_ASKED && !r->dead) {
            if (now < r->expires) break;
            scanout.lost++;
        }
        scanout_result(r, now);
        scanout.first = (scanout.first + 1u) % SCANOUT_RECORDS;
        scanout.count--;
    }
    if (!scanout.chain && scanout.held_count) scanout_release(NULL);
}
#else
typedef struct { uint64_t id; } ScanoutRequest;
static unsigned scanout_extensions(int instance, const char **names, unsigned room)
{
    (void)instance; (void)names; (void)room;
    return 0;
}
static void scanout_device(void) {}
static VkSwapchainCreateFlagsKHR scanout_flags(void) { return 0; }
static void scanout_refuse(const char *what, int result) { (void)what; (void)result; }
static void scanout_begin(VkSwapchainCreateFlagsKHR flags) { (void)flags; }
static const void *scanout_request(ScanoutRequest *request) { (void)request; return NULL; }
static void scanout_queued(const ScanoutRequest *request, uint64_t queued_ns, uint64_t gpu_ns, int finished)
{
    (void)request; (void)queued_ns; (void)gpu_ns; (void)finished;
}
static void scanout_collect(void) {}
#endif

/* The second half of the renderer's pacing line: what left for the display. The
 * rate comes from those times themselves, so it does not matter when a result
 * arrived. */
static void scanout_text(char *text, size_t size)
{
    *text = 0;
    if (!scanout_wanted()) return;
    if (scanout.trace) fflush(scanout.trace);
    if (!scanout.chain) {
        snprintf(text, size, " screen=unknown");
        return;
    }
    const uint32_t results = scanout.shown + scanout.doubtful + scanout.replaced + scanout.untimed;
    const PcPresentReport gaps = pc_present_finish(&scanout.gaps);
    char rate[32] = "unknown";
    if (scanout.span_ns) snprintf(rate, sizeof rate, "%.1f/s", scanout.span * 1e9 / (double)scanout.span_ns);
    snprintf(text, size, " screen=%s results=%u certain=%u doubtful=%u replaced=%u no_time=%u lost=%u unasked=%u"
             " pending=%u screen_interval_ms p50=%.2f p95=%.2f max=%.2f delay_ms mean=%.2f max=%.2f"
             " waited_extra=%u clock=%s moved_ms=%.2f corrections=%u returns=%u misses=%u",
             rate, results, scanout.shown, scanout.doubtful, scanout.replaced, scanout.untimed, scanout.lost,
             scanout.unasked, scanout.count, (double)gaps.p50 / 1e6, (double)gaps.p95 / 1e6, (double)gaps.high / 1e6,
             scanout.shown ? (double)scanout.delay_sum / scanout.shown / 1e6 : 0, (double)scanout.delay_max / 1e6,
             scanout.extra, scanout.steer ? pc_scanout_state(scanout.lock.state) : "off",
             (double)scanout.shift / 1e6, scanout.lock.corrections, scanout.lock.returns,
             scanout.lock.misses);
    scanout.span = 0;
    scanout.span_ns = 0;
    scanout.delay_sum = scanout.delay_max = 0;
    scanout.shown = scanout.doubtful = scanout.untimed = scanout.replaced = 0;
    scanout.lost = scanout.unasked = scanout.extra = 0;
}

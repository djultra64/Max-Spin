"""What the renderer makes of the display times of a driver. No device: the
driver here is a table that answers late, out of order or not at all.
Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import pytest


SDK = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src'
SOURCE = r'''
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "d3d/pc_present_stats.h"
#include "d3d/pc_vulkan.h"

/* What d3d8_vk.c has before this part of it. */
static struct {
    VkInstance inst; VkPhysicalDevice phys; VkDevice dev; VkSurfaceKHR surface; VkSwapchainKHR swap; int device_failed;
} vk;
static uint64_t gpu_present_id, gpu_source_id;
static uint32_t gpu_picture;
static pthread_mutex_t gpu_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t now_ns = 1000000000;
static uint64_t clock_ns(void) { return now_ns; }
#ifdef _WIN32
static uint64_t ticks_ns(int64_t t) { return (uint64_t)t; }
#endif
static void device_ok(VkResult r, const char *what) { (void)r; (void)what; vk.device_failed = 1; }
static PcVkFrameEvent events[4096];
static unsigned event_count;
static void gpu_event(const PcVkFrameEvent *e) { events[event_count++ % 4096] = *e; }
static char log_text[1 << 16];
#define LOG(...) snprintf(log_text + strlen(log_text), sizeof log_text - strlen(log_text), __VA_ARGS__)
#include "d3d/d3d8_vk_scanout.inc"

#ifndef SCANOUT_API
int main(void) { puts("old headers"); return 0; }
#else
/* The driver. */
static struct { uint64_t id, flip; int ready, missing, foreign, given; } table[4096];
static unsigned asked;
static uint64_t mode_counter = 1, domain_counter = 1, duration = 16666667, interval = 16666667;
static VkResult mode_result, times_result, size_result, domains_result, compare_result;
static int backwards;
static uint64_t behind;                 /* the clock of the display stage */

static VkResult VKAPI_PTR fake_size(VkDevice d, VkSwapchainKHR s, uint32_t n) { (void)d; (void)s; (void)n; return size_result; }
static VkResult VKAPI_PTR fake_domains(VkDevice d, VkSwapchainKHR s, VkSwapchainTimeDomainPropertiesEXT *p, uint64_t *c)
{
    (void)d; (void)s;
    p->timeDomainCount = 1;
    p->pTimeDomains[0] = behind ? VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT : SCANOUT_CLOCK;
    p->pTimeDomainIds[0] = 7;
    *c = domain_counter;
    return domains_result;
}
static VkResult VKAPI_PTR fake_mode(VkDevice d, VkSwapchainKHR s, VkSwapchainTimingPropertiesEXT *p, uint64_t *c)
{
    (void)d; (void)s;
    p->refreshDuration = duration;
    p->refreshInterval = interval;
    *c = mode_counter;
    return mode_result;
}
static VkResult VKAPI_PTR fake_compare(VkDevice d, uint32_t n, const VkCalibratedTimestampInfoKHR *i, uint64_t *t, uint64_t *dev)
{
    (void)d; (void)n; (void)i;
    t[0] = now_ns - behind;
    t[1] = now_ns;
    *dev = 1000;
    return compare_result;
}
static VkResult VKAPI_PTR fake_times(VkDevice d, const VkPastPresentationTimingInfoEXT *info, VkPastPresentationTimingPropertiesEXT *p)
{
    (void)d; (void)info;
    if (times_result < 0) return times_result;
    const uint32_t room = p->presentationTimingCount;
    uint32_t n = 0;
    for (unsigned k = 0; k < asked && n < room; ++k) {
        const unsigned i = backwards ? asked - 1u - k : k;
        if (!table[i].ready || table[i].given) continue;
        table[i].given = 1;
        VkPastPresentationTimingEXT *t = &p->pPresentationTimings[n++];
        t->presentId = table[i].id;
        t->timeDomainId = table[i].foreign ? 8 : 7;
        t->reportComplete = VK_TRUE;
        t->presentStageCount = table[i].missing == 1 ? 0 : 1;
        t->pPresentStages[0].stage = VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT;
        t->pPresentStages[0].time = table[i].missing ? 0 : table[i].flip - behind;
    }
    p->presentationTimingCount = n;
    p->timingPropertiesCounter = mode_counter;
    p->timeDomainsCounter = domain_counter;
    return VK_SUCCESS;
}

static unsigned failures;
static const char *title;
#define CHECK(x) do { if (!(x)) { ++failures; printf("%s, line %d: %s\n", title, __LINE__, #x); } } while (0)
static uint64_t start, number;

static void begin(const char *name)
{
    title = name;
    memset(&scanout, 0, sizeof scanout);
    memset(table, 0, sizeof table);
    asked = event_count = 0;
    number = 0;
    log_text[0] = 0;
    duration = interval = 16666667;
    mode_result = times_result = size_result = domains_result = compare_result = VK_SUCCESS;
    backwards = 0;
    behind = 0;
    vk.device_failed = 0;
    scanout.device = scanout.steer = 1;
    scanout_comparable = 1;
    scanout_size = fake_size; scanout_domains = fake_domains; scanout_refresh = fake_mode;
    scanout_times = fake_times; scanout_clocks = fake_compare;
    vk.surface = (VkSurfaceKHR)(uintptr_t)16;
    vk.swap = (VkSwapchainKHR)(uintptr_t)32;
    now_ns = start = (now_ns / 16666667 + 1000) * 16666667;
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
}

/* One image: presented now, shown so many refreshes later. Every second one is
 * a picture between two of the title's. */
static int present(int later)
{
    ScanoutRequest request = {0};
    const int between = number % 2;
    if (between) gpu_present_id = 0;
    else gpu_present_id = gpu_source_id = number + 1;
    gpu_picture = between ? PC_VK_PICTURE_BETWEEN : PC_VK_PICTURE_TITLE;
    const VkPresentTimingsInfoEXT *info = scanout_request(&request);
    ++number;
    if (info) {
        const VkPresentId2KHR *ids = info->pNext;
        CHECK(info->swapchainCount == 1 && ids->sType == VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR && *ids->pPresentIds == request.id);
        CHECK(info->pTimingInfos[0].presentStageQueries == VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_OUT_BIT_EXT);
        table[asked].id = request.id;
        table[asked].flip = (now_ns / 16666667 + (uint64_t)later) * 16666667 + 9000000;
        ++asked;
    }
    now_ns += 100000;
    scanout_queued(&request, now_ns, 3000000, 1);
    return info != NULL;
}
static void next(void) { scanout_collect(); now_ns = (now_ns / 16666667 + 1) * 16666667; }
static unsigned count(unsigned kind, int certain)
{
    unsigned n = 0;
    for (unsigned i = 0; i < event_count; ++i) n += events[i].kind == kind && (certain < 0 || events[i].certain == (uint32_t)certain);
    return n;
}
static void answer_all(unsigned until) { for (unsigned i = 0; i < until; ++i) table[i].ready = 1; }

int main(void)
{
    char text[640];
    PcVkClockTarget target = {0};

    begin("regular, two images late");
    for (unsigned i = 0; i < 300; ++i) {
        present(0);
        if (i >= 2) table[i - 2].ready = 1;
        next();
    }
    CHECK(event_count == 298 && count(PC_VK_EVENT_DISPLAYED, 1) == 298 && scanout.returned == 298);
    for (unsigned i = 0; i < event_count; ++i) {
        CHECK(events[i].serial == i + 1 && events[i].time_ns == table[i].flip && events[i].queued_ns < events[i].time_ns);
        CHECK(events[i].picture == i % 2 && events[i].source_id == i / 2 * 2 + 1);
        CHECK(events[i].present_id == (i % 2 ? 0 : i + 1));
        CHECK(events[i].display_gap_ns == (i ? 16666667 : PC_VK_NS_UNKNOWN));
    }
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " screen=60.0/s results=298 certain=298 doubtful=0 replaced=0 no_time=0 lost=0 unasked=0 pending=2 "));
    CHECK(strstr(log_text, "fixed"));
    CHECK(!pc_vk_pace(0, 0, &target));
    uint64_t at = 0, refresh = 0;
    CHECK(pc_vk_next_refresh(now_ns, &at, &refresh) && at > now_ns && refresh == 16666667);
    CHECK(pc_vk_title_shown(297, &at) == 1 && at == table[296].flip);
    /* A mode can still advertise 60 Hz when its measured timings are variable. */
    scanout.lock.state = PC_SCANOUT_VARIABLE;
    CHECK(!pc_vk_next_refresh(now_ns, &at, &refresh));
    scanout.lock.state = PC_SCANOUT_WAITING;
    pc_vk_display_changed();
    CHECK(pc_vk_title_shown(297, &at) < 0 && !pc_vk_next_refresh(now_ns, &at, &refresh));

    begin("the first line is not zero");
    for (unsigned i = 0; i < 4; ++i) { present(1); answer_all(asked); next(); }
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " screen=60.0/s results=4 certain=4 "));
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " screen=unknown results=0 "));

    begin("answered within the same call");
    for (unsigned i = 0; i < 50; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(count(PC_VK_EVENT_DISPLAYED, 1) == 50 && !scanout.count);

    begin("out of order");
    backwards = 1;
    for (unsigned i = 0; i < 40; ++i) { present(1); if (i % 4 == 3) answer_all(asked); next(); }
    CHECK(event_count == 40);
    for (unsigned i = 0; i < event_count; ++i) CHECK(events[i].serial == i + 1 && events[i].certain);
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " screen=60.0/s "));

    begin("one answer comes later than those after it");
    for (unsigned i = 0; i < 20; ++i) { present(1); answer_all(asked); table[5].ready = i >= 12; next(); }
    CHECK(event_count == 20 && count(PC_VK_EVENT_DISPLAYED, 1) == 20);
    for (unsigned i = 0; i < event_count; ++i) CHECK(events[i].serial == i + 1);

    begin("no time, and no room for the image: it was replaced");
    for (unsigned i = 0; i < 20; ++i) { present(1); if (i > 9) table[i].flip -= 16666667; table[9].missing = 2; answer_all(asked); next(); }
    CHECK(count(PC_VK_EVENT_UNSEEN, -1) == 1 && !count(PC_VK_EVENT_UNTIMED, -1) && events[9].kind == PC_VK_EVENT_UNSEEN);
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " certain=19 doubtful=0 replaced=1 no_time=0 "));

    /* Title 9 is followed by its own intermediate. The missing time
     * alone proves nothing. The two certain neighbours must be one
     * refresh apart and identify exactly one displaced original. */
    for (unsigned mode = 0; mode < 4; ++mode) {
        begin("a missing original followed by an intermediate");
        for (unsigned i = 0; i < 20; ++i) {
            if (mode == 1 && i == 9) gpu_source_id = 7;
            present(2);
            if (mode != 2 && i > 8) table[i].flip -= 16666667;
            if (mode == 3 && i > 9) table[i].flip -= 16666667;
            table[8].missing = 2;
            if (mode == 3) table[9].missing = 2;
            answer_all(asked);
            next();
        }
        at = 1234;
        CHECK(events[8].kind == (mode == 2 ? PC_VK_EVENT_UNTIMED : PC_VK_EVENT_UNSEEN));
        CHECK(pc_vk_title_shown(9, &at) == (mode ? -1 : PC_VK_TITLE_REPLACED) && at == 1234);
        scanout.lock.state = PC_SCANOUT_VARIABLE;
        CHECK(pc_vk_title_shown(9, &at) == -1);
        scanout.lock.state = PC_SCANOUT_WAITING;
        pc_vk_display_changed();
        CHECK(pc_vk_title_shown(9, &at) == -1 && at == 1234);
    }

    begin("no time, but a refresh that could have been its own");
    for (unsigned i = 0; i < 20; ++i) { present(1); table[9].missing = 1; answer_all(asked); next(); }
    CHECK(!count(PC_VK_EVENT_UNSEEN, -1) && count(PC_VK_EVENT_UNTIMED, -1) == 1);
    CHECK(events[9].kind == PC_VK_EVENT_UNTIMED && events[10].display_gap_ns == PC_VK_NS_UNKNOWN);

    begin("a clock that is not the one asked for");
    for (unsigned i = 0; i < 20; ++i) { present(1); table[i].foreign = 1; table[i].ready = 1; next(); }
    scanout_collect();
    CHECK(!count(PC_VK_EVENT_DISPLAYED, -1) && count(PC_VK_EVENT_UNTIMED, -1) >= 12);

    begin("never answered");
    for (unsigned i = 0; i < 200; ++i) { present(1); if (i < 20) table[i].ready = 1; next(); }
    /* No more are asked for than the driver has room for, and nothing waits. */
    CHECK(asked - 20 == SCANOUT_WAITING && scanout.unasked == 200 - asked);
    CHECK(count(PC_VK_EVENT_DISPLAYED, 1) == 20 && scanout.lost > 40);
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " certain=20 "));
    CHECK(!pc_vk_pace(0, 0, &target));
    /* Answers that nobody expects any more give the room back. */
    answer_all(asked);
    const unsigned before = event_count;
    for (unsigned i = 0; i < 30; ++i) { present(1); table[asked - 1].ready = 1; next(); }
    CHECK(count(PC_VK_EVENT_DISPLAYED, 1) >= 20 + 24 && event_count > before);
    scanout_text(text, sizeof text);
    CHECK(strstr(text, " screen=60.0/s ") && !count(PC_VK_EVENT_UNSEEN, -1));   /* nothing is said of the time between */

    begin("numbers go round the ring");
    for (unsigned i = 0; i < 3000; ++i) { present(1); if (i >= 30) table[i - 30].ready = 1; next(); }
    CHECK(!count(PC_VK_EVENT_DISPLAYED, 1) && scanout.count <= 16 && scanout.lost > 2900);
    CHECK(!scanout.lock.grid && !scanout.lock.corrections);
    CHECK(event_count + scanout.count == 3000);

    begin("blocked head with 24 old reports");
    for (unsigned i = 0; i < 25; ++i) {
        present(1);
        if (i) table[i].ready = 1;
        now_ns += 1000000;
        scanout_collect();
    }
    now_ns += 300000000;
    answer_all(asked);
    next();
    CHECK(!scanout.lock.corrections && !scanout.count && !pc_vk_pace(0, 0, &target));

    begin("rebuild with a timed record behind a blocked head");
    present(1); next(); present(1); table[1].ready = 1; next();
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    next();
    CHECK(!scanout.lock.grid && !scanout.sure.serial && !scanout.held_count && !scanout.count);

    begin("domain change with results in flight");
    present(1); next(); present(1); answer_all(asked); ++domain_counter; next();
    CHECK(!scanout.lock.grid && !scanout.sure.serial && !scanout.lock.run);
    CHECK(count(PC_VK_EVENT_UNTIMED, -1) == 2);

    begin("measurement without steering");
    scanout.steer = 0;
    for (unsigned i = 0; i < 120; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(!pc_vk_pace(0, 0, &target) && !scanout.lock.corrections);
    scanout_text(text, sizeof text);
    CHECK(strstr(text, "waited_extra=120 clock=off"));

    begin("new window images");
    for (unsigned i = 0; i < 20; ++i) { present(1); if (i >= 5) table[i - 5].ready = 1; next(); }
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    answer_all(asked);
    for (unsigned i = 20; i < 40; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(event_count == 40 && count(PC_VK_EVENT_UNTIMED, -1) == 5 && count(PC_VK_EVENT_DISPLAYED, 1) == 35);
    for (unsigned i = 0; i < event_count; ++i) CHECK(events[i].serial == i + 1);

    begin("a new window without display times");
    for (unsigned i = 0; i < 9; ++i) { present(1); if (i < 5) table[i].ready = 1; next(); }
    scanout_begin(0);
    CHECK(!present(1));
    next();
    CHECK(event_count == 9 && !scanout.count && !scanout.held_count && !pc_vk_pace(0, 0, &target));
    scanout_text(text, sizeof text);
    CHECK(!strcmp(text, " screen=unknown"));

    begin("times that cannot be read");
    for (unsigned i = 0; i < 9; ++i) { present(1); table[i].ready = 1; next(); }
    times_result = VK_ERROR_OUT_OF_HOST_MEMORY;
    present(1);
    next();
    times_result = VK_SUCCESS;
    CHECK(!scanout.chain && !vk.device_failed && !present(1) && strstr(log_text, "off for this window"));
    CHECK(!scanout_flags());

    begin("refused at the start");
    scanout.refused = VK_NULL_HANDLE;
    size_result = VK_ERROR_OUT_OF_HOST_MEMORY;
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    CHECK(!scanout.chain && !present(1));

    begin("the refresh is only known after the first image");
    mode_result = VK_NOT_READY;
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    CHECK(scanout.lock.mode == PC_SCANOUT_UNKNOWN);
    mode_result = VK_SUCCESS;
    present(1);
    next();
    CHECK(scanout.lock.mode == PC_SCANOUT_WAITING);
    duration = interval = 17535000;             /* the driver says so, but the images do not */
    ++mode_counter;
    table[0].ready = 1;
    for (unsigned i = 1; i < 60; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(scanout.lock.offered && count(PC_VK_EVENT_DISPLAYED, 1) == 58 && !pc_vk_pace(0, 0, &target));
    pc_vk_display_changed();                    /* nor did the display change until now */
    present(1);
    next();
    CHECK(scanout.lock.mode == PC_SCANOUT_RATE);

    begin("times of the display stage");
    behind = 123456789;
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    for (unsigned i = 0; i < 20; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(count(PC_VK_EVENT_DISPLAYED, 1) == 20 && events[3].time_ns == table[3].flip);
    compare_result = VK_ERROR_UNKNOWN;          /* the comparison gets old: no more certain times */
    for (unsigned i = 20; i < 1000; ++i) { present(1); table[i].ready = 1; next(); }
    CHECK(count(PC_VK_EVENT_DISPLAYED, -1) < 760 && count(PC_VK_EVENT_UNTIMED, -1) > 200);
    scanout_comparable = 0;
    scanout_begin(VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT);
    CHECK(!scanout.chain);

    begin("images that wait for no use, and the window moves");
    for (unsigned i = 0; i < 100; ++i) {
        const int moves = pc_vk_pace(0, 0, &target);
        present(i < 3 ? 1 : 2);
        table[i].ready = 1;
        next();
        /* As far as the images of now need it, not the three before them. */
        CHECK(!moves || (target.shift_ns > 33000000 && target.shift_ns < 34000000));
    }
    CHECK(pc_vk_pace(0, 0, &target) && scanout.lock.corrections == 1 && strstr(log_text, "draining"));
    CHECK(target.generation == scanout_generation(0) && target.expires_ns > now_ns);
    pc_vk_display_visible(0);
    CHECK(target.generation != scanout_generation(0) && !pc_vk_pace(0, 0, &target));
    pc_vk_display_visible(1);
    pc_vk_display_changed();
    present(2);
    next();
    CHECK(!pc_vk_pace(0, 0, &target) && strstr(log_text, "changed"));

    printf("failures %u\n", failures);
    return failures != 0;
}
#endif
'''


def test_every_image_is_accounted_for(tmp_path):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if compiler is None:
        pytest.skip('C compiler required')
    probe = subprocess.run([compiler, '-E', '-xc', '-'], input='#include <vulkan/vulkan.h>\n', text=True,
                           capture_output=True)
    if probe.returncode:
        pytest.skip('Vulkan headers required')
    source = tmp_path / 'times.c'
    source.write_text(SOURCE, encoding='utf-8')
    binary = tmp_path / ('times.exe' if os.name == 'nt' else 'times')
    subprocess.run([compiler, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-I', SDK,
                    '-I', SDK / 'd3d', source, '-o', binary, '-lpthread'], check=True)
    result = subprocess.run([binary], capture_output=True, text=True)
    if result.stdout.strip() == 'old headers':
        pytest.skip('Vulkan headers without VK_EXT_present_timing revision 3')
    assert (result.returncode, result.stdout.split('\n')[0]) == (0, 'failures 0'), result.stdout

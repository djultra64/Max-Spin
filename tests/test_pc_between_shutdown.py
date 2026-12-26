"""CPU only. Exercise the renderer's fence and final-source decisions.
Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess


D3D = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src/d3d'
PRELUDE = r'''
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdio.h>
#include <stdatomic.h>
#include <pthread.h>
#define FRAME_SLOTS 2
#define MAXSPIN_FENCE_TIMEOUT_NS 30000000000ull
typedef struct { uint64_t serial; VkFence fence; } FrameSlot;
static struct { VkDevice dev; int device_failed; unsigned slot_count; FrameSlot slots[2]; } vk;
static struct { unsigned delayed; VkFence fence; } between;
static const FrameSlot *between_slot;
static uint64_t between_blit, pair_blit;
static pthread_mutex_t submit_lock = PTHREAD_MUTEX_INITIALIZER;
static VkFence submit_fences[FRAME_SLOTS+1];
static int submit_closed, polls, waits, errors;
static atomic_int cache_device_failed;
static VkResult status, completion;
static int device_ok(VkResult r, const char *what) {
    if (r == VK_SUCCESS) return 1;
    ++errors;
    vk.device_failed = 1;
    return 0;
}
static VkResult vkGetFenceStatus(VkDevice unused, VkFence f) { ++polls; return status; }
static VkResult vkWaitForFences(VkDevice unused, unsigned n, const VkFence *f, int all, uint64_t ns) {
    assert(n == 1 && all && ns == MAXSPIN_FENCE_TIMEOUT_NS);
    ++waits;
    return completion;
}
static int pc_vk_stopping(void) { return 1; }
static int stop_submissions(int wait) { submit_closed = 1; return 1; }
static int leaving;
static int queue_clients_gone(unsigned ms);
'''

CASES = r'''
static int queue_clients_gone(unsigned ms) {
    assert(ms == 250 && submit_closed);
    if (leaving == 1) last_picture_kept_shown();
    if (leaving == 2) atomic_store(&cache_device_failed,1);
    return leaving != 3;
}
int main(void) {
    vk.slot_count = 2;
    between_slot = &vk.slots[0];
    submit_fences[2] = between.fence = (VkFence)(uintptr_t)1;
    status = VK_NOT_READY;
    assert(!between_done(0) && polls == 1 && !waits && between_slot && !errors);
    status = VK_ERROR_DEVICE_LOST;
    assert(!between_done(1) && polls == 2 && !waits && errors == 1 && between_slot && submit_fences[2]);
    assert(!between_done(1) && polls == 2 && !waits);
    vk.device_failed = 0;
    status = VK_NOT_READY;
    completion = VK_SUCCESS;
    assert(between_done(1) && !between_slot && !submit_fences[2] && waits == 1 && between.delayed == 1);
    vk.slots[1].serial = pair_blit = 45;
    completion = VK_TIMEOUT;
    assert(!between_done(1) && vk.device_failed && waits == 2 && errors == 2);
    assert(!between_done(1) && waits == 2);
    vk.device_failed = 0;
    status = VK_ERROR_DEVICE_LOST;
    assert(!between_done(0) && vk.device_failed && errors == 3 && waits == 2);
    vk.device_failed = 0;
    assert(!between_shown_wait(&vk.slots[1]) && vk.device_failed && errors == 4 && waits == 2);
    WindowPicture first = { .from=(VkImage)(uintptr_t)1, .window={320,180} };
    WindowPicture next = { .from=(VkImage)(uintptr_t)2, .window={640,360} }, saved;
    last_picture_shown(&first);
    last_picture_kept(&first);
    assert(last_picture_release(first.from) && !window_picture.from && !kept_picture.from);
    last_picture_shown(&first);
    last_picture_kept(&next);
    leaving = 1;
    assert(last_picture_snapshot(320*180*4,&saved));
    assert(saved.from == next.from && saved.window.width == 640 && saved.window.height == 360);
    leaving = 0;
    assert(!last_picture_release(next.from) && last_picture_release(first.from));
    assert(!last_picture_snapshot(640*360*4,&saved) && saved.from == next.from);
    leaving = 3;
    assert(last_picture_snapshot(UINT64_MAX,&saved));
    leaving = 2;
    assert(last_picture_snapshot(UINT64_MAX,&saved));
    puts("fence errors and final source ok");
}
'''


def test_between_shutdown(tmp_path):
    b = (D3D / 'd3d8_vk_between.inc').read_text(encoding='utf-8')
    source = b[b.index('static int between_fence_ready('):b.index('static int between_reclaim(')]
    last = (D3D / 'd3d8_vk_last_picture.inc').read_text(encoding='utf-8')
    source += last[:last.index('static int last_picture_image(')]
    source += last[last.index('static const char *last_picture_snapshot('):last.index('const void *pc_vk_last_picture(')]
    c = tmp_path / 'shutdown.c'
    binary = tmp_path / ('shutdown.exe' if os.name == 'nt' else 'shutdown')
    c.write_text(PRELUDE + source + CASES, encoding='utf-8')
    cc = os.environ.get('CC') or shutil.which('cc') or shutil.which('clang')
    if not cc or subprocess.run([cc, '-E', '-xc', '-'], input='#include <vulkan/vulkan.h>\n',
                                text=True, capture_output=True).returncode:
        import pytest
        pytest.skip('C compiler and Vulkan headers required')
    subprocess.run([cc, '-std=gnu11', '-O1', c, '-lpthread', '-o', binary], check=True)
    subprocess.run([binary], check=True, timeout=5)

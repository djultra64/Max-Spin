"""Exercise the host presentation callbacks at shutdown. Metadata only.
Own work: djultra64."""
import os
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[1]
PRELUDE = r'''
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include <stdatomic.h>
#include "d3d/pc_vulkan.h"
#define PC_FRAME_NS_UNKNOWN UINT64_MAX
/* HOST_TYPES */
static atomic_int dump_requested, frames;
static int repeating, canvas_kept = 1, calls, names, counted, captured, fail_at_lock;
static uint64_t title_present;
static PcVkResult outcome;
static int locked(void) {
    if (pthread_mutex_trylock(&present_lock)) return 1;
    pthread_mutex_unlock(&present_lock);
    return 0;
}
static int acquire(pthread_mutex_t *lock) {
    int r = pthread_mutex_trylock(lock);
    if (fail_at_lock) atomic_store(&frame_closing,FRAME_CLOSING);
    return r;
}
static void count_image(const HostImage *i, uint64_t at, PcVkResult r) {
    assert(locked() && i->frame == (uint64_t)frames && r == outcome);
    ++counted;
}
static void capture(void) {
    assert(!locked());
    ++captured;
}
static void drain_frame_events(void) { assert(locked()); }
static uint32_t guest_swap_count(void) { assert(locked()); return 7; }
static void nv2a_pb_dump_present_history(uint64_t a,uint64_t b) {}
#define topspin_take_display_curve(x) 0
#define pc_vk_set_display_curve(x) ((void)0)
#define nv2a_pb_request_dump_next() ((void)0)
#define pc_frame_take_present() 5
#define pc_vk_identify_present(x) ((void)0)
#define pc_vk_present(c) (++calls, outcome)
#define follow_display() ((void)0)
#define pc_display_hold() ((void)0)
#define SDL_GetTicksNS() 9
#define nv2a_pb_frame_timing(t) 2
#define pc_vk_frame_timing(a,b) 0
#define pc_frame_post_return(a,b,c,d,e) ((void)0)
#define pc_vk_stopping() 1
#define guest_present_interval() 2
#define topspin_frame_capture_after_present(c,t,f) capture()
#define topspin_black_frame_watch_after_present(c,t,f) 0
#define pc_vk_identify_between(id) (++names)
#define pc_vk_present_between(c) PC_VK_QUEUED
#define pthread_mutex_trylock acquire
'''

CASES = r'''
int main(void) {
    outcome = PC_VK_QUEUED; present();
    assert(!locked() && counted == 1 && frames == 1 && captured == 1);
    outcome = PC_VK_KEPT; present();
    assert(!locked() && kept_image.frame == 2 && kept_image.swaps == 7 && counted == 1);
    outcome = PC_VK_FAILED; present();
    assert(!locked() && calls == 3 && frames == 2 && captured == 2);
    assert(present_between(1) == 1 && names == 1);
    fail_at_lock = 1;
    assert(!present_between(1) && !locked() && names == 1);
    present();
    assert(!present_between(0) && !locked() && calls == 3 && names == 1);
    puts("host receipts and shutdown ok");
}
'''


def test_present_owner(tmp_path):
    code = (ROOT / 'native-linux/src/main.c').read_text(encoding='utf-8')
    lock = code[code.index('static pthread_mutex_t present_lock'):code.index('static uint32_t worker_number(')]
    image = code[code.rindex('typedef struct {', 0, code.index('} HostImage;')):code.index('static void count_image(')]
    start = code.index('static void present(void) {')
    callbacks = code[start:code.index('\n}', code.index('static int present_between(int now) {', start)) + 2]
    c = tmp_path / 'owner.c'
    binary = tmp_path / ('owner.exe' if os.name == 'nt' else 'owner')
    c.write_text(PRELUDE.replace('/* HOST_TYPES */', lock + image) + callbacks + CASES, encoding='utf-8')
    cc = os.environ.get('CC') or shutil.which('cc') or 'clang'
    subprocess.run([cc, '-std=gnu11', '-O1', '-I', ROOT / 'vendor/xboxrecomp/src',
                    c, '-lpthread', '-o', binary], check=True)
    subprocess.run([binary], check=True, timeout=5)

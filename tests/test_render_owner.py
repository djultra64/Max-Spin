"""Force a delayed render tick and both owner shutdown timeouts. djultra64."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def unit(source):
    # Allow time to advance between a clock sample and its publication.
    # The injected preemption calls the actual dedicated clock writer.
    clock = source.split("static DWORD WINAPI tick_thread(", 1)[1]
    clock = clock.split("while (!InterlockedCompareExchange", 1)[1].split("{", 1)[1]
    clock = clock.split("Sleep(1);", 1)[0]
    config = source.split("static void xbox_Nv2aAckStart(void)", 1)[1]
    config = config.split("tick_thread_start();", 1)[1].split("dsp_ack_init();", 1)[0]
    ack = source[source.index("/* Advance KeTickCount"):source.index("/* All original parser, releases")]
    shutdown = source[source.index("void xbox_MemoryLayoutShutdown(void)"):]
    shutdown = shutdown.split("if (g_nv2a_memory)", 1)[0] + "}\n"
    return r"""
#include <stdint.h>
#include <stdio.h>
#define XBOX_KERNEL_DATA_BASE 0
#define KDATA_TICK_COUNT 0
#define WAIT_OBJECT_0 0
#define MEM_RELEASE 0
#define InterlockedExchange(p,x) (*(p) = (x))
#define guest_memory_arena_revoke() ((void)0)
#define nv2a_executor_jobs_stop() ((void)0)
#define pc_commands_stop() ((void)0)
#define CloseHandle(h) ((void)0)

static uint32_t tick;
static const uintptr_t g_memory_offset = (uintptr_t)&tick;
static int s_ack_ticks = 1, errors, g_nv2a_ack_stop, g_tick_stop;
static void *g_tick_thread, *g_nv2a_ack_thread, *g_kernel_memory, *delayed;
static int tick_done, ack_done, samples;

static void check(int ok, const char *msg) {
    if (!ok) { fprintf(stderr, "FAIL %s\n", msg); ++errors; }
}
static int WaitForSingleObject(void *h, int ms) {
    if (delayed == h || ms != 1000) return 258;
    if (h == g_tick_thread) tick_done = 1;
    if (h == g_nv2a_ack_thread) ack_done = 1;
    return WAIT_OBJECT_0;
}
static void VirtualFree(void *p, int bytes, int mode) {
    check(tick_done && ack_done, "unmap before both writers returned");
}
#define xbox_GuestUptimeMs() 102u
static void advance_clock(void) {
""" + clock + r"""
}
#undef xbox_GuestUptimeMs
static uint32_t xbox_GuestUptimeMs(void) {
    ++samples;
    if (g_tick_thread) advance_clock();
    return 100u;
}
static void prepare(void) {
""" + config + r"""
}
static void advance_render_owner(void) {
""" + ack + r"""
}
""" + shutdown + r"""
int main(void) {
    int handles[3];
    g_tick_thread = handles;
    prepare();
    advance_clock();
    advance_render_owner();
    check(tick == 102 && samples == 0, "delayed graphics writer replaced 102 ms with 100 ms");
    samples = 0; tick = 0;
    g_tick_thread = NULL;
    prepare();
    advance_render_owner();
    check(tick == 100 && samples == 1, "missing timer fallback");
    for (int i = 0; i < 3; ++i) {
        g_tick_thread = handles; g_nv2a_ack_thread = handles+1;
        g_kernel_memory = handles+2;
        tick_done = ack_done = 0;
        delayed = i < 2 ? handles+i : NULL;
        xbox_MemoryLayoutShutdown();
        check((g_kernel_memory != NULL) == (i < 2), "owner timeout must retain mappings");
        if (i < 2) {
            delayed = NULL;
            xbox_MemoryLayoutShutdown();
            check(!g_kernel_memory, "retry after owner exit");
        }
    }
    return errors != 0;
}
"""


class RenderOwnerTest(unittest.TestCase):
    def test_tick_and_shutdown(self):
        cc = next((shutil.which(c) for c in ("cc", "clang", "gcc") if shutil.which(c)), None)
        if not cc:
            self.skipTest("needs a C compiler")
        sdk = Path(os.environ.get("TOPSPIN_SDK_ROOT", ROOT/"vendor/xboxrecomp"))
        source = (sdk/"src/kernel/xbox_memory_layout.c").read_text(encoding="utf-8")
        with tempfile.TemporaryDirectory(prefix="tick-") as tmp:
            path = Path(tmp)/"owner.c"
            path.write_text(unit(source), encoding="utf-8")
            exe = path.with_suffix(".exe" if os.name == "nt" else ".out")
            subprocess.run([cc, "-std=gnu11", "-O2", str(path), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()

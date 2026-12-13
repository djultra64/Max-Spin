"""Run Stop's render-state call (0x52E62) from generated C, without the game.

Compiles every generated Stop translation unit with a small host harness, loads
the XBE sections into synthetic guest memory and calls the recompiled
sub_00052E10 once per table index (0x88..0xA5). No window, device, audio or
game process is involved. Own work: djultra64.

    python tests/check_stop_render_state_call.py --work <new directory> \\
        --generated native-linux/src/recomp/stop --xbe "assets/TopSpin(Stop).xbe"
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
WINDOWS_HOST = sys.platform == "win32"

HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RECOMP_GENERATED_CODE /* same register and MMX types as the guest TUs */
#include "recomp_funcs.h"

/* State the generated code expects from its host. */
ptrdiff_t g_xbox_mem_offset;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
RECOMP_TLS uint32_t g_ebp, g_seh_ebp, g_fs_base, g_itail_site;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top, g_fp_cmp, g_df;
RECOMP_TLS uint16_t g_fp_control_word = 0x027F, g_fp_cc;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4, g_xmm5, g_xmm6, g_xmm7;
RECOMP_TLS RecompMmx g_mm0, g_mm1, g_mm2, g_mm3, g_mm4, g_mm5, g_mm6, g_mm7;
volatile uint32_t g_icall_trace[ICALL_TRACE_SIZE], g_icall_trace_idx;
volatile uint64_t g_icall_count;
static unsigned unresolved;

/* Services this call path must not need: reaching one stops the check. */
static void unexpected(const char *what) {
    printf("[HOST] unexpected %s\n", what);
    exit(3);
}
void recomp_unimpl(const char *text, uint32_t va) { (void)va; unexpected(text); }
void recomp_debug_service(uint32_t s, uint32_t a) { (void)s; (void)a; unexpected("debug service"); }
jmp_buf *recomp_setjmp_slot(uint32_t va) { (void)va; unexpected("setjmp"); return NULL; }
int recomp_guest_longjmp(uint32_t va, uint32_t v) { (void)va; (void)v; unexpected("longjmp"); return 0; }
void recomp_cache_writeback(void) { unexpected("wbinvd"); }
uint8_t xbox_IoRead8(uint16_t p) { (void)p; unexpected("port read"); return 0; }
void xbox_IoWrite8(uint16_t p, uint8_t v) { (void)p; (void)v; unexpected("port write"); }
void xbox_IoWrite32(uint16_t p, uint32_t v) { (void)p; (void)v; unexpected("port write"); }
uint64_t xbox_ReadTimeStampCounter(void) { unexpected("rdtsc"); return 0; }

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_kernel(uint32_t va) { (void)va; return NULL; }
/* Same two lines native-linux/src/main.c prints for this failure. */
void recomp_icall_fail_log(uint32_t va) {
    printf("[ICALL] unresolved guest target %08x esp=%08x\n", va, g_esp);
    printf("[ICALL] guest return=%08x ecx=%08x edx=%08x\n",
           *(const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp), g_ecx, g_edx);
    unresolved++;
}
void recomp_icall_not_code_log(uint32_t va) {
    printf("[ICALL] target %08x is not code\n", va);
    unresolved++;
}

#define G32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
enum { GUEST = 64 << 20, DEVICE = 0x400000, PUSH = 0x500000, SIMPLE = 0x600000,
       STACK = 0xF00000 };

static void load_xbe(const char *path, unsigned char *memory) {
    static unsigned char image[4 << 20];
    FILE *f = fopen(path, "rb");
    size_t length = f ? fread(image, 1, sizeof image, f) : 0;
    uint32_t base, count, headers, i;
    if (length < 0x1000 || memcmp(image, "XBEH", 4)) { puts("cannot read XBE"); exit(2); }
    fclose(f);
    memcpy(&base, image + 0x104, 4);
    memcpy(&count, image + 0x11C, 4);
    memcpy(&headers, image + 0x120, 4);
    g_xbox_code_lo = 0xFFFFFFFFu;
    for (i = 0; i < count; i++) {
        uint32_t h[5]; /* flags, va, vsize, raw, rsize */
        memcpy(h, image + headers - base + 56 * i, sizeof h);
        if (h[1] + h[2] > DEVICE || h[3] + h[4] > length) { puts("unexpected section"); exit(2); }
        memcpy(memory + h[1], image + h[3], h[4]);
        if (h[0] & 4) {
            if (h[1] < g_xbox_code_lo) g_xbox_code_lo = h[1];
            if (h[1] + h[2] > g_xbox_code_hi) g_xbox_code_hi = h[1] + h[2];
        }
    }
}

static void reset_device(void) {
    memset((void *)((uintptr_t)g_xbox_mem_offset + PUSH), 0, 0x1000);
    G32(0x601C8) = DEVICE;            /* push-buffer control block */
    G32(DEVICE) = PUSH;               /* put */
    G32(DEVICE + 4) = PUSH + 0x10000; /* limit: no kickoff */
    G32(DEVICE + 8) = 0x8000;
    G32(0x601D0) = SIMPLE;            /* put/limit pair used by 0x52DE0 */
    G32(0x601D4) = SIMPLE + 0x10000;
}

/* SetRenderState(index, value), entered as an original caller enters 0x52E10. */
static int call_state(uint32_t index, uint32_t value) {
    unsigned before = unresolved;
    g_esp = STACK;
    g_esp -= 4; G32(g_esp) = value;
    g_esp -= 4; G32(g_esp) = index;
    g_esp -= 4; G32(g_esp) = 0xDEADBEEFu;
    g_esi = 0x51515151u; g_edi = 0xD1D1D1D1u; g_ebx = 0xB0B0B0B0u;
    sub_00052E10();
    return unresolved == before && g_esp == STACK && g_esi == 0x51515151u
        && g_edi == 0xD1D1D1D1u && g_ebx == 0xB0B0B0B0u;
}

int main(int argc, char **argv) {
    unsigned char *memory = calloc(GUEST, 1);
    int failures = 0;
    uint32_t index;
    if (argc != 2 || !memory) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    g_xbox_mem_offset = (ptrdiff_t)memory;
    load_xbe(argv[1], memory);

    for (index = 0x88; index <= 0xA5; index++) {
        reset_device();
        printf("index 0x%02X -> 0x%08X ", index, G32(index * 4 + 0x5DEC8));
        if (call_state(index, 0)) puts("ok");
        else { puts("FAIL"); failures++; }
    }

    /* 0x89 -> 0x53600, the call reported in issue #3. */
    reset_device();
    G32(0x5FD28) = 1;
    if (call_state(0x89, 0x1234) && G32(0x5FD28) == 0x201u
        && G32(PUSH) == 0x40328u && G32(PUSH + 4) == 0x1234u
        && G32(DEVICE) == PUSH + 8 && G32(0x60154) == 0x1234u) {
        puts("effects of 0x53600 ok");
    } else { puts("FAIL effects of 0x53600"); failures++; }

    /* 0x9E -> 0x54460, the other entry with the same shape. */
    reset_device();
    G32(0x60194) = 0x12; G32(0x60190) = 1;
    if (call_state(0x9E, 0x34) && G32(0x601A8) == 0x34u
        && G32(PUSH) == 0x41D7Cu && G32(PUSH + 4) == 0x00120035u
        && G32(DEVICE) == PUSH + 8) {
        puts("effects of 0x54460 ok");
    } else { puts("FAIL effects of 0x54460"); failures++; }

    printf("failures=%d unresolved=%u\n", failures, unresolved);
    return failures != 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--generated", type=Path, required=True,
                        help="native-linux/src/recomp/stop written by the pipeline")
    parser.add_argument("--xbe", type=Path, required=True, help="admitted TopSpin(Stop).xbe")
    parser.add_argument("--work", type=Path, required=True, help="new directory for the build")
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    args = parser.parse_args()
    generated, xbe = args.generated.resolve(), args.xbe.resolve()
    admitted = json.loads((ROOT / "native-linux/config/original-images.json").read_text())
    if hashlib.sha256(xbe.read_bytes()).hexdigest() != admitted["TopSpin(Stop).xbe"]:
        parser.error(f"{xbe.name} is not the admitted Stop image")
    work = args.work.resolve()
    work.mkdir()
    harness = work / "harness.c"
    harness.write_text(HARNESS, encoding="ascii")
    flags = ["-std=gnu11", "-O0", "-w", f"-I{generated}"]

    def compile_one(source):
        target = work / (source.stem + ".o")
        result = subprocess.run([args.cc, *flags, "-c", str(source), "-o", str(target)],
                                capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError(f"{source.name}: {result.stderr[-4000:]}")
        return target

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        objects = list(pool.map(compile_one, [*sorted(generated.glob("*.c")), harness]))
    executable = work / ("stop-render-state" + (".exe" if WINDOWS_HOST else ""))
    link = subprocess.run([args.cc, *map(str, objects), "-lm", "-o", str(executable)],
                          capture_output=True, text=True)
    if link.returncode:
        raise RuntimeError("link failed:\n" + link.stderr[-6000:])
    run = subprocess.run([str(executable), str(xbe)], timeout=60)
    verdict = "PASS" if run.returncode == 0 else f"FAIL (exit {run.returncode})"
    print(f"{verdict}: Stop render-state call from generated C", flush=True)
    return run.returncode


if __name__ == "__main__":
    sys.exit(main())

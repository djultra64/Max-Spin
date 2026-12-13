#!/usr/bin/env python3
"""Check that a rejected career load leaves the Menu loading ball disabled.

The original career loader (Menu 0x8AD40) enables the loading ball and draws
it while it works. When the saved career fails validation it returns early
without disabling it, so every later file read presents a ball frame.

This compiles only the translated functions that arm, tick, draw and present
the ball, plus the port's Menu loading-ball hooks and the wraps CMake gives the
Menu target, with synthetic guest memory. Every other callee is a host double
with the stack cleanup of the original. No game, window, device, save file or
worker is involved. Own work: djultra64.

    python tests/check_menu_loading_indicator.py --work <new directory> \
        --generated native-linux/src/recomp/menu --xbe "assets/TopSpin(Menu).xbe"
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
WINDOWS_HOST = sys.platform == "win32"
HOOKS = ROOT / "native-linux/src/menu_loading_ball_hooks.c"
# Menu wraps that belong to HOOKS.
HOOK_WRAPS = ("sub_0008AD40", "sub_000CB820")

# Translated functions that run for real.
ORIGINAL = (
    0x0008AD40,  # career loader: enables, ticks and (on success) disables
    0x0001D830, 0x0001D820,  # ball enable flag, ball period
    0x0001DBC0, 0x0001DAC0, 0x0001D9F0,  # listener, tick, draw
    0x0009AAA0, 0x0009ACD0, 0x000C78A0,  # begin frame, end frame, present
    0x00099BC0,  # generic file read: the only sender of progress (code 0)
    # Leaf field accessors the loader and its caller use.
    0x00065960, 0x0006A090, 0x0006A0B0, 0x00072C00, 0x00072C20, 0x00072C40,
    0x00072C60, 0x00074A30, 0x000766F0, 0x00077360, 0x00079730, 0x00079750,
    0x0007CD30, 0x00082ED0, 0x00082EF0, 0x00082F10, 0x0008A6E0, 0x0008A700,
    0x0008AC00, 0x0008AC20, 0x0008AC40, 0x0008AC60, 0x0008AC80, 0x0008ACA0,
    0x0008ACC0, 0x0008ACE0, 0x0008AD00, 0x0008BF80, 0x0008BFA0,
    0x0008F0C0,
)
FUNCTION = re.compile(
    r'^(?:__attribute__\(\(section\("guest_code"\)\)\) )?'
    r'void sub_([0-9A-F]{8})(?:_gen)?\(void\)\n\{\n.*?^\}\n', re.M | re.S)

HARNESS = r"""
#define RECOMP_GENERATED_CODE
#include "recomp_funcs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

#define G8(a)  (*(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define G32(a) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define GS(a)  ((const char *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(a)))
#define ARG(n) G32(g_esp + 4u * (n))

enum {
    GUEST = 64 << 20, BALL = 0x2B8A68, LISTENER = 0x2B9EC8,
    SCREEN = 0x400000, SLOT = 0x480000, PLAYER = 0x490000, NODE = 0x4A0000,
    TRANSFORM = 0x4A0400, SETS = 0x4A0800, MATCHES = 0x4A0804,
    RENDER_VTABLE = 0x4B0000,
    DEVICE = 0x4C0000, FILE_OBJECT = 0x4D0000, BUFFER = 0x500000,
    TEXT = 0x600000, FS = 0x700000, STACK = 0x3F00000,
    RENDER_VA = 0x11000, PERIOD = 0x8000, LATER_READS = 8
};

typedef struct {
    const char *name;
    int index_loads, career_exists, data_loads, male, validate;
    char genre;
} Scenario;

static const Scenario scenarios[] = {
    { "valid",                 1, 1, 1, 1, 1, 'M' },
    { "valid_female",          1, 1, 1, 0, 1, 'W' },
    { "index_unreadable",      0, 1, 1, 1, 1, 'M' },
    { "career_missing",        1, 0, 1, 1, 1, 'M' },
    { "career_gender_differs", 1, 1, 1, 1, 1, 'W' },
    { "career_data_invalid",   1, 1, 0, 1, 1, 'M' },
    { "not_validated",         1, 0, 1, 1, 0, 'M' },
};

static const Scenario *current;
static unsigned presents, draws;

static void die(const char *what, uint32_t va) {
    fprintf(stderr, "harness: %s %08X\n", what, va);
    exit(3);
}
void recomp_unimpl(const char *text, uint32_t va) { die(text, va); }
void recomp_debug_service(uint32_t s, uint32_t a) { (void)a; die("debug service", s); }
jmp_buf *recomp_setjmp_slot(uint32_t va) { die("setjmp", va); return NULL; }
int recomp_guest_longjmp(uint32_t va, uint32_t v) { (void)v; die("longjmp", va); return 0; }
void recomp_cache_writeback(void) { die("wbinvd", 0); }
uint8_t xbox_IoRead8(uint16_t p) { die("port read", p); return 0; }
void xbox_IoWrite8(uint16_t p, uint8_t v) { (void)v; die("port write", p); }
void xbox_IoWrite32(uint16_t p, uint32_t v) { (void)v; die("port write", p); }
uint64_t xbox_ReadTimeStampCounter(void) { die("rdtsc", 0); return 0; }
void recomp_icall_fail_log(uint32_t va) { die("unresolved indirect call", va); }
void recomp_icall_not_code_log(uint32_t va) { die("indirect call outside code", va); }

static void render_node(void) { draws++; g_esp += 4; }
recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_kernel(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t va) {
    if (va == 0x0001DBC0u) return sub_0001DBC0;
    if (va == RENDER_VA) return render_node;
    return NULL;
}

static uint32_t text(unsigned slot, const char *value) {
    uint32_t address = TEXT + slot * 64u;
    strcpy((char *)((uintptr_t)g_xbox_mem_offset + address), value);
    return address;
}

static uint32_t number(const char *attribute) {
    if (!strcmp(attribute, "ismale")) return (uint32_t)current->male;
    if (!strcmp(attribute, "iscareer") || !strcmp(attribute, "ishuman")) return 1;
    return 0;
}

/* Document, save-name, device and file boundaries of the translated code. */
void double_call(uint32_t va) {
    switch (va) {
    case 0x000E2C50: case 0x000E2C10: case 0x0001CF80: case 0x0001CD90:
    case 0x000AC040: g_eax = g_ecx; break;       /* document object lifetime */
    case 0x000E2BD0: g_eax = ARG(1) == 0x1E97F8u ? current->index_loads : 1; break;
    case 0x000E2A40: g_eax = ARG(1); G32(g_eax) = 0; break;          /* root */
    case 0x0001D0A0: G32(ARG(1)) = ARG(2); g_eax = ARG(1); break;    /* child */
    case 0x0001D250: G32(g_ecx) = G32(ARG(1)); break;               /* assign */
    case 0x0001D2C0: G32(ARG(1)) = G32(g_ecx); g_eax = ARG(1); break;
    case 0x0001D0E0: g_eax = 1; break;                           /* list begin */
    case 0x0001D100: g_eax = 2; break;            /* list end: one entry each */
    case 0x0001D120: g_eax = ARG(1) + 1; break;                  /* list next */
    case 0x0001D000: g_eax = 1; break;                    /* node name match */
    case 0x0001D1D0:                                             /* attribute */
        G32(ARG(1)) = ARG(2); G32(ARG(1) + 4) = 0; G32(ARG(1) + 8) = 0;
        g_eax = ARG(1); break;
    case 0x0001CCB0: case 0x0001CCD0: g_eax = number(GS(G32(g_ecx))); break;
    case 0x0001CD20: {
        const char *attribute = GS(G32(g_ecx));
        const char genre[2] = { current->genre, 0 };
        g_eax = !strcmp(attribute, "Genre") ? text(0, genre) : text(1, "PLAYER");
        break;
    }
    case 0x0001D310: G32(ARG(1)) = ARG(2); g_eax = ARG(1); break; /* index entry */
    case 0x0001CFB0: g_eax = 1; break;
    case 0x000F5390: g_eax = current->career_exists; break;
    case 0x000F7280: g_eax = current->data_loads; break;
    case 0x00084DA0: g_eax = 1; break;                           /* one player */
    case 0x0005CEF0: g_eax = SLOT; break;
    case 0x00077320: g_eax = SETS; break;              /* sets per match */
    case 0x0008BF60: g_eax = MATCHES; break;           /* match count */
    case 0x000FD479: g_eax = 1; break;                         /* names differ */
    case 0x0009E830: case 0x000676A0: case 0x000719E0: case 0x00082EA0:
    case 0x0008BF30: case 0x0008CD50: case 0x0008CF90: g_eax = 0; break;
    case 0x000CB820: break;
    case 0x0001F170: g_eax = NODE; break;                    /* "Progress" node */
    case 0x00043F10: case 0x000C9740: case 0x0009B4A0: case 0x0010D330: break;
    case 0x00162530: presents++; break;                   /* D3D present */
    case 0x00105975: g_eax = ARG(3); break;          /* file read: full count */
    default: die("unexpected call to", va);
    }
}

static void load_xbe(const unsigned char *image, size_t length) {
    uint32_t base, count, headers, i;
    memcpy(&base, image + 0x104, 4);
    memcpy(&count, image + 0x11C, 4);
    memcpy(&headers, image + 0x120, 4);
    g_xbox_code_lo = 0xFFFFFFFFu;
    g_xbox_code_hi = 0;
    for (i = 0; i < count; i++) {
        uint32_t h[5]; /* flags, va, vsize, raw, rsize */
        memcpy(h, image + headers - base + 56 * i, sizeof h);
        if (h[1] + h[2] > SCREEN || h[3] + h[4] > length) die("unexpected section", h[1]);
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + h[1]), image + h[3], h[4]);
        if (h[0] & 4) {
            if (h[1] < g_xbox_code_lo) g_xbox_code_lo = h[1];
            if (h[1] + h[2] > g_xbox_code_hi) g_xbox_code_hi = h[1] + h[2];
        }
    }
}

/* Ball state after start-up and the main-menu load: built, then disabled. */
static void reset_guest(const unsigned char *image, size_t length) {
    memset((void *)(uintptr_t)g_xbox_mem_offset, 0, GUEST);
    load_xbe(image, length);
    G32(BALL) = 0x1E575Cu;              /* ball vtable; slot 1 is 0x1DBC0 */
    G32(BALL + 4) = DEVICE;
    G32(BALL + 8) = RENDER_VTABLE;
    G32(RENDER_VTABLE + 0xC) = RENDER_VA;
    G32(NODE + 0x1B8) = TRANSFORM;
    G32(BALL + 0x220) = PERIOD;
    G32(BALL + 0x230) = 20;
    G32(LISTENER) = BALL;
    G32(SETS) = 1;
    G32(MATCHES) = 1;
}

/* Register names are macros here, so locals avoid them. */
static void call(recomp_func_t function, uint32_t object, unsigned argc, const uint32_t *argv) {
    uint32_t stack = g_esp, source = g_esi, target = g_edi, base = g_ebx;
    while (argc--) { g_esp -= 4; G32(g_esp) = argv[argc]; }
    g_esp -= 4; G32(g_esp) = 0x0BADC0DEu;
    g_ecx = object;
    function();
    if (g_esp != stack || g_esi != source || g_edi != target || g_ebx != base)
        die("ABI changed", object);
}

static uint8_t screen_flag(recomp_func_t getter) {
    call(getter, SCREEN, 0, NULL);
    return G8(g_eax);
}

static void run(const Scenario *scenario, const char *label) {
    uint32_t validate = (uint32_t)scenario->validate;
    unsigned loaded, al, during, later, i, complete = 0;
    current = scenario;
    G32(SLOT) = PLAYER;
    presents = draws = 0;
    call(sub_0008AD40, SCREEN, 1, &validate);
    al = g_eax & 0xFFu;
    during = presents;
    loaded = G8(BALL + 0x234);
    presents = 0;
    /* What any later Menu file read does while the player keeps navigating. */
    for (i = 0; i < LATER_READS; i++) {
        uint32_t args[2] = { BUFFER, PERIOD };
        G32(FILE_OBJECT + 0x10) = 1;
        call(sub_00099BC0, FILE_OBJECT, 2, args);
        complete += g_eax == PERIOD;
    }
    later = presents;
    if (draws != during + later) die("ball draw without a present", draws);
    printf("run %s al=%u invalid=%u unavailable=%u armed=%u during=%u later=%u reads=%u\n",
           label, al, screen_flag(sub_00072C40), screen_flag(sub_00072C60),
           loaded, during, later, complete);
}

int main(int argc, char **argv) {
    static unsigned char image[4 << 20];
    unsigned char *memory = calloc(GUEST, 1);
    FILE *file = argc == 2 ? fopen(argv[1], "rb") : NULL;
    size_t length = file ? fread(image, 1, sizeof image, file) : 0;
    unsigned i;
    if (!memory || length < 0x1000 || memcmp(image, "XBEH", 4)) die("cannot read XBE", 0);
    fclose(file);
    setvbuf(stdout, NULL, _IONBF, 0);
    g_xbox_mem_offset = (ptrdiff_t)memory;
    g_fs_base = FS;
    g_esp = STACK;
    g_esi = 0x51515151u; g_edi = 0xD1D1D1D1u; g_ebx = 0xB0B0B0B0u;
    for (i = 0; i < sizeof scenarios / sizeof scenarios[0]; i++) {
        reset_guest(image, length);
        run(&scenarios[i], scenarios[i].name);
    }
    /* A rejected load followed by a good one: the indicator must still work. */
    reset_guest(image, length);
    run(&scenarios[3], "sequence_rejected");
    run(&scenarios[0], "sequence_valid");
    return 0;
}
"""

# name: (loader result, invalid flag, unavailable flag, ball left armed)
# The two flags choose the warning: invalid -> save_custom_invalid,
# unavailable -> save_custom_invalid2.
EXPECTED = {
    "valid": (1, 0, 0, 0),
    "valid_female": (1, 0, 0, 0),
    "index_unreadable": (0, 1, 0, 0),
    "career_missing": (0, 1, 0, 0),
    "career_gender_differs": (0, 1, 0, 0),
    "career_data_invalid": (0, 0, 1, 0),
    "not_validated": (1, 0, 0, 0),
    "sequence_rejected": (0, 1, 0, 0),
    "sequence_valid": (1, 0, 0, 0),
}


def translated(generated):
    """Return {address: C body} for every function of the generated image."""
    bodies = {}
    for path in sorted(generated.glob("recomp_[0-9]*.c")):
        for match in FUNCTION.finditer(path.read_text(encoding="utf-8")):
            bodies[int(match[1], 16)] = match[0]
    return bodies


def cleanup(bodies, address, seen=()):
    """Bytes the translated callee removes from the guest stack."""
    body = bodies.get(address, "")
    sizes = {int(n) for n in re.findall(r"esp \+= (\d+); return;", body)}
    for target in re.findall(r"sub_([0-9A-F]{8})\(\); return; /\* tail", body):
        target = int(target, 16)
        if target not in seen:
            sizes |= cleanup(bodies, target, (*seen, address))
    return sizes


def menu_wraps():
    cmake = (ROOT / "native-linux/CMakeLists.txt").read_text(encoding="utf-8")
    menu = cmake.split('elseif(image STREQUAL "menu")', 1)[1].split("elseif(", 1)[0]
    return [name for name in HOOK_WRAPS if f"-Wl,--wrap={name}" in menu]


def write_sources(generated, work):
    bodies = translated(generated)
    missing = [f"0x{a:08X}" for a in ORIGINAL if a not in bodies]
    if missing:
        raise SystemExit("generated Menu image lacks " + ", ".join(missing))
    # The port's hook defines sub_0001D9F0 and calls the original as _gen.
    bodies[0x0001D9F0] = bodies[0x0001D9F0].replace(
        "void sub_0001D9F0(void)", "void sub_0001D9F0_gen(void)")
    prologue = '#define RECOMP_GENERATED_CODE\n#include "recomp_funcs.h"\n#include <math.h>\n'
    real = "".join(bodies[a] for a in ORIGINAL)
    (work / "original.c").write_text(prologue + real, encoding="utf-8")

    referenced = {int(a, 16) for a in re.findall(r"\bsub_([0-9A-F]{8})\b", real)}
    referenced.add(0x000CB820)  # the hook's other wrapped original
    doubles = [prologue, "void double_call(uint32_t va);\n"]
    for address in sorted(referenced - set(ORIGINAL)):
        sizes = cleanup(bodies, address)
        # A double without one known size stops the check if it is ever reached.
        body = (f"double_call(0x{address:08X}u); g_esp += {sizes.pop()};" if len(sizes) == 1
                else f'recomp_unimpl("no stack size for", 0x{address:08X}u);')
        doubles.append(f"void sub_{address:08X}(void) {{ {body} }}\n")
    (work / "doubles.c").write_text("".join(doubles), encoding="utf-8")
    (work / "harness.c").write_text(HARNESS, encoding="ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--generated", type=Path, required=True,
                        help="native-linux/src/recomp/menu written by the pipeline")
    parser.add_argument("--xbe", type=Path, required=True, help="admitted TopSpin(Menu).xbe")
    parser.add_argument("--work", type=Path, required=True, help="new directory for the build")
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    args = parser.parse_args()
    generated, xbe = args.generated.resolve(), args.xbe.resolve()
    admitted = json.loads((ROOT / "native-linux/config/original-images.json").read_text())
    if hashlib.sha256(xbe.read_bytes()).hexdigest() != admitted["TopSpin(Menu).xbe"]:
        parser.error(f"{xbe.name} is not the admitted Menu image")
    work = args.work.resolve()
    work.mkdir()
    write_sources(generated, work)
    wraps = menu_wraps()
    executable = work / ("menu-loading-indicator" + (".exe" if WINDOWS_HOST else ""))
    command = [args.cc, "-std=gnu11", "-O0", "-w", "-fno-strict-aliasing", "-fwrapv",
               f"-I{generated}", str(work / "original.c"), str(work / "doubles.c"),
               str(work / "harness.c"), str(HOOKS),
               *(f"-Wl,--wrap={name}" for name in wraps), "-o", str(executable)]
    if not WINDOWS_HOST:
        command.append("-lm")
    build = subprocess.run(command, capture_output=True, text=True, timeout=300)
    if build.returncode:
        raise SystemExit("build failed:\n" + build.stderr[-6000:])
    run = subprocess.run([str(executable), str(xbe)], capture_output=True, text=True, timeout=60)
    print(f"menu wraps linked: {' '.join(wraps)}")
    print(run.stdout, end="")
    if run.returncode:
        print(run.stderr, end="", file=sys.stderr)
        print(f"FAIL: harness exit {run.returncode}")
        return 1
    failures = []
    seen = set()
    for line in run.stdout.splitlines():
        _, name, *fields = line.split()
        value = {key: int(number) for key, number in (field.split("=") for field in fields)}
        seen.add(name)
        result, invalid, unavailable, armed = EXPECTED[name]
        want = {"al": result, "invalid": invalid, "unavailable": unavailable, "armed": armed,
                "later": 0, "reads": 8}
        wrong = [f"{key}={value[key]} (expected {want[key]})" for key in want
                 if value[key] != want[key]]
        if not value["during"]:
            wrong.append("no ball frame while the career was loading")
        if wrong:
            failures.append(f"{name}: " + ", ".join(wrong))
    failures += [f"{name}: scenario did not run" for name in EXPECTED.keys() - seen]
    for failure in failures:
        print("FAIL " + failure)
    print(f"{'FAIL' if failures else 'PASS'}: Menu loading ball, {len(EXPECTED)} scenarios, "
          f"{len(failures)} failing")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

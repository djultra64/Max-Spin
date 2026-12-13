#!/usr/bin/env python3
"""Check the opt-in Menu scene/focus trace (TOPSPIN_SCENE_TRACE=1).

The trace exists for one report: a popup stays on screen while the menu behind
it still takes input. It logs, only when it changes, the focused scene and the
visible scenes drawn above it.

This compiles the translated draw-tree and show/hide functions of the generated
Menu image, the port's trace hook and the wrap CMake gives the Menu target, with
synthetic guest memory. The per-frame scene update itself is a host double. No
game, window, device, save file or worker is involved. Own work: djultra64.

    python tests/check_menu_scene_trace.py --work <new directory> \
        --generated native-linux/src/recomp/menu
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
WINDOWS_HOST = sys.platform == "win32"
HOOK = ROOT / "native-linux/src/menu_scene_stack_trace.c"
UPDATE = 0x0002CF60  # per-frame scene update: wrapped, doubled here
MAX_LINES = 2000

# Translated functions that run for real.
ORIGINAL = (
    0x0002B7C0, 0x0002B7E0,  # bring a scene to the front / send it to the back
    0x000284D0, 0x000284F0, 0x00028440, 0x00028480, 0x000282E0, 0x000282F0,
    0x00024F40,              # show / hide (flag bit 15)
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

enum {
    GUEST = 64 << 20, MANAGER_PTR = 0x2B969C, UI_PTR = 0x32EBD0,
    MANAGER = 0x400000, ROOT_NODE = 0x408000, UI = 0x410000, VTABLE = 0x420000,
    SCENE = 0x500000, FOCUS = 0x600000, CONTROL = 0x700000, TEXT = 0x800000,
    STACK = 0x3F00000, SHOWN_VA = 0x11000, HIDDEN_VA = 0x11100, BALL = 0x2B8A68
};
enum { NEWMAIN, SAVE_POPUP, DIALOG, OUTSIDE, SCENES };
static const char *scene_names[SCENES] = { "newmain", "ct_load_and_save", "DialogOk", "DialogYesNo" };
static const char *control_names[SCENES] = { "TournamentList", "OptionList", "OkButton", "NoButton" };

extern unsigned original_updates;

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

static void on_show_or_hide(void) { g_esp += 4; }
recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_kernel(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t va) {
    return va == SHOWN_VA || va == HIDDEN_VA ? on_show_or_hide : NULL;
}

static uint32_t scene(int i) { return SCENE + (uint32_t)i * 0x1000u; }
static uint32_t control(int i) { return CONTROL + (uint32_t)i * 0x1000u; }

/* The port reads the length 12 bytes before the characters. */
static uint32_t rstring(unsigned slot, const char *value) {
    uint32_t address = TEXT + slot * 0x100u + 0x10u;
    G32(address - 12) = (uint32_t)strlen(value);
    strcpy((char *)((uintptr_t)g_xbox_mem_offset + address), value);
    return address;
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

static void to_front(int i) { uint32_t s = scene(i); call(sub_0002B7C0, MANAGER, 1, &s); }
static void to_back(int i) { uint32_t s = scene(i); call(sub_0002B7E0, MANAGER, 1, &s); }
static void visible(int i, uint32_t flag) { call(sub_00024F40, scene(i), 1, &flag); }
static void focus(int i) { G32(MANAGER + 0x1244) = scene(i); }
static void modal(uint8_t value) { G8(UI + 0x4D8) = value; }

/* One frame: the original update must run once, registers must be what it left,
 * and the trace must not write guest memory. */
static void frame(const char *step) {
    static unsigned char *before;
    unsigned updates = original_updates;
    if (step) {
        fprintf(stderr, "STEP %s\n", step);
        if (!before && !(before = malloc(GUEST))) die("out of memory", 0);
    }
    g_eax = 0x11111111u; g_edx = 0x33333333u; g_ebp = 0xBEBEBEBEu;
    if (step) {
        /* Push the fake return address before the snapshot: it is a write too. */
        g_esp -= 4; G32(g_esp) = 0x0BADC0DEu; g_ecx = MANAGER;
        memcpy(before, (void *)(uintptr_t)g_xbox_mem_offset, GUEST);
        sub_0002CF60();
        if (memcmp(before, (void *)(uintptr_t)g_xbox_mem_offset, GUEST))
            die("guest memory written", 0);
    } else {
        call(sub_0002CF60, MANAGER, 0, NULL);
    }
    if (original_updates != updates + 1) die("original update not run once", 0);
    if (g_eax != 0x600D600Du || g_ecx != MANAGER || g_edx != 0x33333333u ||
        g_ebp != 0xBEBEBEBEu || g_esi != 0x51515151u || g_edi != 0xD1D1D1D1u ||
        g_ebx != 0xB0B0B0B0u || g_esp != STACK)
        die("registers changed", g_esp);
}

static void build(void) {
    int i;
    G32(VTABLE + 0x4C) = SHOWN_VA;
    G32(VTABLE + 0x50) = HIDDEN_VA;
    G32(MANAGER + 0x1240) = ROOT_NODE;
    for (i = 0; i < SCENES; i++) {
        G32(scene(i)) = VTABLE;
        G32(scene(i) + 0x18C) = rstring((unsigned)i, scene_names[i]);
        G32(scene(i) + 0x174) = FOCUS + (uint32_t)i * 0x100u;
        G32(FOCUS + (uint32_t)i * 0x100u) = control(i);
        G32(control(i) + 8) = rstring(16u + (unsigned)i, control_names[i]);
        G32(control(i) + 0xC) = scene(i);
        G8(scene(i) + 0x19C) = 1;
    }
    /* Draw order, bottom to top. DialogYesNo is never attached. */
    to_front(SAVE_POPUP);
    to_front(NEWMAIN);
    to_front(DIALOG);
}

static void enabled_run(void) {
    unsigned i;
    build();
    frame("no_ui");
    G32(MANAGER_PTR) = MANAGER;
    G32(UI_PTR) = UI;
    visible(NEWMAIN, 1);
    focus(NEWMAIN);
    const uint32_t pads = 0x1800000;
    G32(0x32E688) = pads;
    for (i = 0; i < 4; ++i) {
        G8(pads + 0x6D4 + i * 0xCC + 0xC8) = 1;
        G8(UI + 0x474 + i) = 1;
    }
    frame("menu");
    G8(pads + 0x6D4 + 0xC8) = 10;
    frame("unchanged");
    G8(pads + 0x6D4 + 0xC8) = 2;
    visible(DIALOG, 1);
    frame("popup_over_focused_menu");
    focus(DIALOG);
    modal(1);
    frame("popup_focused");
    visible(DIALOG, 0);
    to_back(DIALOG);
    focus(NEWMAIN);
    modal(0);
    frame("popup_closed");
    /* The loading ball is not a scene: its enable byte says it was left on. */
    G8(BALL + 0x234) = 1;
    frame("ball_armed");
    G8(BALL + 0x234) = 0;
    visible(SAVE_POPUP, 1);
    frame("popup_under_menu");
    to_front(SAVE_POPUP);
    frame("popup_raised");
    G8(scene(SAVE_POPUP) + 0x19C) = 0;
    frame("popup_disabled");
    focus(OUTSIDE);
    frame("focus_outside_draw_list");
    /* Damaged objects: bad name, foreign control, sibling cycle. */
    focus(NEWMAIN);
    G32(scene(NEWMAIN) + 0x18C) = 5;
    G32(control(NEWMAIN) + 0xC) = 0;
    G32(scene(SAVE_POPUP) + 0x14) = scene(NEWMAIN);
    frame("damaged_objects");
    G32(MANAGER + 0x1244) = 0xFFFFFFF0u;
    frame("wild_focus");
    fprintf(stderr, "STEP line_limit\n");
    for (i = 0; i < 2500; i++) {
        modal((uint8_t)(i & 1));
        frame(NULL);
    }
}

int main(int argc, char **argv) {
    unsigned char *memory = calloc(GUEST, 1);
    if (!memory) die("out of memory", 0);
    g_esi = 0x51515151u; g_edi = 0xD1D1D1D1u; g_ebx = 0xB0B0B0B0u;
    if (argc == 2 && !strcmp(argv[1], "off")) {
        unsigned i;
        /* Any guest read faults: a disabled trace must not look at memory. */
        g_xbox_mem_offset = 1;
        for (i = 0; i < 3; i++) {
            g_eax = 0; g_esp = STACK;
            sub_0002CF60();
            if (g_eax != 0x600D600Du || g_esp != STACK + 4) die("registers changed", g_esp);
        }
        fprintf(stderr, "OFF updates=%u\n", original_updates);
        return 0;
    }
    g_xbox_mem_offset = (ptrdiff_t)memory;
    g_esp = STACK;
    enabled_run();
    return 0;
}
"""

# step: (active, focus, modal, ball, above, scenes); None means no line.
EXPECTED = {
    "no_ui": None,
    "menu": ("newmain", "TournamentList", "0", "0", "-", "newmain:*ve"),
    "unchanged": None,
    "popup_over_focused_menu": ("newmain", "TournamentList", "0", "0", "DialogOk[OkButton]",
                                "newmain:*ve,DialogOk:ve"),
    "popup_focused": ("DialogOk", "OkButton", "1", "0", "-", "newmain:ve,DialogOk:*ve"),
    "popup_closed": ("newmain", "TournamentList", "0", "0", "-", "newmain:*ve"),
    "ball_armed": ("newmain", "TournamentList", "0", "1", "-", "newmain:*ve"),
    "popup_under_menu": ("newmain", "TournamentList", "0", "0", "-",
                         "ct_load_and_save:ve,newmain:*ve"),
    "popup_raised": ("newmain", "TournamentList", "0", "0", "ct_load_and_save[OptionList]",
                     "newmain:*ve,ct_load_and_save:ve"),
    "popup_disabled": ("newmain", "TournamentList", "0", "0", "ct_load_and_save[OptionList]",
                       "newmain:*ve,ct_load_and_save:vd"),
    "focus_outside_draw_list": ("DialogYesNo", "NoButton", "0", "0", "?",
                                "newmain:ve,ct_load_and_save:vd"),
    "damaged_objects": ("?", "-", "0", "0", "ct_load_and_save[OptionList]",
                        "?:*ve,ct_load_and_save:vd"),
    "wild_focus": ("?", "-", "0", "0", "?", "?:ve,ct_load_and_save:vd"),
}
LINE = re.compile(r"^\[SCENE-TRACE\] update=(\d+) active=(\S+) focus=(\S+) "
                  r"modal=(\S+) ball=(\S+) above=(\S+) scenes=(\S+)$")


def translated(generated):
    """Return {address: C body} for every function of the generated image."""
    bodies = {}
    for path in sorted(generated.glob("recomp_[0-9]*.c")):
        for match in FUNCTION.finditer(path.read_text(encoding="utf-8")):
            bodies[int(match[1], 16)] = match[0]
    return bodies


def write_sources(generated, work):
    bodies = translated(generated)
    missing = [f"0x{a:08X}" for a in (*ORIGINAL, UPDATE) if a not in bodies]
    if missing:
        raise SystemExit("generated Menu image lacks " + ", ".join(missing))
    prologue = '#define RECOMP_GENERATED_CODE\n#include "recomp_funcs.h"\n#include <math.h>\n'
    real = "".join(bodies[a] for a in ORIGINAL)
    (work / "original.c").write_text(prologue + real, encoding="utf-8")

    referenced = {int(a, 16) for a in re.findall(r"\bsub_([0-9A-F]{8})\b", real)}
    cleanup = {int(n) for n in re.findall(r"esp \+= (\d+); return;", bodies[UPDATE])}
    if len(cleanup) != 1:
        raise SystemExit(f"unexpected stack cleanup of the scene update: {cleanup}")
    doubles = [prologue, "unsigned original_updates;\n",
               f"void sub_{UPDATE:08X}(void) {{ original_updates++; g_eax = 0x600D600Du; "
               f"g_esp += {cleanup.pop()}; }}\n"]
    for address in sorted(referenced - set(ORIGINAL)):
        doubles.append(f"void sub_{address:08X}(void) "
                       f'{{ recomp_unimpl("unexpected call", 0x{address:08X}u); }}\n')
    (work / "doubles.c").write_text("".join(doubles), encoding="utf-8")
    (work / "harness.c").write_text(HARNESS, encoding="ascii")


def menu_wraps():
    """Wraps of the Menu target that belong to the hook; empty if CMake lacks them."""
    cmake = (ROOT / "native-linux/CMakeLists.txt").read_text(encoding="utf-8")
    menu = cmake.split('elseif(image STREQUAL "menu")', 1)[1].split("elseif(", 1)[0]
    if "src/menu_scene_stack_trace.c" not in menu:
        return []
    return [name for name in (f"sub_{UPDATE:08X}",) if f"-Wl,--wrap={name}" in menu]


def run_case(executable, argument, setting):
    environment = {k: v for k, v in os.environ.items() if k.upper() != "TOPSPIN_SCENE_TRACE"}
    environment["TOPSPIN_INPUT_STATUS"] = "1"
    if setting is not None:
        environment["TOPSPIN_SCENE_TRACE"] = setting
    return subprocess.run([str(executable), *argument], capture_output=True, text=True,
                          env=environment, timeout=120)


def check_enabled(result):
    failures, steps, step = [], {}, None
    masks = re.findall(r"^\[INPUT-STATUS\] menu enabled players mask=(\S+)$", result.stderr, re.M)
    if masks != ["0x0", "0x1"]:
        failures.append(f"unexpected menu player masks: {masks}")
    for text in result.stderr.splitlines():
        if text.startswith("STEP "):
            step = text[5:]
            steps[step] = []
        elif text.startswith("[SCENE-TRACE]"):
            steps.setdefault(step, []).append(text)
    if result.returncode:
        failures.append(f"harness exit {result.returncode}: {result.stderr[-600:]}")
    for name, want in EXPECTED.items():
        lines = steps.get(name)
        if lines is None:
            failures.append(f"{name}: step did not run")
        elif want is None:
            if lines:
                failures.append(f"{name}: expected no line, got {lines[0]}")
        elif len(lines) != 1 or not LINE.match(lines[0]):
            failures.append(f"{name}: expected one trace line, got {lines}")
        elif LINE.match(lines[0]).groups()[1:] != want:
            failures.append(f"{name}: {LINE.match(lines[0]).groups()[1:]} != {want}")
    total = sum(1 for lines in steps.values() for text in lines if LINE.match(text))
    notices = [text for lines in steps.values() for text in lines if "line limit" in text]
    if total != MAX_LINES or len(notices) != 1:
        failures.append(f"line_limit: {total} lines (want {MAX_LINES}), {len(notices)} notices")
    return failures, steps


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--generated", type=Path, required=True,
                        help="native-linux/src/recomp/menu written by the pipeline")
    parser.add_argument("--work", type=Path, required=True, help="new directory for the build")
    parser.add_argument("--cc", default="clang" if WINDOWS_HOST else "cc")
    args = parser.parse_args()
    generated = args.generated.resolve()
    work = args.work.resolve()
    work.mkdir()
    write_sources(generated, work)
    wraps = menu_wraps()

    # The hook on its own, with warnings on.
    strict = subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-c",
                             str(HOOK), "-o", str(work / "hook.o")],
                            capture_output=True, text=True, timeout=120)
    if strict.returncode:
        print(strict.stderr[-4000:])
        print("FAIL: trace hook does not compile cleanly")
        return 1
    executable = work / ("menu-scene-trace" + (".exe" if WINDOWS_HOST else ""))
    command = [args.cc, "-std=gnu11", "-O0", "-w", "-fno-strict-aliasing", "-fwrapv",
               f"-I{generated}", str(work / "original.c"), str(work / "doubles.c"),
               str(work / "harness.c"), str(work / "hook.o"),
               *(f"-Wl,--wrap={name}" for name in wraps), "-o", str(executable)]
    if not WINDOWS_HOST:
        command.append("-lm")
    build = subprocess.run(command, capture_output=True, text=True, timeout=300)
    if build.returncode:
        print(build.stderr[-6000:])
        print("FAIL: harness does not build")
        return 1
    print(f"menu wraps linked: {' '.join(wraps) or '(none)'}")

    failures, steps = check_enabled(run_case(executable, [], "1"))
    for name in EXPECTED:
        for text in steps.get(name, []):
            print(f"  {name}: {text}")
    for setting in (None, "0", ""):
        result = run_case(executable, ["off"], setting)
        if result.returncode or "OFF updates=3" not in result.stderr or "[SCENE-TRACE]" in result.stderr or "[INPUT-STATUS]" in result.stderr:
            failures.append(f"off ({setting!r}): exit {result.returncode}: {result.stderr[-300:]}")
    for failure in failures:
        print("FAIL " + failure)
    print(f"{'FAIL' if failures else 'PASS'}: Menu scene trace, {len(EXPECTED)} steps, "
          f"line limit, 3 disabled settings, {len(failures)} failing")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

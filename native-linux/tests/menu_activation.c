/* SDL and keyboard to pressed/released actions in the USA Menu dispatcher.
 * Only the isolated input routines run, on synthetic RAM. djultra64. */
#include <SDL3/SDL.h>
#include "controls.h"
#include "menu_input_actions.h"
#include "recomp_funcs.h"
#include "input/input_host.h"
#include "port_host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- guest CPU state the translated code expects ------------------------ */
ptrdiff_t g_xbox_mem_offset;
int g_force_return;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top;
RECOMP_TLS uint32_t g_fs_base, g_seh_ebp, g_ebp;
RECOMP_TLS int g_df;
RECOMP_TLS uint16_t g_fp_control_word;
RECOMP_TLS int g_fp_cmp;
RECOMP_TLS uint16_t g_fp_cc;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4, g_xmm5, g_xmm6, g_xmm7;
RECOMP_TLS uint32_t g_itail_site;
volatile uint32_t g_icall_trace[ICALL_TRACE_SIZE], g_icall_trace_idx;
volatile uint64_t g_icall_count, g_icall_guard_hits, g_icall_guard_misses;

#define RAM_BYTES 0x04000000u
#define PADS      0x0032E730u
#define PAD_SIZE  0xDCu
#define SLOTS_VA  0x0032E6D8u
#define GUI_VA    0x01000000u
#define MANAGER   0x01100000u
#define SCREEN    0x01200000u
#define VTABLES   0x01300000u
#define OBJECTS   0x01400000u
#define APP_PADS  0x01500000u
#define HEAP_VA   0x02000000u
#define STACK_TOP 0x00F00000u

static void fail_test(const char *file, int line)
{
    fprintf(stderr, "%s:%d activation fixture failed, sp=%08x\n", file, line, g_esp);
    exit(3);
}
#define FAIL_TEST() fail_test(__FILE__, __LINE__)
#include "activation_inputs.inc"

static uint32_t heap_next = HEAP_VA;
static unsigned tick = 1000;
ptrdiff_t xbox_GetMemoryOffset(void) { return g_xbox_mem_offset; }
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment)
{
    uint32_t at = (heap_next + alignment - 1) & ~(alignment - 1);
    heap_next = at + size;
    return at;
}

/* ---- externals of the translated subset ---------------------------------- */
static struct { int frame, event, player; } events[64];
static int event_count, frame_no;

void sub_00112D89(void) { g_eax = tick; g_esp += 4; }
void sub_000AFA30(void) { g_esp += 4; }
void sub_000B21E0(void) { g_esp += 8; }
void sub_000145A2(void) { g_esp += 8; }
void sub_000B0C00(void)
{
    const uint32_t arg = MEM32(g_esp + 4);
    if (event_count < 64) {
        events[event_count].frame = frame_no;
        events[event_count].event = (int)MEM32(arg);
        events[event_count].player = MEM8(arg + 4);
        ++event_count;
    }
    g_esp += 8;
}
/* Every pad call has to use the real PC adapter. */
void TOPSPIN_INPUT_SYMBOL(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_INITIALIZE(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_DEVICES(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_CHANGES(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_OPEN(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_CLOSE(void) { FAIL_TEST(); }
void TOPSPIN_PORTS_ORIGINAL_CAPS(void) { FAIL_TEST(); }

/* ---- indirect calls used by the subset ----------------------------------- */
static void vt_noop(void) { g_esp += 8; }              /* merged reader(state) */
static void vt_rumble(void) { g_esp += 4; }            /* manager+0x384 */
static void vt_listener(void) { g_esp += 12; }         /* (event, player) */
#define VA_NOOP     0x00F10000u
#define VA_RUMBLE   0x00F10010u
#define VA_LISTENER 0x00F10020u
recomp_func_t recomp_lookup_manual(uint32_t va)
{
    switch (va) {
    case 0x0009BAD0u: return sub_0009BAD0;
    case VA_NOOP: return vt_noop;
    case VA_RUMBLE: return vt_rumble;
    case VA_LISTENER: return vt_listener;
    default: return NULL;
    }
}
recomp_func_t recomp_lookup(uint32_t va) { (void)va; return NULL; }
recomp_func_t recomp_lookup_kernel(uint32_t va) { (void)va; return NULL; }
void recomp_icall_fail_log(uint32_t va) { fprintf(stderr, "unresolved %08X\n", va); exit(3); }
void recomp_icall_not_code_log(uint32_t va) { fprintf(stderr, "not code %08X\n", va); exit(3); }

/* ---- helpers -------------------------------------------------------------- */
static void call(void (*fn)(void), uint32_t ecx_value)
{
    g_ecx = ecx_value;
    PUSH32(g_esp, 0u);
    fn();
}
static void call_cdecl1(void (*fn)(void), uint32_t arg)
{
    PUSH32(g_esp, arg);
    PUSH32(g_esp, 0u);
    fn();
    g_esp += 4;
}

static void build_manager(void)
{
    MEM32(VTABLES + 0x00 + 4) = 0x0009BAD0u;    /* physical reader update */
    MEM32(VTABLES + 0x20 + 4) = VA_NOOP;        /* merged reader update */
    MEM32(VTABLES + 0x40 + 0x10) = VA_RUMBLE;
    MEM32(VTABLES + 0x60 + 4) = VA_LISTENER;
    MEM32(0x0032E688u) = MANAGER;
    for (int i = 0; i < 4; ++i) {
        const uint32_t adapter = MANAGER + 0x334 + i * 0x14;
        const uint32_t reader = MANAGER + 0x394 + i * 0x3C;
        const uint32_t rumble = OBJECTS + i * 0x10;
        call(sub_000990A0, MANAGER + 4 + i * 0xCC);      /* real state ctor */
        call(sub_000990A0, MANAGER + 0x6D4 + i * 0xCC);
        MEM32(adapter + 8) = PADS + i * PAD_SIZE;        /* as app Initialize */
        MEM32(reader) = VTABLES;
        MEM32(reader + 0x14) = 2;                        /* no demo playback */
        MEM32(MANAGER + 4 + i * 0xCC + 0x34) = reader;
        MEM32(MANAGER + 0x6D4 + i * 0xCC + 0x34) = reader;
        MEM32(MANAGER + 0x384 + i * 4) = rumble;
        MEM32(rumble) = VTABLES + 0x40;
    }
    call(sub_000990A0, MANAGER + 0x488);
    call(sub_000990A0, MANAGER + 0x5AC);
    MEM32(MANAGER + 0x554) = VTABLES + 0x20;
    MEM32(MANAGER + 0x678) = VTABLES + 0x20;
    MEM32(OBJECTS + 0x100) = VTABLES + 0x60;
    MEM32(MANAGER + 0x484) = OBJECTS + 0x100;
}

static void build_screen(void)
{
    MEM32(0x002B969Cu) = GUI_VA;
    MEM32(SCREEN + 0xE8) = 0x96;          /* constructor defaults */
    MEM32(SCREEN + 0xEC) = 0x4E20;
    MEM32(SCREEN + 0xF0) = 0x4E20;
    MEM8(SCREEN + 0xFB) = 1;
    MEM32(SCREEN + 0x4C4) = 0;            /* act on release */
    MEM8(SCREEN + 0x4D6) = 1;             /* digital edges */
    call(sub_000AFD70, SCREEN);           /* enable all four players */
}

static const char *event_name(int e)
{
    return e == 5 ? "AButton" : e == 11 ? "Start" : "other";
}

int main(int argc, char **argv)
{
    const char *scenario = argc == 2 ? argv[1] : "pad";
    int keyboard = !strcmp(scenario, "keyboard") || !strcmp(scenario, "merged");
    if (argc > 2 || (!keyboard && strcmp(scenario, "pad") && strcmp(scenario, "second")))
        return 2;
    controllers = !strcmp(scenario, "keyboard") ? 0 : !strcmp(scenario, "second") ? 2 : 1;
    const int player = controllers > 1;
    uint8_t *ram = calloc(1, RAM_BYTES);
    if (!ram) return 2;
    g_xbox_mem_offset = (ptrdiff_t)ram;
    g_esp = STACK_TOP;
    setup_devices();
    build_manager();
    build_screen();
    call_cdecl1(sub_0009E1D0, APP_PADS);

    const uint32_t pad = PADS + player * PAD_SIZE;
    const uint32_t state = MANAGER + 0x6D4 + player * 0xCC;
    int inserted = 0, confirm = 0, start = 0;
    for (frame_no = 1; frame_no <= 80; ++frame_no) {
        tick += 16;
        if (frame_no == 20 || frame_no == 30) send_action(player, keyboard, 0, frame_no == 20);
        if (frame_no == 50 || frame_no == 60) send_action(player, keyboard, 1, frame_no == 50);
        call_cdecl1(sub_0009E4E0, 0);
        if (MEM32(pad + 0xD4)) {
            if (inserted) FAIL_TEST();
            inserted = frame_no;
        }
        if (MEM32(pad + 0x4C) && !confirm) confirm = frame_no;
        if ((MEM16(pad + 0x48) & 0x10) && !start) start = frame_no;
        call(sub_0009B830, MANAGER);
        call(sub_000B2AF0, SCREEN);
        if (g_esp != STACK_TOP) {
            fprintf(stderr, "stack mismatch on frame %d\n", frame_no);
            FAIL_TEST();
        }
    }
    int ok = inserted == 1 && confirm == 20 && start == 50 &&
             MEM32(state + 0xC8) == 2 && event_count == 2 &&
             events[0].frame == 30 && events[0].event == 5 && events[0].player == player &&
             events[1].frame == 60 && events[1].event == 11 && events[1].player == player;
    printf("%s %s P%d inserted=%d confirm=%d start=%d menu=0x%X events=%d\n",
           ok ? "PASS" : "FAIL", scenario, player + 1, inserted, confirm, start,
           MEM32(state + 0xC8), event_count);
    for (int i = 0; i < event_count; ++i)
        printf("  frame %d %s P%d\n", events[i].frame,
               event_name(events[i].event), events[i].player + 1);
    stop_devices();
    free(ram);
    return ok ? 0 : 1;
}

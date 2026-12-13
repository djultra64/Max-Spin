/* Synthetic guest state for the original Menu Career wrappers. djultra64. */
#include "career_trace.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

enum {
    STACK = 0x10000,
    MANAGER_SLOT = 0x2b969c,
    MENU_SLOT = 0x32ebd0,
    MENU = 0x20000,
    MANAGER = 0x30000,
    SCENE_REF = 0x40000,
    SCENE_MAIN = 0x50000,
    SCENE_DIALOG = 0x60000,
    DIALOG = 0x70000,
};

static uint8_t memory[0x3bd000];
_Thread_local uint32_t g_eax, g_ecx, g_esp;
ptrdiff_t g_xbox_mem_offset;
static unsigned calls;
static uint32_t validation_result;
static uint32_t has_space = 1;

extern void sub_0005A470(void);
extern void sub_0005A650(void);
extern void sub_0005A6F0(void);
extern void sub_000F7280(void);
extern void sub_000B2830(void);
extern void sub_000B7670(void);
extern void sub_000B8FC0(void);
extern void sub_000AAEC0(void);
extern void sub_000AC150(void);
extern void sub_000AC300(void);

uint64_t SDL_GetTicksNS(void)
{
    static uint64_t ns;
    return ++ns;
}

static void store_word(uint32_t address, uint32_t value)
{
    memcpy(memory + address, &value, sizeof value);
}

static uint32_t load_word(uint32_t address)
{
    uint32_t value;
    memcpy(&value, memory + address, sizeof value);
    return value;
}

static void original_return(uint32_t eax)
{
    ++calls;
    g_eax = eax;
    g_esp += 4;
}

static void set_scene(uint32_t scene, uint8_t modal)
{
    store_word(SCENE_REF, scene);
    memory[MENU + 0x4d8] = modal;
}

static void call_guest(void (*entry)(void), uint32_t caller, uint32_t arg0)
{
    g_esp = STACK;
    store_word(STACK, caller);
    store_word(STACK + 4, arg0);
    entry();
    assert(g_esp == STACK + 4);
    assert(load_word(STACK) == caller);
    assert(load_word(STACK + 4) == arg0);
}

void sub_0005A470_gen(void) { original_return(0x11223344); }
void sub_0005A650_gen(void) { original_return(0x22334455); }
void sub_000F5240_gen(void) { original_return(0); }
void sub_000F6400_gen(void) { original_return(0); }
void sub_000F7280_gen(void) { original_return(validation_result); }

void sub_0005A6F0_gen(void)
{
    const uint32_t caller = load_word(STACK);
    call_guest(sub_000B2830, 0x5a73b, 0x898000);
    if (g_eax != 0) {
        call_guest(sub_000F7280, 0x5a78b, 0);
        if (g_eax == 0)
            call_guest(sub_000B7670, 0x5a98d, 0);
    }
    store_word(STACK + 4, 0);
    store_word(STACK, caller);
    g_esp = STACK;
    original_return(0x33445566);
}

void sub_000B2830_gen(void)
{
    if (!has_space) {
        const uint32_t caller = load_word(STACK);
        const uint32_t arg = load_word(STACK + 4);
        call_guest(sub_000B7670, 0xb2a32, 0);
        store_word(STACK, caller);
        store_word(STACK + 4, arg);
        g_esp = STACK;
    }
    original_return(has_space);
}

void sub_000B7670_gen(void)
{
    set_scene(SCENE_DIALOG, 1);
    original_return(0x44556677);
}

void sub_000B8FC0_gen(void)
{
    set_scene(SCENE_DIALOG, 1);
    original_return(0x55667788);
}

void sub_000AAEC0_gen(void)
{
    set_scene(SCENE_MAIN, 0);
    original_return(0x66778899);
}

void sub_000AC150_gen(void)
{
    if (g_ecx == DIALOG && memory[DIALOG + 0x238] == 0) {
        set_scene(SCENE_MAIN, 0);
        g_ecx = 0xffffffffu; /* The outgoing ECX need not refer to the dialog. */
    }
    original_return(0x778899aa);
}

void sub_000AC300_gen(void)
{
    if (g_ecx == DIALOG && memory[DIALOG + 0x238] == 1)
        set_scene(SCENE_MAIN, 0);
    original_return(0x8899aabb);
}

int main(int argc, char **argv)
{
    (void)argv;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    assert(topspin_career_trace_init());
    topspin_career_trace_menu_init(argc == 2 ? "bad" : "abc", 3);
    store_word(MENU_SLOT, MENU);
    store_word(MANAGER_SLOT, MANAGER);
    store_word(MANAGER + 0x1244, SCENE_REF);
    set_scene(SCENE_MAIN, 0);

    call_guest(sub_0005A470, 0x10100, 0);
    assert(g_eax == 0x11223344);
    call_guest(sub_0005A650, 0x10104, 0);
    assert(g_eax == 0x22334455);
    call_guest(sub_0005A6F0, 0x10108, 0);
    assert(g_eax == 0x33445566);
    call_guest(sub_000AAEC0, 0xabe17, 0);
    assert(g_eax == 0x66778899);
    call_guest(sub_000B7670, 0x11111, 0); /* Unrelated modal, original still runs. */
    assert(g_eax == 0x44556677);
    set_scene(SCENE_MAIN, 0);
    validation_result = 1;
    call_guest(sub_0005A6F0, 0x10108, 0);
    assert(g_eax == 0x33445566);
    set_scene(SCENE_MAIN, 0);
    call_guest(sub_000B8FC0, 0x5a5f6, 0);
    assert(g_eax == 0x55667788);
    g_ecx = DIALOG;
    call_guest(sub_000AC300, 0x10200, 0);
    assert(g_eax == 0x8899aabb);
    call_guest(sub_000AC150, 0x10204, 0);
    assert(g_eax == 0x778899aa);
    set_scene(SCENE_DIALOG, 1);
    g_ecx = DIALOG;
    memory[DIALOG + 0x238] = 1;
    call_guest(sub_000AC300, 0x10208, 0);
    assert(g_eax == 0x8899aabb);
    has_space = 0;
    call_guest(sub_0005A6F0, 0x10108, 0);
    assert(g_eax == 0x33445566);
    store_word(MENU_SLOT, 0xffffffffu);
    store_word(MANAGER + 0x1244, 0xffffffffu);
    g_ecx = 0xffffffffu;
    call_guest(sub_000AC150, 0x1020c, 0);
    assert(g_eax == 0x778899aa);
    assert(calls == 19);
    topspin_career_trace_poll();
    return 0;
}

/* SDL3 integration with a virtual pad and keyboard. Own work: djultra64. */
#include "controller_actions.h"
#include "input/input_host.h"
#include "menu_input_actions.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* HELD_MS: a button down as soon as the pad starts being read counts as already
 * held, so presses come a moment after the start and after the focus returns. */
enum { STACK = 0x10000, PLAYER_ONE = 0x32e6d8, HELD_MS = 200 };
static uint8_t memory[PLAYER_ONE + 22];
ptrdiff_t g_xbox_mem_offset;
_Thread_local uint32_t g_esp, g_eax;
void __wrap_sub_001DD18C(void);

#ifdef TOPSPIN_PAD_OPEN_TEST
/* The virtual controller has appeared, but its input endpoint will only
 * accept opens later. No second hotplug event accompanies that change. */
static SDL_AtomicInt unavailable;
static SDL_JoystickID receiver;
SDL_JoystickID *SDLCALL __real_SDL_GetGamepads(int *count);
SDL_JoystickID *SDLCALL __wrap_SDL_GetGamepads(int *count)
{
    if (!receiver) return __real_SDL_GetGamepads(count);
    SDL_JoystickID *ids = SDL_calloc(2, sizeof(*ids));
    if (ids) ids[0] = receiver;
    if (count) *count = ids != NULL;
    return ids;
}
SDL_Gamepad *SDLCALL __real_SDL_OpenGamepad(SDL_JoystickID id);
SDL_Gamepad *SDLCALL __wrap_SDL_OpenGamepad(SDL_JoystickID id)
{
    if (!SDL_IsJoystickVirtual(id)) abort();
    if (SDL_GetAtomicInt(&unavailable)) {
        SDL_SetError("test controller not ready");
        return NULL;
    }
    return __real_SDL_OpenGamepad(id);
}
#endif

void sub_001DD18C(void)
{
    /* No emulated controller reports are delivered in this test. */
    memset(memory + PLAYER_ONE, 0, 22);
    g_esp += 12;
}

static int expect_report(uint16_t buttons, uint8_t confirm, uint8_t cancel, const char *stage)
{
    const uint32_t call[] = { 0x9e524, 1, PLAYER_ONE };
    uint64_t deadline = SDL_GetTicks() + 2000;
    do {
        g_esp = STACK;
        memcpy(memory + STACK, call, sizeof call);
        __wrap_sub_001DD18C();
        uint16_t digital;
        memcpy(&digital, memory + PLAYER_ONE + 4, sizeof digital);
        if (digital == buttons && memory[PLAYER_ONE + 6] == confirm && memory[PLAYER_ONE + 7] == cancel)
            return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    fprintf(stderr, "%s: expected %04x,%u,%u got %02x%02x,%u,%u\n", stage, buttons, confirm, cancel,
            memory[PLAYER_ONE + 5], memory[PLAYER_ONE + 4], memory[PLAYER_ONE + 6], memory[PLAYER_ONE + 7]);
    return 0;
}

static int expect_buttons(uint8_t confirm, uint8_t cancel, const char *stage)
{
    return expect_report(0,confirm,cancel,stage);
}

#ifdef TOPSPIN_PAD_OPEN_TEST
#include "menu_xpad.inc"
#endif

int main(void)
{
    InputHostConfig config;
    xbox_HostInputDefaults(&config);
    config.keyboard = INPUT_HOST_KEYBOARD_MERGE;
    config.virtual_pads = 1;
    config.no_pads = 1;
    config.use_sdl = 1;
    config.rumble_on_connect = 0;

    TopSpinActionBindings bindings;
    topspin_actions_defaults(&bindings);
    if (!topspin_actions_project(&bindings, TOPSPIN_CONTEXT_MENU, &config.padmap, &config.keys))
        return 1;
#ifdef TOPSPIN_PAD_OPEN_TEST
    SDL_SetAtomicInt(&unavailable, 1);
#endif
    xbox_HostInputStart(&config);
    atexit(xbox_HostInputStop);
#ifdef TOPSPIN_PAD_OPEN_TEST
    SDL_Delay(250);
    if (xbox_HostInputSlotIsVirtual(0)) return 1;
    SDL_SetAtomicInt(&unavailable, 0);
    Uint64 until = SDL_GetTicks() + 2500;
    while (!xbox_HostInputSlotIsVirtual(0) && SDL_GetTicks() < until) SDL_Delay(5);
#endif
    if (!xbox_HostInputSlotIsVirtual(0)) {
        fputs("No SDL3 virtual pad in P1\n", stderr);
        return 1;
    }

    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    if (!topspin_native_input_init("abc", 3)) return 1;
    uint8_t held[INPUT_CONTROL_COUNT] = {0};
    SDL_Delay(HELD_MS);
    /* The title screen tests the digital Start edge, independently of A. */
    held[INPUT_START] = 1;
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_report(0x10, 0, 0, "P1 Start")) return 1;
    held[INPUT_START] = 0;
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_report(0, 0, 0, "P1 Start released")) return 1;
    xbox_HostInputKey(0x0d, 1);
    xbox_HostInputKey(0x0d, 0);
    if (!expect_report(0x10, 0, 0, "Enter tap") ||
        !expect_report(0, 0, 0, "Enter release")) return 1;
    held[INPUT_A] = 1; /* SDL south */
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_buttons(255, 0, "Confirm held")) return 1;
    held[INPUT_A] = 0;
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_buttons(0, 0, "Confirm released")) return 1;

    xbox_HostInputKey(0x1b, 1); /* Escape */
    if (!expect_buttons(0, 255, "Keyboard Cancel")) return 1;
    xbox_HostInputFocus(0);
    if (!expect_buttons(0, 0, "Focus lost")) return 1;
    xbox_HostInputFocus(1);
    SDL_Delay(HELD_MS);

    if (!topspin_action_bind(&bindings, TOPSPIN_ACTION_CONFIRM, "east") ||
        !topspin_action_bind(&bindings, TOPSPIN_ACTION_CANCEL, "south") ||
        !topspin_actions_project(&bindings, TOPSPIN_CONTEXT_MENU, &config.padmap, &config.keys))
        return 1;
    xbox_HostInputConfigure(&config);
    held[INPUT_A] = 1;
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_buttons(0, 255, "Remapped south")) return 1;
    held[INPUT_A] = 0;
    held[INPUT_B] = 1; /* SDL east */
    xbox_HostInputScriptVirtual(0, held);
    if (!expect_buttons(255, 0, "Remapped east")) return 1;
#ifdef TOPSPIN_PAD_OPEN_TEST
    xbox_HostInputStop();
    if (!test_external_receiver()) return 1;
#endif
    puts("PASS: SDL3 and keyboard supply P1 Start/Confirm/Cancel with no USB button reports");
    return 0;
}

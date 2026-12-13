/* Verify the wrapped writer against the shared host and SDL virtual motors.
 * Motor callbacks are asserted by check_rumble_sdl.py. Own work: djultra64. */
#include "host_shutdown.h"
#include "rumble_host.h"
#include "input/input_host.h"

#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Thread_local uint32_t g_eax, g_esp;
ptrdiff_t g_xbox_mem_offset;
extern unsigned legacy_calls;
extern void TOPSPIN_RUMBLE_WRITER(void);
static unsigned char memory[TOPSPIN_RUMBLE_FEEDBACK + 0x400];

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); goto fail; \
    } } while (0)

static void write_word(uint32_t address, uint32_t value)
{
    memcpy(memory + address, &value, sizeof value);
}

static void motor(int slot, uint16_t low, uint16_t high, uint32_t caller)
{
    uint32_t feedback = TOPSPIN_RUMBLE_FEEDBACK + 0xdcu * (unsigned)slot;
    g_esp = 0x11000;
    write_word(g_esp, caller);
    write_word(g_esp + 4, 0x30000);
    write_word(g_esp + 8, feedback);
    write_word(feedback + 0x60, 0x30000);
    memcpy(memory + feedback + 0x42, &low, sizeof low);
    memcpy(memory + feedback + 0x44, &high, sizeof high);
    TOPSPIN_RUMBLE_WRITER();
}

static void stage(const char *name)
{
    fprintf(stderr, "CASE %s\n", name);
    fflush(stderr);
}

static void isolate_sdl(void)
{
    static const char *const drivers[] = {
        SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT,
        SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_GAMEINPUT
    };
    for (unsigned i = 0; i < sizeof drivers / sizeof *drivers; ++i)
        SDL_SetHintWithPriority(drivers[i], "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
}

static int wait_slot(int slot, int present)
{
    Uint64 deadline = SDL_GetTicks() + 1800;
    do {
        if (present == xbox_HostInputSlotIsVirtual(slot)) return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    return 0;
}

int main(void)
{
    InputHostConfig config;
    int count = 0;
    SDL_JoystickID *ids = NULL;
    SDL_JoystickID first = 0;

    isolate_sdl();
#ifdef _WIN32
    _putenv_s("TOPSPIN_NATIVE_RUMBLE", "");
    _putenv_s("RECOMP_PAD_PORT", "");
#else
    unsetenv("TOPSPIN_NATIVE_RUMBLE");
    unsetenv("RECOMP_PAD_PORT");
#endif
    xbox_HostInputDefaults(&config);
    config.virtual_pads = 2;
    config.virtual_late_ms = 2000;
    config.no_pads = 1;
    config.keyboard = INPUT_HOST_KEYBOARD_OFF;
    config.rumble_on_connect = 0;
    config.rumble_floor = 0;
    config.rumble_min_ms = 0;
    config.start_unfocused = 1;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;

    CHECK(xbox_HostInputStart(&config) == 2);
    CHECK(topspin_native_rumble_init(1));
    ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count && !first; ++i)
        if (SDL_IsJoystickVirtual(ids[i])) first = ids[i];
    SDL_free(ids);
    CHECK(first != 0 && wait_slot(0, 1) && wait_slot(1, 1));

    stage("unfocused");
    motor(0, 1111, 2222, TOPSPIN_RUMBLE_UPDATE);
    xbox_HostInputFocus(1);
    SDL_Delay(75);

    stage("ports");
    motor(0, 655, 999, TOPSPIN_RUMBLE_UPDATE);
    motor(1, 111, 444, TOPSPIN_RUMBLE_UPDATE);
    SDL_Delay(75);

    stage("game_stop");
    motor(1, 0, 0, TOPSPIN_RUMBLE_STOP);
    SDL_Delay(75);

    stage("focus_loss");
    xbox_HostInputFocus(0);
    motor(0, 500, 600, TOPSPIN_RUMBLE_UPDATE);
    xbox_HostInputFocus(1);
    SDL_Delay(75);

    stage("ui_enter");
    motor(0, 511, 611, TOPSPIN_RUMBLE_UPDATE);
    SDL_Delay(75);
    xbox_HostInputSetUiActive(1);
    motor(0, 2500, 2600, TOPSPIN_RUMBLE_UPDATE);
    SDL_Delay(75);
    xbox_HostInputSetUiActive(0);
    SDL_Delay(75);

    stage("detach");
    motor(0, 555, 777, TOPSPIN_RUMBLE_UPDATE);
    SDL_Delay(75);
    CHECK(SDL_DetachVirtualJoystick(first) && wait_slot(0, 0));
    CHECK(wait_slot(1, 1));

    stage("replacement");
    motor(0, 333, 999, TOPSPIN_RUMBLE_UPDATE);
    CHECK(wait_slot(0, 1));
    SDL_Delay(75);

    stage("handoff");
    motor(0, 222, 123, TOPSPIN_RUMBLE_UPDATE);
    SDL_Delay(75);
    topspin_host_input_shutdown();
    CHECK(!xbox_HostInputActive());

    stage("next_mode");
    config.virtual_late_ms = 0;
    config.virtual_pads = 1;
    config.start_unfocused = 0;
    CHECK(xbox_HostInputStart(&config) == 1);
    SDL_Delay(75);
    xbox_HostInputStop();

    stage("all_ports");
    config.virtual_pads = 4;
    CHECK(xbox_HostInputStart(&config) == 4);
    for (int port = 0; port < 4; ++port) {
        CHECK(wait_slot(port, 1));
        motor(port, 1000 + port, 800 + port, TOPSPIN_RUMBLE_UPDATE);
    }
    SDL_Delay(75);
    xbox_HostInputStop();
    CHECK(!legacy_calls);
    return EXIT_SUCCESS;

fail:
    xbox_HostInputStop();
    return EXIT_FAILURE;
}

/* The host input layer with SDL virtual pads and the keyboard: window focus,
 * buttons already held, prompts before and after input, the last device used
 * and RECOMPLAUNCHER_PAD through controls.c. No physical controller is opened.
 * Own work: djultra64. */
#include "controller_actions.h"
#include "controls.h"
#include "keyboard_focus.h"
#include "input/input_host.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* controls.c sizes the emulated hub; there is none here. */
void xbox_UsbSetPadCount(int count) { (void)count; }

enum { VK_ESCAPE_KEY = 0x1b, SETTLE_MS = 200 };
static int failures;

#define CHECK(ok, what) \
    do { if (!(ok)) { fprintf(stderr, "FAIL %s (line %d): %s\n", __func__, __LINE__, what); failures++; } } while (0)

static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value); /* "" removes it */
#else
    if (*value) setenv(name, value, 1); else unsetenv(name);
#endif
}

static void disable_hardware_pads(void)
{
    static const char *const drivers[] = {
        SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT,
        SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_GAMEINPUT };
    for (size_t i = 0; i < sizeof drivers / sizeof *drivers; i++)
        SDL_SetHintWithPriority(drivers[i], "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
}

static InputHostConfig isolated_config(int virtual_pads)
{
    InputHostConfig cfg;
    xbox_HostInputDefaults(&cfg);
    cfg.keyboard = INPUT_HOST_KEYBOARD_MERGE;
    cfg.players = 1;
    cfg.no_pads = 1;
    cfg.virtual_pads = virtual_pads;
    cfg.rumble_on_connect = 0;
    input_bindings_parse(&cfg.keys, INPUT_B, "Escape");
    return cfg;
}

/* Hold one control on a virtual pad, or none (control < 0). */
static void hold(int slot, int control)
{
    uint8_t held[INPUT_CONTROL_COUNT] = {0};
    if (control >= 0) held[control] = 1;
    xbox_HostInputScriptVirtual(slot, held);
}
static void release(int slot) { hold(slot, -1); }

static XBOX_INPUT_STATE state_of(int slot)
{
    XBOX_INPUT_STATE state;
    if (xbox_HostInputGetState(slot, &state) != ERROR_SUCCESS) memset(&state, 0, sizeof state);
    return state;
}

static int becomes(int slot, int control, uint8_t value)
{
    Uint64 deadline = SDL_GetTicks() + 1000;
    do {
        if (state_of(slot).Gamepad.bAnalogButtons[control - INPUT_A] == value) return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    return 0;
}

static int stays_at_rest(int slot, int ms)
{
    static const XBOX_GAMEPAD rest;
    Uint64 deadline = SDL_GetTicks() + (Uint64)ms;
    do {
        XBOX_INPUT_STATE state = state_of(slot);
        if (memcmp(&state.Gamepad, &rest, sizeof rest)) return 0;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    return 1;
}

static int stick_moves_right(int slot)
{
    Uint64 deadline = SDL_GetTicks() + 1000;
    do {
        if (state_of(slot).Gamepad.sThumbLX > 16000) return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    return 0;
}

static int last_becomes(int kind, int slot, int family)
{
    Uint64 deadline = SDL_GetTicks() + 1000;
    InputDeviceIdentity id;
    do {
        xbox_HostInputLastDevice(&id);
        if (id.kind == kind && (kind == INPUT_DEVICE_NONE || id.slot == slot) && id.family == family)
            return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    fprintf(stderr, "  last device: kind %d, slot %d, family %d\n", id.kind, id.slot, id.family);
    return 0;
}

static int labels_are(const InputDeviceIdentity *id, int family)
{
    for (unsigned p = 0; p < 4; p++)
        if (id->face_label[p] != input_family_face_label(family, p)) return 0;
    return 1;
}

static XBOX_INPUT_STATE frame_of(int slot)
{
    XBOX_INPUT_STATE state = {0};
    CHECK(xbox_HostInputConsumeFrame(slot, &state) == ERROR_SUCCESS, "native sample");
    return state;
}

static void test_frame_reads(void)
{
    InputHostConfig cfg = isolated_config(4);
    xbox_HostInputStart(&cfg);
    /* The main window thread shares this queue with the reader. A wakeup
     * for surface creation or close must survive a controller poll. */
    const uint32_t wake=SDL_RegisterEvents(1);
    SDL_Event e={0};
    e.type=wake;
    e.user.code=173;
    CHECK(wake!=(uint32_t)-1 && SDL_PushEvent(&e), "cannot post window-thread wakeup");
    SDL_Delay(SETTLE_MS);
    memset(&e,0,sizeof e);
    CHECK(SDL_PeepEvents(&e,1,SDL_GETEVENT,wake,wake)==1 && e.user.code==173,
          "reader consumed a main-thread window event");
    for (int i = 0; i < 4; ++i) {
        CHECK(xbox_HostInputSlotIsVirtual(i), "expected a virtual device");
        hold(i, INPUT_A + i);
        CHECK(becomes(i, INPUT_A + i, 255), "short press observed by SDL");
        release(i);
        CHECK(becomes(i, INPUT_A + i, 0), "released before next frame");
    }
    for (int i = 0; i < 4; ++i) {
        XBOX_INPUT_STATE pressed = frame_of(i), released = frame_of(i);
        CHECK(pressed.Gamepad.bAnalogButtons[i] == 255, "tap survives ordinary status queries");
        CHECK(!released.Gamepad.bAnalogButtons[i], "release on next frame without a hold timer");
        CHECK(pressed.dwPacketNumber != released.dwPacketNumber, "separate press and release");
    }
    hold(0, INPUT_A);
    CHECK(becomes(0, INPUT_A, 255), "held press");
    CHECK(frame_of(0).Gamepad.bAnalogButtons[0] == 255, "first held frame");
    SDL_Delay(20);
    CHECK(frame_of(0).Gamepad.bAnalogButtons[0] == 255, "second held frame");
    release(0);
    CHECK(becomes(0, INPUT_A, 0), "release published");
    CHECK(!frame_of(0).Gamepad.bAnalogButtons[0], "no extra held frame");
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    CHECK(frame_of(0).Gamepad.bAnalogButtons[1] == 255, "two key events in the same poll");
    CHECK(!frame_of(0).Gamepad.bAnalogButtons[1], "keyboard tap delivered once");
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    xbox_HostInputFocus(0);
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    xbox_HostInputFocus(1);
    SDL_Delay(20);
    CHECK(!frame_of(0).Gamepad.bAnalogButtons[1], "focus change invalidates queued input");
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    xbox_HostInputSetUiActive(1);
    xbox_HostInputSetUiActive(0);
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    CHECK(!frame_of(0).Gamepad.bAnalogButtons[1], "UI overlay clears a pending tap");
    xbox_HostInputStop();
}

static void test_reads_nothing_until_it_has_focus(void)
{
    InputHostConfig cfg = isolated_config(1);
    InputDeviceIdentity id;
    cfg.start_unfocused = 1;
    xbox_HostInputStart(&cfg);
    hold(0, INPUT_A);
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    CHECK(stays_at_rest(0, SETTLE_MS), "input was read before the window had the focus");
    CHECK(!xbox_HostInputLastDevice(&id), "unfocused input chose the prompts");
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    xbox_HostInputFocus(1);
    CHECK(stays_at_rest(0, SETTLE_MS), "a button held since before the focus read as a press");
    release(0);
    SDL_Delay(50);
    hold(0, INPUT_A);
    CHECK(becomes(0, INPUT_A, 255), "a press with the focus was not read");
    xbox_HostInputStop();
}

static void test_held_button_is_not_a_new_press(void)
{
    InputHostConfig cfg = isolated_config(1);
    xbox_HostInputStart(&cfg);
    SDL_Delay(SETTLE_MS);
    hold(0, INPUT_A);
    CHECK(becomes(0, INPUT_A, 255), "a press was not read");
    xbox_HostInputFocus(0);
    CHECK(becomes(0, INPUT_A, 0), "an unfocused pad was read");
    xbox_HostInputFocus(1);
    CHECK(stays_at_rest(0, SETTLE_MS), "a button held across the focus change read as a new press");
    release(0);
    SDL_Delay(50);
    hold(0, INPUT_A);
    CHECK(becomes(0, INPUT_A, 255), "pressing it again was not read");
    release(0);
    xbox_HostInputFocus(0);
    SDL_Delay(50);
    hold(0, INPUT_LSTICK_RIGHT);
    xbox_HostInputFocus(1);
    CHECK(stick_moves_right(0), "a stick held across the focus change was held back");
    xbox_HostInputStop();
}

/* SDL drops presses made while another window has the focus (the launcher's
 * overlay, say), so a button still held on the way back shows up after it. */
static void test_press_made_in_another_window_is_ignored(void)
{
    InputHostConfig cfg = isolated_config(1);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) { CHECK(0, SDL_GetError()); return; }
    SDL_Window *window = SDL_CreateWindow("input test", 64, 64, 0); /* focused */
    xbox_HostInputStart(&cfg);
    SDL_Delay(SETTLE_MS);
    SDL_HideWindow(window); /* another window takes the focus */
    xbox_HostInputFocus(0);
    hold(0, INPUT_A);
    SDL_Delay(50);
    xbox_HostInputFocus(1);
    SDL_Delay(20);
    SDL_ShowWindow(window); /* SDL hears about it a little after the host */
    hold(0, INPUT_A);       /* the pad's next report, button still down */
    CHECK(stays_at_rest(0, SETTLE_MS), "a press made in another window reached the title");
    release(0);
    SDL_Delay(50);
    hold(0, INPUT_A);
    CHECK(becomes(0, INPUT_A, 255), "pressing it again was not read");
    xbox_HostInputStop();
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

static void test_background_events_stay_off(void)
{
    InputHostConfig cfg = isolated_config(1);
    const char *hint;
    xbox_HostInputStart(&cfg);
    hint = SDL_GetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
    CHECK(hint && !strcmp(hint, "0"), "SDL background joystick events were turned on");
    xbox_HostInputStop();
    cfg.ignore_focus = 1;
    xbox_HostInputStart(&cfg);
    hint = SDL_GetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
    CHECK(hint && !strcmp(hint, "1"), "the focus-ignoring diagnostic lost background events");
    xbox_HostInputStop();
}

static void test_prompts_before_any_input(void)
{
    InputHostConfig cfg = isolated_config(0);
    InputDeviceIdentity id;
    cfg.default_family = INPUT_FAMILY_PLAYSTATION;
    xbox_HostInputStart(&cfg);
    CHECK(!xbox_HostInputLastDevice(&id), "there was no input yet");
    CHECK(id.kind == INPUT_DEVICE_NONE && id.family == INPUT_FAMILY_PLAYSTATION &&
          labels_are(&id, INPUT_FAMILY_PLAYSTATION), "the launcher's pad was not used for the first prompts");
    xbox_HostInputSetPromptFamily(INPUT_FAMILY_NINTENDO);
    CHECK(!xbox_HostInputLastDevice(&id) && id.family == INPUT_FAMILY_NINTENDO &&
          labels_are(&id, INPUT_FAMILY_NINTENDO), "a chosen family did not override the launcher's pad");
    xbox_HostInputSetPromptFamily(INPUT_FAMILY_AUTO);
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    CHECK(xbox_HostInputLastDevice(&id) && id.kind == INPUT_DEVICE_KEYBOARD,
          "the keyboard did not override the launcher's pad");
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    xbox_HostInputStop();

    cfg.default_family = 0;
    xbox_HostInputStart(&cfg);
    CHECK(!xbox_HostInputLastDevice(&id) && id.family == INPUT_FAMILY_UNKNOWN,
          "prompts changed with no pad and no hint");
    xbox_HostInputStop();
}

static void test_player_one_pad_decides_before_input(void)
{
    InputHostConfig cfg = isolated_config(1);
    InputDeviceIdentity id;
    cfg.virtual_vendor[0] = 0x057e; cfg.virtual_product[0] = 0x2009; /* Switch Pro */
    cfg.default_family = INPUT_FAMILY_XBOX;
    xbox_HostInputStart(&cfg);
    CHECK(!xbox_HostInputLastDevice(&id), "there was no input yet");
    CHECK(id.family == INPUT_FAMILY_NINTENDO && labels_are(&id, INPUT_FAMILY_NINTENDO),
          "player 1's Switch pad did not decide the first prompts");
    xbox_HostInputStop();
}

static void test_last_device_keeps_positions_and_glyphs(void)
{
    InputHostConfig cfg = isolated_config(2);
    InputDeviceIdentity id;
    cfg.virtual_vendor[0] = 0x054c; cfg.virtual_product[0] = 0x0ce6; /* DualSense */
    cfg.virtual_vendor[1] = 0x057e; cfg.virtual_product[1] = 0x2009; /* Switch Pro */
    xbox_HostInputStart(&cfg);
    SDL_Delay(SETTLE_MS);

    hold(0, INPUT_A); /* south: Cross, and Xbox A by position */
    CHECK(becomes(0, INPUT_A, 255), "DualSense south did not press A");
    CHECK(last_becomes(INPUT_DEVICE_PAD, 0, INPUT_FAMILY_PLAYSTATION), "the DualSense was not the last device");
    release(0);
    hold(1, INPUT_A); /* south: B on a Switch pad */
    CHECK(becomes(1, INPUT_A, 255), "Switch south did not press A");
    CHECK(last_becomes(INPUT_DEVICE_PAD, 1, INPUT_FAMILY_NINTENDO), "the Switch pad was not the last device");
    xbox_HostInputLastDevice(&id);
    CHECK(labels_are(&id, INPUT_FAMILY_NINTENDO), "Switch face labels do not match their positions");
    release(1);
    xbox_HostInputKey(VK_ESCAPE_KEY, 1);
    CHECK(last_becomes(INPUT_DEVICE_KEYBOARD, 0, INPUT_FAMILY_KEYBOARD), "the keyboard was not the last device");
    xbox_HostInputKey(VK_ESCAPE_KEY, 0);
    hold(0, INPUT_B); /* east: Circle */
    CHECK(becomes(0, INPUT_B, 255), "DualSense east did not press B");
    CHECK(last_becomes(INPUT_DEVICE_PAD, 0, INPUT_FAMILY_PLAYSTATION), "the pad did not take the prompts back");

    xbox_HostInputSetPromptFamily(INPUT_FAMILY_XBOX);
    CHECK(xbox_HostInputLastDevice(&id) && id.family == INPUT_FAMILY_XBOX &&
          id.detected_family == INPUT_FAMILY_PLAYSTATION && labels_are(&id, INPUT_FAMILY_XBOX),
          "a chosen family did not override the pad");
    xbox_HostInputSetPromptFamily(INPUT_FAMILY_AUTO);
    CHECK(xbox_HostInputLastDevice(&id) && id.family == INPUT_FAMILY_PLAYSTATION &&
          labels_are(&id, INPUT_FAMILY_PLAYSTATION), "automatic prompts did not return");
    release(0);
    xbox_HostInputStop();
}

static void test_pad_plugged_in_later_is_a_virtual_pad(void)
{
    InputHostConfig cfg = isolated_config(1);
    Uint64 deadline;
    cfg.virtual_late_ms = 50;
    xbox_HostInputStart(&cfg);
    deadline = SDL_GetTicks() + 2000;
    while (!xbox_HostInputSlotInfo(1, NULL, 0) && SDL_GetTicks() < deadline) SDL_Delay(5);
    CHECK(xbox_HostInputSlotIsVirtual(1), "the pad plugged in later counts as a physical one");
    SDL_Delay(SETTLE_MS);
    hold(1, INPUT_A);
    CHECK(becomes(1, INPUT_A, 255), "the pad plugged in later cannot be driven");
    xbox_HostInputStop();
}

static void detach_virtual_pads(void)
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count; i++)
        if (SDL_IsJoystickVirtual(ids[i])) SDL_DetachVirtualJoystick(ids[i]);
    SDL_free(ids);
}

/* controls.c reads the environment the launchers set. Its diagnostic virtual
 * pad stands for a connected pad; unplugging it leaves only the hint. */
static void check_launcher_pad(const char *launcher_pad, const char *chosen, int family, const char *confirm)
{
    InputDeviceIdentity id;
    TopSpinActionPrompt prompt;
    fprintf(stderr, "launcher pad '%s', chosen '%s'\n", launcher_pad, chosen);
    set_env("TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD", "1");
    set_env("TOPSPIN_MANUAL_DIAGNOSTICS", "1");
    set_env("RECOMPLAUNCHER_PAD", launcher_pad);
    set_env("TOPSPIN_CONTROLLER_FAMILY", chosen);
    topspin_controls_start();
    if (!*chosen)
        CHECK(!xbox_HostInputLastDevice(&id) && id.family == INPUT_FAMILY_XBOX,
              "the connected pad did not come before the launcher's");
    detach_virtual_pads();
    CHECK(last_becomes(INPUT_DEVICE_NONE, 0, family), "the launcher pad was not applied as specified");
    CHECK(topspin_controls_prompt(TOPSPIN_ACTION_CONFIRM, &prompt) && !strcmp(prompt.label, confirm),
          "wrong first Confirm prompt");
    xbox_HostInputStop();
}

static void test_controls_wait_for_the_focus(void)
{
    set_env("TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD", "");
    set_env("TOPSPIN_MANUAL_DIAGNOSTICS", "");
    set_env("RECOMPLAUNCHER_PAD", "");
    set_env("TOPSPIN_CONTROLLER_FAMILY", "");
    /* This run does not exclude physical pads itself, so hide every gamepad. */
    SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x0000/0x0000", SDL_HINT_OVERRIDE);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) { CHECK(0, SDL_GetError()); return; }
    SDL_Window *window = SDL_CreateWindow("input test", 64, 64, SDL_WINDOW_HIDDEN);
    topspin_controls_start();
    CHECK(xbox_HostInputSlotInfo(0, NULL, 0) == 2, "precondition: only the keyboard should be open");
    topspin_controls_key(SDLK_ESCAPE, 1);
    CHECK(stays_at_rest(0, SETTLE_MS), "the keyboard was read before the window had the focus");
    topspin_controls_key(SDLK_ESCAPE, 0);
    xbox_HostInputFocus(1); /* main.c and the Windows host report it like this */
    topspin_controls_key(SDLK_ESCAPE, 1);
    CHECK(becomes(0, INPUT_B, 255), "the keyboard was not read with the focus");
    xbox_HostInputStop();
    SDL_DestroyWindow(window);
#ifndef _WIN32
    /* A window that already has the focus at start gets no focus event. */
    window = SDL_CreateWindow("input test", 64, 64, 0);
    topspin_controls_start();
    topspin_controls_key(SDLK_ESCAPE, 1);
    CHECK(becomes(0, INPUT_B, 255), "a focused window's keyboard was not read");
    xbox_HostInputStop();
    SDL_DestroyWindow(window);
#endif
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

static void test_keys_from_previous_window(void)
{
    TopspinKeyHold hold = {0};
    unsigned char keys[32] = {0};
    keys[36 / 8] |= 1u << (36 % 8); /* Return */
    keys[255 / 8] |= 0x80;
    topspin_held_keys_focus(&hold, keys);
    CHECK(!topspin_held_key_event(&hold, 36, 1), "first server repeat escaped");
    CHECK(!topspin_held_key_event(&hold, 36, 1), "later repeat escaped");
    CHECK(!topspin_held_key_event(&hold, 255, 1), "last keycode escaped");
    CHECK(topspin_held_key_event(&hold, 23, 1), "new key blocked");
    CHECK(topspin_held_key_event(&hold, 0, 1), "non-X11 event blocked");
    CHECK(topspin_held_key_event(&hold, 256, 1), "unrelated raw code blocked");
    CHECK(topspin_held_key_event(&hold, 36, 0), "Return release lost");
    CHECK(topspin_held_key_event(&hold, 36, 1), "new Return blocked");
    /* SDL can omit KeyUp when the key was released before its first repeat. */
    keys[255 / 8] = 0;
    CHECK(!topspin_held_keys_refresh(&hold, keys), "new presses entered the hold mask");
    CHECK(topspin_held_key_event(&hold, 255, 1), "release without an event lost");
    topspin_held_keys_focus(&hold, keys);
    topspin_held_keys_focus(&hold, NULL);
    CHECK(topspin_held_key_event(&hold, 36, 1), "old focus mask retained");
}

int main(void)
{
    test_keys_from_previous_window();
    set_env("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "");
    disable_hardware_pads();
    test_frame_reads();
    test_reads_nothing_until_it_has_focus();
    test_held_button_is_not_a_new_press();
    test_press_made_in_another_window_is_ignored();
    test_background_events_stay_off();
    test_prompts_before_any_input();
    test_player_one_pad_decides_before_input();
    test_last_device_keeps_positions_and_glyphs();
    test_pad_plugged_in_later_is_a_virtual_pad();
    check_launcher_pad("playstation", "", INPUT_FAMILY_PLAYSTATION, "Cross");
    check_launcher_pad("xbox", "", INPUT_FAMILY_XBOX, "A");
    check_launcher_pad("nintendo", "", INPUT_FAMILY_UNKNOWN, input_source_name(INPUT_SRC_SOUTH));
    check_launcher_pad("playstation", "nintendo", INPUT_FAMILY_NINTENDO, "B");
    test_controls_wait_for_the_focus();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("PASS: focus, held buttons, first prompts, last device and RECOMPLAUNCHER_PAD");
    return 0;
}

/* SDL injects reports into private virtual joysticks, never a real device.
 * Expose precisely those IDs to the same reader the game uses. djultra64. */
static SDL_JoystickID devices[2];
static SDL_Joystick *pads[2];
static int controllers;

SDL_JoystickID *SDLCALL __wrap_SDL_GetGamepads(int *count)
{
    SDL_JoystickID *ids = SDL_calloc(controllers + 1, sizeof(*ids));
    if (!ids) FAIL_TEST();
    memcpy(ids, devices, controllers * sizeof(*ids));
    if (count) *count = controllers;
    return ids;
}

SDL_Gamepad *SDLCALL __real_SDL_OpenGamepad(SDL_JoystickID id);
SDL_Gamepad *SDLCALL __wrap_SDL_OpenGamepad(SDL_JoystickID id)
{
    if (!SDL_IsJoystickVirtual(id) || (id != devices[0] && id != devices[1])) FAIL_TEST();
    return __real_SDL_OpenGamepad(id);
}

static void setup_devices(void)
{
    const char *const drivers[] = {
        SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT,
        SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_GAMEINPUT
    };
    for (size_t i = 0; i < sizeof drivers / sizeof *drivers; ++i)
        SDL_SetHintWithPriority(drivers[i], "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!SDL_Init(SDL_INIT_GAMEPAD)) FAIL_TEST();
    for (int i = 0; i < controllers; ++i) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.name = "Generic X-Box pad";
        desc.vendor_id = 0x3537;
        desc.product_id = 0x1035;
        desc.nbuttons = 11;
        desc.naxes = 6;
        desc.nhats = 1;
        devices[i] = SDL_AttachVirtualJoystick(&desc);
        pads[i] = devices[i] ? SDL_OpenJoystick(devices[i]) : NULL;
        if (!pads[i] || !SDL_SetGamepadMapping(devices[i],
              "*,Generic X-Box pad,a:b0,b:b1,x:b2,y:b3,back:b6,guide:b8,start:b7,"
              "leftstick:b9,rightstick:b10,leftshoulder:b4,rightshoulder:b5,"
              "dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
              "leftx:a0,lefty:a1,rightx:a3,righty:a4,lefttrigger:a2,righttrigger:a5,type:standard,"))
            FAIL_TEST();
    }
    topspin_controls_start();
    if (!xbox_HostInputUsesSdl() || !topspin_native_input_init("abc", 3) ||
        !topspin_native_ports_init("abc", 3, 1, 1)) FAIL_TEST();
    xbox_HostInputFocus(1);
    SDL_Delay(200);
}

static void stop_devices(void)
{
    xbox_HostInputStop();
    for (int i = 0; i < controllers; ++i) {
        SDL_CloseJoystick(pads[i]);
        SDL_DetachVirtualJoystick(devices[i]);
    }
    SDL_Quit();
}

static void send_action(int player, int keyboard, int start, int down)
{
    if (keyboard) {
        topspin_controls_key(start ? SDLK_RETURN : SDLK_SPACE, down);
    } else {
        if (!SDL_SetJoystickVirtualButton(pads[player], start ? 7 : 0, down != 0)) FAIL_TEST();
        SDL_UpdateGamepads();
    }
    /* Wait for the reader without consuming or manufacturing any edges. */
    Uint64 limit = SDL_GetTicks() + 2000;
    do {
        XBOX_INPUT_STATE state = {0};
        if (xbox_HostInputGetState(player, &state) == ERROR_SUCCESS) {
            int held = start ? !!(state.Gamepad.wButtons & 0x10) :
                               state.Gamepad.bAnalogButtons[0] > 30;
            if (held == down) return;
        }
        SDL_Delay(2);
    } while (SDL_GetTicks() < limit);
    fprintf(stderr, "Timed out waiting for %s %s from %s on P%d\n",
            start ? "Start" : "Confirm", down ? "press" : "release",
            keyboard ? "keyboard" : "virtual xpad", player + 1);
    exit(3);
}

/* Reproduce the USB receiver's xpad mapping with SDL. Only the fixture's
 * device is visible to the host. No session or hardware. djultra64. */
static void receiver_tap(SDL_Joystick *pad, int button)
{
    SDL_LockJoysticks();
    SDL_SetJoystickVirtualButton(pad, button, true);
    SDL_UpdateGamepads();
    SDL_SetJoystickVirtualButton(pad, button, false);
    SDL_UpdateGamepads();
    SDL_UnlockJoysticks();
}

static int test_external_receiver(void)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) return 0;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.name = "Generic X-Box pad";
    desc.vendor_id = 0x3537;
    desc.product_id = 0x1035;
    desc.nbuttons = 11;
    desc.naxes = 6;
    desc.nhats = 1;
    receiver = SDL_AttachVirtualJoystick(&desc);
    SDL_Joystick *pad = receiver ? SDL_OpenJoystick(receiver) : NULL;
    if (!pad || !SDL_SetGamepadMapping(receiver,
            "*,Generic X-Box pad,a:b0,b:b1,x:b2,y:b3,back:b6,guide:b8,start:b7,"
            "leftstick:b9,rightstick:b10,leftshoulder:b4,rightshoulder:b5,dpup:h0.1,"
            "dpdown:h0.4,dpleft:h0.8,dpright:h0.2,leftx:a0,lefty:a1,rightx:a3,"
            "righty:a4,lefttrigger:a2,righttrigger:a5,type:standard,")) {
        fprintf(stderr, "receiver mapping failed: %s\n", SDL_GetError());
        return 0;
    }
    InputHostConfig cfg;
    xbox_HostInputDefaults(&cfg);
    cfg.keyboard = INPUT_HOST_KEYBOARD_MERGE;
    cfg.players = 1;
    cfg.rumble_on_connect = 0;
    TopSpinActionBindings bindings;
    topspin_actions_defaults(&bindings);
    if (!topspin_actions_project(&bindings, TOPSPIN_CONTEXT_MENU, &cfg.padmap, &cfg.keys) ||
        xbox_HostInputStart(&cfg) != 1 || !topspin_native_input_init("abc", 3))
        return 0;
    SDL_Delay(HELD_MS);
    InputDeviceIdentity before, after;
    xbox_HostInputLastDevice(&before);
    int ok = SDL_SetJoystickVirtualButton(pad, 7, true) &&
        expect_report(0x10, 0, 0, "xpad Start b7") &&
        SDL_SetJoystickVirtualButton(pad, 7, false) &&
        expect_report(0, 0, 0, "xpad release b7") &&
        SDL_SetJoystickVirtualButton(pad, 0, true) &&
        expect_buttons(255, 0, "xpad A b0") &&
        SDL_SetJoystickVirtualButton(pad, 0, false) &&
        expect_report(0, 0, 0, "xpad release b0");
    xbox_HostInputLastDevice(&after);
    if (before.family != INPUT_FAMILY_XBOX || after.kind != INPUT_DEVICE_PAD ||
        after.family != INPUT_FAMILY_XBOX || after.slot != 0) {
        fprintf(stderr, "xpad family before/after %d/%d, SDL type %d, buttons OK %d\n",
                before.family, after.family, SDL_GetGamepadTypeForID(receiver), ok);
        ok = 0;
    }
    for (unsigned p = 0; p < 4; ++p)
        if (after.face_label[p] != input_family_face_label(INPUT_FAMILY_XBOX, p)) ok = 0;
    /* SDL can deliver both events during one pump, between two state
     * snapshots. Keep the reader out of SDL while producing the pair. */
    for (int i = 0; i < 8; ++i) {
        receiver_tap(pad, i % 2 ? 0 : 7);
        SDL_Delay(16);
        if (!expect_report(i % 2 ? 0 : 0x10, i % 2 ? 255 : 0, 0, "xpad tap") ||
            !expect_report(0, 0, 0, "xpad tap release")) { ok = 0; break; }
        SDL_Delay(12);
        XBOX_INPUT_STATE state;
        if (xbox_HostInputConsumeFrame(0, &state) != 0 ||
            state.Gamepad.wButtons || state.Gamepad.bAnalogButtons[0]) {
            fputs("xpad tap repeated\n", stderr);
            ok = 0;
        }
    }
    xbox_HostInputFocus(0);
    receiver_tap(pad, 7);
    xbox_HostInputFocus(1);
    SDL_Delay(HELD_MS);
    XBOX_INPUT_STATE state;
    if (xbox_HostInputConsumeFrame(0, &state) != 0 || state.Gamepad.wButtons) {
        fputs("background Start reached title\n", stderr);
        ok = 0;
    }
    xbox_HostInputSetPromptFamily(INPUT_FAMILY_NINTENDO);
    xbox_HostInputLastDevice(&after);
    if (after.family != INPUT_FAMILY_NINTENDO ||
        after.face_label[0] != INPUT_LABEL_B || after.face_label[2] != INPUT_LABEL_Y) ok = 0;
    xbox_HostInputSetPromptFamily(INPUT_FAMILY_AUTO);
    xbox_HostInputLastDevice(&after);
    if (after.family != INPUT_FAMILY_XBOX) ok = 0;
    xbox_HostInputStop();
    SDL_CloseJoystick(pad);
    SDL_DetachVirtualJoystick(receiver);
    receiver = 0;
    SDL_Quit();
    if (ok) puts("PASS: standard xpad receiver, b7 Start, b0 Confirm, Xbox labels before and after");
    return ok;
}

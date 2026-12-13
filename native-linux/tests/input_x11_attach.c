/* Own work: djultra64. Keyboard and virtual pad on the attached XID.
 * The window owner is the real topspin_window_host built from the export; each
 * worker attaches to its XID and uses the production SDL event handler.
 * Only run on an isolated, hardware-accelerated X11 test display without physical inputs. */
#include <SDL3/SDL.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "controls.h"
#include "foreign_window.h"
#include "input/input_host.h"

int XTestFakeKeyEvent(Display *display, unsigned int keycode, Bool is_press, unsigned long delay);

void xbox_UsbSetPadCount(int count) { (void)count; }

static const char *scenario = "owner";

static void require(bool ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL %s: %s (SDL: %s)\n", scenario, message, SDL_GetError());
        exit(1);
    }
}

static Window x11_focus(Display *display)
{
    Window window = None;
    int revert;
    XGetInputFocus(display, &window, &revert);
    return window;
}

static void set_focus(Display *display, Window window)
{
    XSetInputFocus(display, window, RevertToParent, CurrentTime);
    XSync(display, False);
    require(x11_focus(display) == window, "private X11 focus did not change");
}

static unsigned gained, lost, key_events;
static void pump(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) key_events++;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) gained++;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) lost++;
        topspin_controls_event(&event);
    }
    topspin_controls_finish_events();
}

static void settle(unsigned milliseconds)
{
    Uint64 until = SDL_GetTicks() + milliseconds;
    do {
        pump();
        SDL_Delay(5);
    } while (SDL_GetTicks() < until);
}

static XBOX_GAMEPAD read_pad(void)
{
    XBOX_INPUT_STATE state;
    require(xbox_HostInputGetState(0, &state) == ERROR_SUCCESS, "read port 1");
    return state.Gamepad;
}

static bool neutral(XBOX_GAMEPAD pad)
{
    static const XBOX_GAMEPAD rest;
    return !memcmp(&pad, &rest, sizeof rest);
}

static bool wait_neutral(unsigned milliseconds)
{
    Uint64 until = SDL_GetTicks() + milliseconds;
    do {
        settle(10);
        if (neutral(read_pad()))
            return true;
    } while (SDL_GetTicks() < until);
    return false;
}

static bool stays_neutral(unsigned milliseconds)
{
    Uint64 until = SDL_GetTicks() + milliseconds;
    do {
        settle(5);
        if (!neutral(read_pad()))
            return false;
    } while (SDL_GetTicks() < until);
    return true;
}

enum field { ANALOG, DIGITAL, LX, LY, RX, RY };

struct binding {
    KeySym sym;
    const char *key, *control;
    enum field field;
    int value;
};

/* The fixed keyboard layout installed by topspin_controls_start (menu context). */
static const struct binding bindings[] = {
    {XK_space, "Space", "A", ANALOG, 0},     {XK_Escape, "Escape", "B", ANALOG, 1},
    {XK_u, "U", "X", ANALOG, 2},             {XK_i, "I", "Y", ANALOG, 3},
    {XK_o, "O", "Black", ANALOG, 4},         {XK_p, "P", "White", ANALOG, 5},
    {XK_q, "Q", "LT", ANALOG, 6},            {XK_e, "E", "RT", ANALOG, 7},
    {XK_Return, "Return", "Start", DIGITAL, XBOX_GAMEPAD_START},
    {XK_Tab, "Tab", "Back", DIGITAL, XBOX_GAMEPAD_BACK},
    {XK_Shift_L, "LShift", "LThumb", DIGITAL, 0x0040},
    {XK_Shift_R, "RShift", "RThumb", DIGITAL, 0x0080},
    {XK_Up, "Up", "DpadUp", DIGITAL, XBOX_GAMEPAD_DPAD_UP},
    {XK_Down, "Down", "DpadDown", DIGITAL, XBOX_GAMEPAD_DPAD_DOWN},
    {XK_Left, "Left", "DpadLeft", DIGITAL, XBOX_GAMEPAD_DPAD_LEFT},
    {XK_Right, "Right", "DpadRight", DIGITAL, XBOX_GAMEPAD_DPAD_RIGHT},
    {XK_w, "W", "LStickUp", LY, 1},          {XK_s, "S", "LStickDown", LY, -1},
    {XK_a, "A", "LStickLeft", LX, -1},       {XK_d, "D", "LStickRight", LX, 1},
    {XK_t, "T", "RStickUp", RY, 1},          {XK_g, "G", "RStickDown", RY, -1},
    {XK_f, "F", "RStickLeft", RX, -1},       {XK_h, "H", "RStickRight", RX, 1},
};

/* Exactly the requested control, everything else at rest. */
static bool only(XBOX_GAMEPAD pad, const struct binding *b)
{
    XBOX_GAMEPAD want;
    memset(&want, 0, sizeof want);
    switch (b->field) {
    case ANALOG: want.bAnalogButtons[b->value] = 255; break;
    case DIGITAL: want.wButtons = (WORD)b->value; break;
    case LX: if (b->value > 0 ? pad.sThumbLX <= 16000 : pad.sThumbLX >= -16000) return false; want.sThumbLX = pad.sThumbLX; break;
    case LY: if (b->value > 0 ? pad.sThumbLY <= 16000 : pad.sThumbLY >= -16000) return false; want.sThumbLY = pad.sThumbLY; break;
    case RX: if (b->value > 0 ? pad.sThumbRX <= 16000 : pad.sThumbRX >= -16000) return false; want.sThumbRX = pad.sThumbRX; break;
    case RY: if (b->value > 0 ? pad.sThumbRY <= 16000 : pad.sThumbRY >= -16000) return false; want.sThumbRY = pad.sThumbRY; break;
    }
    return !memcmp(&pad, &want, sizeof want);
}

static void xkey(Display *display, KeySym sym, bool down)
{
    KeyCode code = XKeysymToKeycode(display, sym);
    require(code != 0, "keysym without keycode");
    require(XTestFakeKeyEvent(display, code, down, 0) != 0, "XTest key event");
    XFlush(display);
}

static void dump(const char *what, XBOX_GAMEPAD pad)
{
    fprintf(stderr, "  %s: buttons=%04x analog=%u,%u,%u,%u,%u,%u,%u,%u L=%d,%d R=%d,%d\n", what, pad.wButtons,
            pad.bAnalogButtons[0], pad.bAnalogButtons[1], pad.bAnalogButtons[2], pad.bAnalogButtons[3],
            pad.bAnalogButtons[4], pad.bAnalogButtons[5], pad.bAnalogButtons[6], pad.bAnalogButtons[7],
            pad.sThumbLX, pad.sThumbLY, pad.sThumbRX, pad.sThumbRY);
}

static unsigned keyboard_sweep(Display *display)
{
    unsigned failed = 0;
    for (size_t i = 0; i < sizeof bindings / sizeof bindings[0]; i++) {
        const struct binding *b = &bindings[i];
        xkey(display, b->sym, true);
        Uint64 until = SDL_GetTicks() + 1000;
        bool hit = false;
        do {
            settle(10);
            hit = only(read_pad(), b);
        } while (!hit && SDL_GetTicks() < until);
        XBOX_GAMEPAD seen = read_pad();
        xkey(display, b->sym, false);
        bool released = wait_neutral(1000);
        if (!hit || !released) {
            fprintf(stderr, "FAIL %s: key %s -> %s (pressed=%d released=%d)\n", scenario, b->key,
                    b->control, hit, released);
            dump("seen while held", seen);
            failed++;
        }
    }
    printf("%s keyboard: %zu keys, %u failed, %u key events seen by SDL\n", scenario,
           sizeof bindings / sizeof bindings[0], failed, key_events);
    return failed;
}

static unsigned pad_press(SDL_Joystick *pad, bool should_read)
{
    require(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, true), "press virtual A");
    Uint64 until = SDL_GetTicks() + (should_read ? 1000 : 250);
    unsigned value;
    do {
        settle(10);
        value = read_pad().bAnalogButtons[0];
    } while (!value && SDL_GetTicks() < until);
    require(SDL_SetJoystickVirtualButton(pad, SDL_GAMEPAD_BUTTON_SOUTH, false), "release virtual A");
    settle(150);
    require(read_pad().bAnalogButtons[0] == 0, "virtual A must be neutral after release");
    return value;
}

static int worker(const char *name, Window peer)
{
    scenario = name;
    const bool background = !strcmp(name, "background");
    /* Focus given, or taken away, after the attachment and before the first event pump. */
    const bool late = !strcmp(name, "late-focus"), blurred = !strcmp(name, "early-blur");
    TopspinForeignWindow parent;
    char error[160];
    require(topspin_foreign_window_parse(getenv("TOPSPIN_PARENT_X11_WINDOW"), getenv("SDL_VIDEODRIVER"),
                                         getenv("SDL_VIDEO_DRIVER"), &parent, error, sizeof error)
            && parent.enabled, "parse TOPSPIN_PARENT_X11_WINDOW as main.c does");
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD), "initialize SDL");
    require(!strcmp(SDL_GetCurrentVideoDriver(), "x11"), "x11 video driver");
    SDL_PropertiesID props = SDL_CreateProperties();
    require(props && SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER, (Sint64)parent.xid)
            && SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true), "attachment properties");
    SDL_Window *window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    require(window && (SDL_GetWindowFlags(window) & SDL_WINDOW_EXTERNAL), "attach external XID");
    (void)SDL_SyncWindow(window); /* as main.c does */
    SDL_PropertiesID wp = SDL_GetWindowProperties(window);
    require(SDL_GetNumberProperty(wp, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0) == (Sint64)parent.xid,
            "attached window identity");
    Display *display = XOpenDisplay(NULL);
    require(display != NULL, "second connection for injection");
    const Window host = (Window)parent.xid;
    const bool native_focus = x11_focus(display) == host;
    const bool sdl_focus = SDL_GetKeyboardFocus() == window;
    printf("%s xid=%u x11_focus=%d sdl_focus=%d\n", name, parent.xid, native_focus, sdl_focus);
    require(native_focus == !(background || late), "test setup focus");

    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "Max Spin virtual test pad";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    require(id && SDL_IsGamepad(id), "attach virtual pad");
    SDL_Joystick *pad = SDL_OpenJoystick(id);
    require(pad != NULL, "open virtual pad");
    if (late) set_focus(display, host);
    if (blurred) set_focus(display, peer);
    topspin_controls_start();
    settle(200);

    unsigned failed = 0;
    if (!strcmp(name, "focused-handoff")) {
        require(stays_neutral(1000), "Return from previous worker reached new worker");
        xkey(display, XK_Return, false);
        settle(100);
    }
    if (background || blurred) {
        xkey(display, XK_space, true);
        require(stays_neutral(250), "keyboard read while another window had the focus");
        xkey(display, XK_space, false);
        require(pad_press(pad, false) == 0, "pad read while another window had the focus");
        set_focus(display, host);
        settle(200);
        require(gained > 0 && SDL_GetKeyboardFocus() == window, "focus gain not delivered");
        printf("background: blocked until focus, gained=%u\n", gained);
    }
    require(pad_press(pad, true) == 255, "virtual pad A on the attached window");
    /* Simulate delivery of an old loss event after the window has the
     * focus again. No further gain event is pending. */
    SDL_Event stale = {0};
    stale.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    stale.window.windowID = SDL_GetWindowID(window);
    topspin_controls_event(&stale);
    settle(200);
    require(pad_press(pad, true) == 255, "reconcile focus without another event");
    failed += keyboard_sweep(display);

    /* Native read: a tap between two title updates arrives exactly once. */
    XBOX_INPUT_STATE frame;
    settle(100);
    require(xbox_HostInputConsumeFrame(0, &frame) == ERROR_SUCCESS, "drain frame");
    xkey(display, XK_space, true);
    xkey(display, XK_space, false);
    settle(150);
    require(neutral(read_pad()), "tap already released");
    require(xbox_HostInputConsumeFrame(0, &frame) == ERROR_SUCCESS && frame.Gamepad.bAnalogButtons[0] == 255,
            "tap lost before the title read it");
    require(xbox_HostInputConsumeFrame(0, &frame) == ERROR_SUCCESS && !frame.Gamepad.bAnalogButtons[0],
            "tap delivered twice");
    printf("%s keyboard tap between reads: delivered once\n", name);

    /* A key held while the focus leaves must be released for the title. */
    xkey(display, XK_space, true);
    settle(60);
    require(read_pad().bAnalogButtons[0] == 255, "Space before focus loss");

    /* Focus loss blocks both devices; regain restores them. */
    set_focus(display, peer);
    settle(200);
    require(neutral(read_pad()), "held key stayed down after focus loss");
    xkey(display, XK_space, false);
    require(lost > 0 && !SDL_GetKeyboardFocus(), "focus loss not delivered");
    stale.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
    topspin_controls_event(&stale);
    settle(200);
    xkey(display, XK_space, true);
    require(stays_neutral(250), "key typed into another window reached the title");
    xkey(display, XK_space, false);
    require(pad_press(pad, false) == 0, "pad read after focus loss or stale focus gain");
    set_focus(display, host);
    settle(200);
    require(pad_press(pad, true) == 255, "pad after focus regain");
    xkey(display, XK_space, true);
    settle(60);
    require(read_pad().bAnalogButtons[0] == 255, "keyboard after focus regain");
    xkey(display, XK_space, false);
    require(wait_neutral(1000), "Space release");

    const KeySym guarded[] = {XK_space, XK_Return, XK_Tab};
    for (size_t i = 0; i < sizeof guarded / sizeof *guarded; i++) {
        set_focus(display, peer);
        settle(100);
        xkey(display, guarded[i], true);
        settle(100);
        set_focus(display, host);
        bool quiet = stays_neutral(1100);
        require(xbox_HostInputConsumeFrame(0, &frame) == ERROR_SUCCESS, "guard frame");
        xkey(display, guarded[i], false);
        settle(90);
        require(quiet && neutral(frame.Gamepad), "held key repeated after focus gain");
        xkey(display, guarded[i], true);
        settle(80);
        bool new_press = !neutral(read_pad());
        xkey(display, guarded[i], false);
        require(new_press && wait_neutral(500), "new press lost after focus gain");
    }
    /* Before SDL receives the first auto-repeat, it can discard KeyUp. */
    set_focus(display, peer);
    settle(80);
    xkey(display, XK_Tab, true);
    set_focus(display, host);
    settle(60);
    xkey(display, XK_Tab, false);
    settle(60);
    xkey(display, XK_Tab, true);
    settle(80);
    bool tab = read_pad().wButtons == XBOX_GAMEPAD_BACK;
    xkey(display, XK_Tab, false);
    require(tab && wait_neutral(500), "Tab release before auto-repeat was lost");

    printf("%s %s gained=%u lost=%u\n", failed ? "FAIL" : "PASS", name, gained, lost);
    xbox_HostInputStop();
    SDL_CloseJoystick(pad);
    SDL_DetachVirtualJoystick(id);
    SDL_DestroyWindow(window);
    XCloseDisplay(display);
    SDL_Quit();
    return failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    /* XTest generates key events on the entire test server. Require an
     * explicit acknowledgement of isolation in both owner and worker. */
    const char *isolated = getenv("TOPSPIN_TEST_PRIVATE_X11");
    require(isolated && !strcmp(isolated, "hardware"),
            "requires a private hardware-accelerated X11 test display");
    if (argc == 4 && !strcmp(argv[1], "--worker"))
        return worker(argv[2], strtoul(argv[3], NULL, 10));
    require(argc == 2, "usage: fixture path/to/topspin_window_host");
    signal(SIGPIPE, SIG_IGN);
    int control[2], ready[2];
    require(!pipe(control) && !pipe(ready), "pipes");
    pid_t owner = fork();
    require(owner >= 0, "fork owner");
    if (owner == 0) {
        dup2(control[0], STDIN_FILENO);
        dup2(ready[1], STDOUT_FILENO);
        close(control[0]); close(control[1]); close(ready[0]); close(ready[1]);
        execl(argv[1], argv[1], (char *)NULL);
        _exit(127);
    }
    close(control[0]);
    close(ready[1]);
    FILE *lines = fdopen(ready[0], "r");
    char line[256];
    unsigned xid = 0, width = 0, height = 0;
    require(lines && fgets(line, sizeof line, lines)
            && sscanf(line, "{\"protocol\":1,\"window\":%u,\"driver\":\"x11\",\"width\":%u,\"height\":%u}",
                      &xid, &width, &height) == 3, "window owner handshake");
    printf("owner topspin_window_host xid=%u %ux%u\n", xid, width, height);

    Display *display = XOpenDisplay(NULL);
    require(display != NULL, "open private X11 display");
    Window peer = XCreateSimpleWindow(display, DefaultRootWindow(display), 1400, 0, 100, 100, 0, 0, 0);
    XMapWindow(display, peer);
    XSync(display, False);
    char id[32], peer_id[32];
    snprintf(id, sizeof id, "%u", xid);
    snprintf(peer_id, sizeof peer_id, "%lu", peer);
    setenv("TOPSPIN_PARENT_X11_WINDOW", id, 1);
    setenv("SDL_VIDEODRIVER", "x11", 1);

    const char *scenarios[] = {"focused-first", "focused-handoff", "background", "late-focus", "early-blur"};
    unsigned failed = 0;
    for (size_t i = 0; i < sizeof scenarios / sizeof scenarios[0]; i++) {
        const bool starts_away = !strcmp(scenarios[i], "background") || !strcmp(scenarios[i], "late-focus");
        set_focus(display, starts_away ? peer : (Window)xid);
        if (!strcmp(scenarios[i], "focused-handoff")) xkey(display, XK_Return, true);
        pid_t child = fork();
        require(child >= 0, "fork worker");
        if (child == 0) {
            execl(argv[0], argv[0], "--worker", scenarios[i], peer_id, (char *)NULL);
            _exit(127);
        }
        int status;
        require(waitpid(child, &status, 0) == child, "wait for worker");
        if (!strcmp(scenarios[i], "focused-handoff")) xkey(display, XK_Return, false);
        failed += !WIFEXITED(status) || WEXITSTATUS(status) != 0;
    }
    XWindowAttributes attributes;
    require(XGetWindowAttributes(display, (Window)xid, &attributes) && attributes.map_state != IsUnmapped,
            "host window must survive the workers");
    require(write(control[1], "Q", 1) == 1, "ask the owner to quit");
    int status;
    require(waitpid(owner, &status, 0) == owner && WIFEXITED(status) && !WEXITSTATUS(status),
            "owner exit status");
    printf("owner window alive across workers and clean exit\n");
    XDestroyWindow(display, peer);
    XCloseDisplay(display);
    printf("%u of %zu attached-XID scenarios failed\n", failed, sizeof scenarios / sizeof scenarios[0]);
    return failed ? 1 : 0;
}

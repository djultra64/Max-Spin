/* The PC's pads, keyboard and mouse as Xbox controllers. See input_host.h. */

#define _CRT_SECURE_NO_WARNINGS
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>

#pragma comment(lib, "winmm.lib")
#else
/* Off Windows there is no XInput: pads are SDL3's or there are none. The
 * threads, events and clocks are the POSIX layer's. */
#include "../platform/win32_compat.h"
#define timeBeginPeriod(ms) ((void)0)
#define timeEndPeriod(ms)   ((void)0)
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_host.h"

#ifdef XBOXRECOMP_HAVE_SDL3
#include <SDL3/SDL.h>
#endif

#define SLOTS         4
#define MAX_DEVICES   8
#define POLL_MS       2
#define RUMBLE_REFRESH_MS 100
#define RUMBLE_HOLD_MS    300
#define CONNECT_BUZZ_MS   250
#define SETTLE_MS         100

typedef struct Device {
    int used;
    int backend;                    /* 1 SDL, 2 XInput */
    int slot;                       /* -1 until assigned */
    char name[64];
#ifdef XBOXRECOMP_HAVE_SDL3
    SDL_Gamepad *gp;
    SDL_JoystickID id;
    SDL_Joystick *vjoy;             /* the virtual pad's joystick, to set its buttons */
#endif
    int is_virtual;
    int family;                     /* what its prompts show */
    uint8_t face_label[4];
    int reading;                    /* it was read on the last poll */
    unsigned focus_epoch;
    ULONGLONG settle_until;         /* a button first seen down before this was already held */
    uint64_t withheld;              /* those buttons (bit per InputSource), until let go */
    uint64_t activity_buttons;
    int reported_input;
    int activity_lx,activity_ly,activity_rx,activity_ry;
    DWORD xi_index;
} Device;

typedef struct Slot {
    int device;                     /* index into dev[], or -1 */
    WORD low, high;                 /* what the title last asked for */
    WORD applied_low, applied_high; /* what the pad was last told */
    ULONGLONG applied_at;
    ULONGLONG hold_until;           /* the pulse in progress runs at least until then */
    ULONGLONG buzz_until;           /* the buzz for a pad that just connected */
    int cancel_rumble;              /* deliver zero even if a new command has arrived */
} Slot;

static void (*g_need_players)(int count);

/* The host may sample a press and release between two title updates. Retain
 * the edge until one update consumes it. Sticks always use the latest position.
 * Keep the PC sample independent of the USB report reader. djultra64. */
typedef struct {
    InputPad pad, pressed, previous;
    DWORD packet;
} InputFrame;

static struct Host {
    int running;
    CRITICAL_SECTION cs;
    HANDLE thread, ready, stop;
    InputHostConfig cfg;
    int kb_slot, kb_merge, players;
    uint8_t key[INPUT_KEY_COUNT];
    uint8_t key_pressed[INPUT_KEY_COUNT];
    InputFrame frame[SLOTS];
    unsigned frame_epoch, focus_epoch;
    uint8_t script_held[INPUT_CONTROL_COUNT];
    ULONGLONG wheel_until[2];
    volatile LONG focused;
    Device dev[MAX_DEVICES];
    Slot slot[SLOTS];
    uint32_t port_revision[SLOTS];   /* survives clearing a vacated slot */
    InputPad out[SLOTS];
    InputPad last[SLOTS];
    InputRaw raw[SLOTS];            /* the pads as read, for a host menu */
    volatile LONG ui_active;
    DWORD packet[SLOTS];
    int found;                      /* pads opened at start */
    InputDeviceIdentity identity;
    int prompt_family;
    int sdl;                        /* SDL is the pad backend */
    int status_log;
    unsigned status_focus, status_reads, status_buttons;
} H;

/* A compatibility backend can be selected after SDL has already assigned
 * the startup pads. Serialize registration with hotplug and replay the
 * occupied high-water mark, including arrivals since the initial scan. */
void xbox_HostInputOnPadSlot(void (*need_players)(int count))
{
    if (!H.running) {
        g_need_players = need_players;
        return;
    }
    EnterCriticalSection(&H.cs);
    g_need_players = need_players;
    if (need_players) {
        for (int i=SLOTS-1;i>=0;--i) {
            if (H.slot[i].device<0) continue;
            need_players(i+1);
            break;
        }
    }
    LeaveCriticalSection(&H.cs);
}

#ifdef XBOXRECOMP_HAVE_SDL3
/* SDL can pump both halves of a tap before our next poll. Watch button
 * downs before either event loop drains them. The watch runs under SDL
 * locks, so it must never wait on H.cs. This tiny mailbox holds only IDs
 * and digital edges. No calls out while locked. Own work: djultra64. */
static struct {
    SDL_JoystickID id;
    uint32_t buttons;
} pending_pads[MAX_DEVICES];
static SDL_SpinLock pending_lock;
_Static_assert(SDL_GAMEPAD_BUTTON_COUNT <= 32, "widen pending buttons");

static void remember_button(SDL_JoystickID id, unsigned button)
{
    if (!id || button >= SDL_GAMEPAD_BUTTON_COUNT) return;
    int free_index = -1;
    SDL_LockSpinlock(&pending_lock);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (pending_pads[i].id == id) { free_index = i; break; }
        if (!pending_pads[i].id) free_index = i;
    }
    if (free_index >= 0) {
        pending_pads[free_index].id = id;
        pending_pads[free_index].buttons |= UINT32_C(1) << button;
    }
    SDL_UnlockSpinlock(&pending_lock);
}

static uint32_t take_buttons(SDL_JoystickID id)
{
    uint32_t result = 0;
    SDL_LockSpinlock(&pending_lock);
    for (int i = 0; i < MAX_DEVICES; ++i) {
        if (pending_pads[i].id == id) {
            result = pending_pads[i].buttons;
            pending_pads[i].id = pending_pads[i].buttons = 0;
            break;
        }
    }
    SDL_UnlockSpinlock(&pending_lock);
    return result;
}

static void forget_buttons(void)
{
    SDL_LockSpinlock(&pending_lock);
    memset(pending_pads, 0, sizeof pending_pads);
    SDL_UnlockSpinlock(&pending_lock);
}
#endif

/* H.cs is held. Discard samples in flight when changing focus or bindings. */
static void clear_frame_inputs(void)
{
    ++H.frame_epoch;
#ifdef XBOXRECOMP_HAVE_SDL3
    forget_buttons();
#endif
    memset(H.key_pressed, 0, sizeof H.key_pressed);
    for (int i = 0; i < SLOTS; ++i) {
        memset(&H.frame[i].pad, 0, sizeof(InputPad));
        memset(&H.frame[i].pressed, 0, sizeof(InputPad));
    }
}

static void publish_pad(InputFrame *frame, const InputPad *pad)
{
    frame->pressed.buttons |= pad->buttons & ~frame->pad.buttons;
    for (unsigned i = 0; i < 8; ++i) {
        if (pad->analog[i] > XBOX_ANALOG_BUTTON_THRESHOLD &&
            frame->pad.analog[i] <= XBOX_ANALOG_BUTTON_THRESHOLD)
            frame->pressed.analog[i] = pad->analog[i];
    }
    frame->pad = *pad;
}

void xbox_HostInputDefaults(InputHostConfig *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->keyboard = INPUT_HOST_KEYBOARD_AUTO;
    cfg->use_sdl = 1;
    cfg->rumble_percent = 100;
    cfg->rumble_floor = 60;
    cfg->rumble_min_ms = 200;
    cfg->rumble_on_connect = 1;
    input_padmap_defaults(&cfg->padmap);
}

/* ---- reading a pad into the raw form ------------------------------------- */

static void raw_directions(InputRaw *r)
{
    r->src[INPUT_SRC_LSTICK_UP]    = (int16_t)(r->ly > 0 ? r->ly : 0);
    r->src[INPUT_SRC_LSTICK_DOWN]  = (int16_t)(r->ly < 0 ? -r->ly : 0);
    r->src[INPUT_SRC_LSTICK_LEFT]  = (int16_t)(r->lx < 0 ? -r->lx : 0);
    r->src[INPUT_SRC_LSTICK_RIGHT] = (int16_t)(r->lx > 0 ? r->lx : 0);
    r->src[INPUT_SRC_RSTICK_UP]    = (int16_t)(r->ry > 0 ? r->ry : 0);
    r->src[INPUT_SRC_RSTICK_DOWN]  = (int16_t)(r->ry < 0 ? -r->ry : 0);
    r->src[INPUT_SRC_RSTICK_LEFT]  = (int16_t)(r->rx < 0 ? -r->rx : 0);
    r->src[INPUT_SRC_RSTICK_RIGHT] = (int16_t)(r->rx > 0 ? r->rx : 0);
}

static int16_t clamp_axis(int v)
{
    return (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
}

#if defined(_WIN32)
static int read_xinput(DWORD index, InputRaw *r)
{
    XINPUT_STATE s;
    WORD b;
    if (XInputGetState(index, &s) != ERROR_SUCCESS) return 0;
    b = s.Gamepad.wButtons;
    memset(r, 0, sizeof(*r));
#define BTN(mask, source) if (b & (mask)) r->src[source] = 32767
    BTN(XINPUT_GAMEPAD_A, INPUT_SRC_SOUTH);
    BTN(XINPUT_GAMEPAD_B, INPUT_SRC_EAST);
    BTN(XINPUT_GAMEPAD_X, INPUT_SRC_WEST);
    BTN(XINPUT_GAMEPAD_Y, INPUT_SRC_NORTH);
    BTN(XINPUT_GAMEPAD_BACK, INPUT_SRC_BACK);
    BTN(XINPUT_GAMEPAD_START, INPUT_SRC_START);
    BTN(XINPUT_GAMEPAD_LEFT_THUMB, INPUT_SRC_LEFT_STICK_CLICK);
    BTN(XINPUT_GAMEPAD_RIGHT_THUMB, INPUT_SRC_RIGHT_STICK_CLICK);
    BTN(XINPUT_GAMEPAD_LEFT_SHOULDER, INPUT_SRC_LEFT_SHOULDER);
    BTN(XINPUT_GAMEPAD_RIGHT_SHOULDER, INPUT_SRC_RIGHT_SHOULDER);
    BTN(XINPUT_GAMEPAD_DPAD_UP, INPUT_SRC_DPAD_UP);
    BTN(XINPUT_GAMEPAD_DPAD_DOWN, INPUT_SRC_DPAD_DOWN);
    BTN(XINPUT_GAMEPAD_DPAD_LEFT, INPUT_SRC_DPAD_LEFT);
    BTN(XINPUT_GAMEPAD_DPAD_RIGHT, INPUT_SRC_DPAD_RIGHT);
#undef BTN
    r->src[INPUT_SRC_LEFT_TRIGGER]  = (int16_t)(s.Gamepad.bLeftTrigger * 32767 / 255);
    r->src[INPUT_SRC_RIGHT_TRIGGER] = (int16_t)(s.Gamepad.bRightTrigger * 32767 / 255);
    r->lx = clamp_axis(s.Gamepad.sThumbLX);
    r->ly = clamp_axis(s.Gamepad.sThumbLY);
    r->rx = clamp_axis(s.Gamepad.sThumbRX);
    r->ry = clamp_axis(s.Gamepad.sThumbRY);
    raw_directions(r);
    return 1;
}
#endif

#ifdef XBOXRECOMP_HAVE_SDL3
static void read_sdl(SDL_Gamepad *gp, SDL_JoystickID id, InputRaw *r)
{
    static const struct { SDL_GamepadButton button; int src; } buttons[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH, INPUT_SRC_SOUTH }, { SDL_GAMEPAD_BUTTON_EAST, INPUT_SRC_EAST },
        { SDL_GAMEPAD_BUTTON_WEST, INPUT_SRC_WEST }, { SDL_GAMEPAD_BUTTON_NORTH, INPUT_SRC_NORTH },
        { SDL_GAMEPAD_BUTTON_BACK, INPUT_SRC_BACK }, { SDL_GAMEPAD_BUTTON_GUIDE, INPUT_SRC_GUIDE },
        { SDL_GAMEPAD_BUTTON_START, INPUT_SRC_START },
        { SDL_GAMEPAD_BUTTON_LEFT_STICK, INPUT_SRC_LEFT_STICK_CLICK },
        { SDL_GAMEPAD_BUTTON_RIGHT_STICK, INPUT_SRC_RIGHT_STICK_CLICK },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, INPUT_SRC_LEFT_SHOULDER },
        { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, INPUT_SRC_RIGHT_SHOULDER },
        { SDL_GAMEPAD_BUTTON_DPAD_UP, INPUT_SRC_DPAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, INPUT_SRC_DPAD_DOWN },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT, INPUT_SRC_DPAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, INPUT_SRC_DPAD_RIGHT },
        { SDL_GAMEPAD_BUTTON_MISC1, INPUT_SRC_MISC1 }, { SDL_GAMEPAD_BUTTON_TOUCHPAD, INPUT_SRC_TOUCHPAD },
        { SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, INPUT_SRC_PADDLE1 }, { SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, INPUT_SRC_PADDLE2 },
        { SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, INPUT_SRC_PADDLE3 }, { SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, INPUT_SRC_PADDLE4 },
    };
    size_t i;
    memset(r, 0, sizeof(*r));
    /* Take the watched edges and the held state as one SDL snapshot. A
     * normal held button must not be replayed on its release. */
    SDL_LockJoysticks();
    const uint32_t edges = take_buttons(id);
    for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
        if ((edges & (UINT32_C(1) << buttons[i].button)) ||
            SDL_GetGamepadButton(gp, buttons[i].button)) r->src[buttons[i].src] = 32767;
    {
        int lt = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
        int rt = SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        r->src[INPUT_SRC_LEFT_TRIGGER]  = (int16_t)(lt < 0 ? 0 : lt);
        r->src[INPUT_SRC_RIGHT_TRIGGER] = (int16_t)(rt < 0 ? 0 : rt);
    }
    /* SDL's Y axes point down; the Xbox's point up. */
    r->lx = clamp_axis(SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTX));
    r->ly = clamp_axis(-1 - SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFTY));
    r->rx = clamp_axis(SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTX));
    r->ry = clamp_axis(-1 - SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHTY));
    SDL_UnlockJoysticks();
    raw_directions(r);
}
#endif

#ifdef XBOXRECOMP_HAVE_SDL3
/* ---- virtual pads (tests) ---------------------------------------------------- */

static SDL_JoystickID g_virtual_ids[SLOTS];
static SDL_Joystick *g_virtual_joys[SLOTS];
static int g_virtual_count;

static bool SDLCALL virtual_rumble(void *userdata, Uint16 low, Uint16 high)
{
    static int logged;
    if (logged++ < 80)
        fprintf(stderr, "[INPUT] virtual pad %d rumble: %u %u\n", (int)(intptr_t)userdata + 1,
                (unsigned)low, (unsigned)high);
    return true;
}

static void attach_virtual_pads(int n)
{
    int i;
    for (i = g_virtual_count; i < n && i < SLOTS; i++) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "Virtual test pad";
        desc.userdata = (void *)(intptr_t)i;
        desc.Rumble = virtual_rumble;
        desc.vendor_id = H.cfg.virtual_vendor[i];
        desc.product_id = H.cfg.virtual_product[i];
        g_virtual_ids[i] = SDL_AttachVirtualJoystick(&desc);
        g_virtual_joys[i] = g_virtual_ids[i] ? SDL_OpenJoystick(g_virtual_ids[i]) : NULL;
        /* SDL's default gamepad trigger mapping converts joystick[-32768,32767]
         * to trigger[0,32767]. A raw zero is half-pressed, not neutral. Set the
         * whole virtual axis state explicitly before the next SDL update.
         * Own diagnostic integration: djultra64. */
        if (g_virtual_joys[i]) {
            int axis;
            for (axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; axis++)
                SDL_SetJoystickVirtualAxis(g_virtual_joys[i], axis,
                    (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) ? -32768 : 0);
        }
        if (g_virtual_ids[i]) g_virtual_count++;
    }
}

static int is_virtual_id(SDL_JoystickID id)
{
    int i;
    for (i = 0; i < SLOTS; i++)
        if (g_virtual_ids[i] == id) return 1;
    return 0;
}

static SDL_Joystick *virtual_joystick(SDL_JoystickID id)
{
    int i;
    for (i = 0; i < SLOTS; i++)
        if (g_virtual_ids[i] == id) return g_virtual_joys[i];
    return NULL;
}
#endif

/* ---- slots and devices ---------------------------------------------------- */

static void log_line(const char *fmt, const char *a, int b)
{
    fprintf(stderr, fmt, a, b);
    fflush(stderr);
}

/* The slot and its output change together under H.cs. */
static void send_rumble(int slot, unsigned low, unsigned high, DWORD hold_ms);

static void cancel_slot_rumble(Slot *slot)
{
    slot->low = slot->high = 0;
    slot->hold_until = slot->buzz_until = 0;
    slot->cancel_rumble = 1;
}

static void release_slot(int index)
{
    Slot *slot = &H.slot[index];
    if (slot->device >= 0) ++H.port_revision[index];
    if (slot->applied_low || slot->applied_high) send_rumble(index, 0, 0, 0);
    memset(slot, 0, sizeof(*slot));
    slot->device = -1;
    memset(&H.frame[index], 0, sizeof H.frame[index]);
}

/* Give a new device the lowest slot the keyboard does not occupy. */
static void assign_device(int d)
{
    int s;
    for (s = 0; s < SLOTS; s++) {
        if (s == H.kb_slot || H.slot[s].device >= 0) continue;
        H.slot[s].device = d;
        H.dev[d].slot = s;
        log_line("[INPUT] %s is player %d\n", H.dev[d].name, s + 1);
        if (g_need_players) g_need_players(s + 1);
        if (H.cfg.rumble_on_connect && !H.dev[d].is_virtual)
            H.slot[s].buzz_until = GetTickCount64() + CONNECT_BUZZ_MS;
        return;
    }
    log_line("[INPUT] %s ignored: all four players have a device\n", H.dev[d].name, 0);
}

static int new_device(int backend, const char *name)
{
    int d;
    for (d = 0; d < MAX_DEVICES; d++) {
        if (H.dev[d].used) continue;
        memset(&H.dev[d], 0, sizeof(H.dev[d]));
        H.dev[d].used = 1;
        H.dev[d].backend = backend;
        H.dev[d].slot = -1;
        snprintf(H.dev[d].name, sizeof(H.dev[d].name), "%s", name ? name : "pad");
        return d;
    }
    return -1;
}

static void free_device(int d)
{
    if (H.dev[d].slot >= 0) {
        log_line("[INPUT] %s removed from player %d\n", H.dev[d].name, H.dev[d].slot + 1);
        release_slot(H.dev[d].slot);
    }
#ifdef XBOXRECOMP_HAVE_SDL3
    if (H.dev[d].gp) SDL_CloseGamepad(H.dev[d].gp);
#endif
    memset(&H.dev[d], 0, sizeof(H.dev[d]));
}

static void plan_slots(int pads)
{
    int k = H.cfg.keyboard, n;
    H.kb_slot = -1;
    H.kb_merge = 0;
    if (k == INPUT_HOST_KEYBOARD_MERGE) {
        H.kb_merge = 1;
    } else if (k == INPUT_HOST_KEYBOARD_AUTO) {
        if (pads >= SLOTS) H.kb_merge = 1;
        else H.kb_slot = pads;
    } else if (k >= INPUT_HOST_KEYBOARD_SLOT1 && k <= INPUT_HOST_KEYBOARD_SLOT4) {
        H.kb_slot = k - INPUT_HOST_KEYBOARD_SLOT1;
    }
    n = pads + (H.kb_slot >= 0 ? 1 : 0);
    if (H.kb_slot >= 0 && H.kb_slot + 1 > n) n = H.kb_slot + 1;
    if (n < H.cfg.players) n = H.cfg.players;
    if (n < 1) n = 1;
    if (n > SLOTS) n = SLOTS;
    H.players = n;
}

#ifdef XBOXRECOMP_HAVE_SDL3
/* Steam Input (the Steam Deck's game mode, and any pad Steam owns) shows SDL two
 * pads for one controller: the physical device and the "Steam Virtual Gamepad"
 * Steam builds from it. Both report every press, so each would be a player and
 * the title would see each press twice. The virtual pad is the one Steam wants
 * games to read, so a physical Valve pad is ignored while one exists. */
#define VALVE_VENDOR 0x28de

static int is_steam_virtual(SDL_JoystickID id)
{
    const char *n = SDL_GetGamepadNameForID(id);
    return n && strncmp(n, "Steam Virtual Gamepad", 21) == 0;
}

static int steam_virtual_present(void)
{
    int count = 0, i, found = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (i = 0; ids && i < count && !found; i++) found = is_steam_virtual(ids[i]);
    SDL_free(ids);
    return found;
}

static int is_steam_duplicate(SDL_JoystickID id)
{
    return SDL_GetGamepadVendorForID(id) == VALVE_VENDOR && !is_steam_virtual(id) &&
           steam_virtual_present();
}

static int open_sdl_gamepad(SDL_JoystickID id);

/* A controller can be enumerated before its input endpoint is ready,
 * especially on a wireless reconnect. SDL sends no second added event
 * when the same endpoint becomes usable. Retry on the reader thread. */
static SDL_Gamepad *try_sdl_gamepad(SDL_JoystickID id)
{
    static unsigned failures;
    SDL_Gamepad *pad = SDL_OpenGamepad(id);
    if (!pad) {
        if (++failures <= 2 || failures % 120 == 0)
            log_line("[INPUT] could not open pad, will retry: %s\n", SDL_GetError(), 0);
    } else failures = 0;
    return pad;
}

/* Reconcile the connected IDs after a burst of hotplug events. Drop
 * disconnected devices before admitting replacements. Close a physical pad
 * Steam duplicates, open one a departed virtual pad was hiding, and move a
 * Steam pad up to the lowest free
 * player. Other pads are not renumbered: a player's pad does not change under
 * them when someone else's is unplugged. */
static int reconcile_gamepads(void)
{
    int d, s, count = 0, i;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (!ids) return 0;
    EnterCriticalSection(&H.cs);
    for (d = 0; d < MAX_DEVICES; d++) {
        if (!H.dev[d].used || H.dev[d].backend != 1) continue;
        for (i = 0; i < count; i++) if (ids[i] == H.dev[d].id) break;
        if (i == count) {
            free_device(d);
        } else if (!H.dev[d].is_virtual && is_steam_duplicate(H.dev[d].id)) {
            log_line("[INPUT] %s ignored: Steam's virtual gamepad stands for it\n", H.dev[d].name, 0);
            free_device(d);
        }
    }
    int no_pads = H.cfg.no_pads, ready = 1;
    LeaveCriticalSection(&H.cs);
    for (i = 0; i < count; i++)
        if ((!no_pads || is_virtual_id(ids[i])) && !open_sdl_gamepad(ids[i])) ready = 0;
    SDL_free(ids);
    EnterCriticalSection(&H.cs);
    for (d = 0; d < MAX_DEVICES; d++) {
        if (!H.dev[d].used || H.dev[d].slot < 0) continue;
        /* Only a Steam pad moves up. Any other pad keeps the player it was given. */
        if (H.dev[d].backend != 1 || SDL_GetGamepadVendorForID(H.dev[d].id) != VALVE_VENDOR) continue;
        for (s = 0; s < H.dev[d].slot; s++) {
            if (s == H.kb_slot || H.slot[s].device >= 0) continue;
            release_slot(H.dev[d].slot);
            H.slot[s].device = d;
            H.dev[d].slot = s;
            log_line("[INPUT] %s is player %d\n", H.dev[d].name, s + 1);
            break;
        }
    }
    LeaveCriticalSection(&H.cs);
    return ready;
}

static void describe_device(Device *d);

/* Tells a support log which hardware or virtual pad this is. Log only. */
static void log_gamepad(SDL_Gamepad *gp)
{
    const char *name = SDL_GetGamepadName(gp);
    fprintf(stderr, "[INPUT] Gamepad %s: vendor=%04x product=%04x steam_handle=%llx\n",
            name ? name : "unknown", SDL_GetGamepadVendor(gp), SDL_GetGamepadProduct(gp),
            (unsigned long long)SDL_GetGamepadSteamHandle(gp));
}

static int open_sdl_gamepad(SDL_JoystickID id)
{
    SDL_Gamepad *gp;
    int d, i;
    for (i = 0; i < MAX_DEVICES; i++)
        if (H.dev[i].used && H.dev[i].backend == 1 && H.dev[i].id == id) return 1;
    if (is_steam_duplicate(id)) return 1;
    gp = try_sdl_gamepad(id);
    if (!gp) return 0;
    d = new_device(1, SDL_GetGamepadName(gp));
    if (d < 0) { SDL_CloseGamepad(gp); return 1; }
    H.dev[d].gp = gp;
    H.dev[d].id = id;
    H.dev[d].is_virtual = is_virtual_id(id);
    H.dev[d].vjoy = virtual_joystick(id);
    describe_device(&H.dev[d]);
    log_gamepad(gp);
    EnterCriticalSection(&H.cs);
    assign_device(d);
    LeaveCriticalSection(&H.cs);
    return 1;
}
#endif

/* Metadata follows activity, not connection or the name of a virtual Xbox
 * report. Physical positions remain unchanged for every controller family. */
static int device_family(Device *d)
{
#ifdef XBOXRECOMP_HAVE_SDL3
    if (d->backend == 1 && d->gp) {
        switch (SDL_GetGamepadType(d->gp)) {
        case SDL_GAMEPAD_TYPE_XBOX360: case SDL_GAMEPAD_TYPE_XBOXONE:
            return INPUT_FAMILY_XBOX;
        case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5:
            return INPUT_FAMILY_PLAYSTATION;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return INPUT_FAMILY_NINTENDO;
        default: return INPUT_FAMILY_UNKNOWN;
        }
    }
#endif
    return d->backend == 2 ? INPUT_FAMILY_XBOX : INPUT_FAMILY_UNKNOWN;
}

/* What a device's prompts show. A test pad SDL cannot type is an Xbox pad;
 * where SDL knows a face button's label, it wins. Positions never move. */
static void describe_device(Device *d)
{
    uint8_t labels[4];
    int family = device_family(d);
    if (family == INPUT_FAMILY_UNKNOWN && d->is_virtual) family = INPUT_FAMILY_XBOX;
    for (unsigned p = 0; p < 4; p++) {
        labels[p] = (uint8_t)input_family_face_label(family, p);
#ifdef XBOXRECOMP_HAVE_SDL3
        if (d->backend == 1 && d->gp) {
            /* SDL's public labels enumerate UNKNOWN,A,B,X,Y and PS shapes in
             * the same order; translate explicitly rather than aliasing ABI. */
            switch (SDL_GetGamepadButtonLabel(d->gp, (SDL_GamepadButton)p)) {
            case SDL_GAMEPAD_BUTTON_LABEL_A: labels[p] = INPUT_LABEL_A; break;
            case SDL_GAMEPAD_BUTTON_LABEL_B: labels[p] = INPUT_LABEL_B; break;
            case SDL_GAMEPAD_BUTTON_LABEL_X: labels[p] = INPUT_LABEL_X; break;
            case SDL_GAMEPAD_BUTTON_LABEL_Y: labels[p] = INPUT_LABEL_Y; break;
            case SDL_GAMEPAD_BUTTON_LABEL_CROSS: labels[p] = INPUT_LABEL_CROSS; break;
            case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: labels[p] = INPUT_LABEL_CIRCLE; break;
            case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: labels[p] = INPUT_LABEL_SQUARE; break;
            case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: labels[p] = INPUT_LABEL_TRIANGLE; break;
            default: break;
            }
        }
#endif
    }
#ifdef XBOXRECOMP_HAVE_SDL3
    /* Linux xpad and some wireless receivers expose a "standard" SDL
     * type. Infer the layout from all four labels in physical order.
     * Never turn a name, a single button or a vendor into a remap. */
    if (family == INPUT_FAMILY_UNKNOWN && d->gp &&
        SDL_GetGamepadType(d->gp) == SDL_GAMEPAD_TYPE_STANDARD) {
        static const int families[] = {
            INPUT_FAMILY_XBOX, INPUT_FAMILY_PLAYSTATION, INPUT_FAMILY_NINTENDO
        };
        for (unsigned f = 0; f < sizeof families / sizeof families[0]; ++f) {
            unsigned p = 0;
            while (p < 4 && labels[p] == input_family_face_label(families[f], p)) ++p;
            if (p == 4) { family = families[f]; break; }
        }
    }
    if (H.status_log && d->gp && d->slot < 0)
        fprintf(stderr,"[INPUT-STATUS] SDL type=%d family=%d Start=%d south=%d\n",
                (int)SDL_GetGamepadType(d->gp), family,
                SDL_GamepadHasButton(d->gp, SDL_GAMEPAD_BUTTON_START),
                SDL_GamepadHasButton(d->gp, SDL_GAMEPAD_BUTTON_SOUTH));
#endif
    EnterCriticalSection(&H.cs);
    d->family = family;
    memcpy(d->face_label, labels, sizeof(labels));
    LeaveCriticalSection(&H.cs);
}

/* Virtual pads stand in for a player only in an isolated test run; in ordinary
 * or mixed sessions they never replace human prompts.
 * Own diagnostic integration: djultra64. */
static int sets_prompts(const Device *d)
{
    return !d->is_virtual || (H.cfg.no_pads && H.cfg.virtual_pads > 0);
}

/* A button from half way down; a trigger from the player's threshold (at least 5%). */
static int source_down(const InputRaw *raw, unsigned source, const InputPadMap *map)
{
    int threshold = (source == INPUT_SRC_LEFT_TRIGGER || source == INPUT_SRC_RIGHT_TRIGGER)
                  ? (map->trigger_threshold < 5 ? 5 : map->trigger_threshold) * 32767 / 100
                  : 16383;
    return raw->src[source] > threshold;
}

/* A button already down when the pad starts being read -- at start, when it
 * connects, when the window gets the focus back -- was not pressed for the
 * title, so it reads as up until it is let go. SDL ignores presses made while
 * another window has the focus, so a held button can show up a moment late;
 * hence the grace period. The analog sticks are read as they are.
 * Own work: djultra64. */
static void withhold_held(Device *d, InputRaw *raw, const InputPadMap *map, ULONGLONG now)
{
    if (!d->reading) {
        d->reading = 1;
        d->settle_until = now + SETTLE_MS;
        d->withheld = 0;
    }
    for (unsigned i = 1; i < INPUT_SRC_COUNT; i++) {
        uint64_t bit = UINT64_C(1) << i;
        if (!source_down(raw, i, map)) d->withheld &= ~bit;
        else if (now < d->settle_until) d->withheld |= bit;
        if (d->withheld & bit) raw->src[i] = 0;
    }
}

static void device_activity(Device *d, const InputRaw *raw, const InputPadMap *map)
{
    uint64_t buttons = 0;
    int16_t lx,ly,rx,ry;
    for (unsigned i=1;i<INPUT_SRC_LSTICK_UP;i++)
        if (source_down(raw, i, map)) buttons |= UINT64_C(1)<<i;
    input_apply_stick(raw->lx,raw->ly,map->deadzone_left,&lx,&ly);
    input_apply_stick(raw->rx,raw->ry,map->deadzone_right,&rx,&ry);
    int moved = ((lx||ly) && (abs(lx-d->activity_lx)+abs(ly-d->activity_ly)>=4096)) ||
                ((rx||ry) && (abs(rx-d->activity_rx)+abs(ry-d->activity_ry)>=4096));
    int pressed = (buttons & ~d->activity_buttons)!=0;
    if (pressed && H.status_log && !d->reported_input) {
        d->reported_input = 1;
        fprintf(stderr,"[INPUT-STATUS] first focused pad button P%d\n",d->slot+1);
    }
    d->activity_buttons=buttons;
    if (moved || !(lx||ly)) {d->activity_lx=lx;d->activity_ly=ly;}
    if (moved || !(rx||ry)) {d->activity_rx=rx;d->activity_ry=ry;}
    /* Isolated virtual-pad reviews must exercise host UI navigation too. */
    if ((!pressed && !moved) || !sets_prompts(d)) return;
    describe_device(d); /* Steam can retype a pad while it is in use. */
    InputDeviceIdentity id={0};
    id.kind=INPUT_DEVICE_PAD; id.slot=d->slot;
    id.family=id.detected_family=d->family;
    memcpy(id.face_label,d->face_label,sizeof(id.face_label));
    id.instance_id=d->xi_index;
#ifdef XBOXRECOMP_HAVE_SDL3
    if (d->backend==1) id.instance_id=d->id;
#endif
    snprintf(id.name,sizeof(id.name),"%s",d->name);
    EnterCriticalSection(&H.cs);
    id.generation=H.identity.generation+1;
    H.identity=id;
    LeaveCriticalSection(&H.cs);
}

/* ---- the reader thread ----------------------------------------------------- */

static void apply_rumble(int s, int focused, const InputHostConfig *cfg)
{
    Slot *sl = &H.slot[s];
    unsigned low = 0, high = 0, pct = (unsigned)cfg->rumble_percent;
    ULONGLONG now = GetTickCount64();
    DWORD hold_ms;
    if (sl->device < 0) return;
    if (sl->cancel_rumble) {
        if (sl->applied_low || sl->applied_high) send_rumble(s, 0, 0, 0);
        sl->applied_low = sl->applied_high = 0;
        sl->cancel_rumble = 0;
    }
    if (focused && pct > 0) {
        unsigned floor_v = 65535u * (unsigned)cfg->rumble_floor / 100u;
        low = sl->low;
        high = sl->high;
        /* The title's pulses are brief and often faint; a modern pad's motors
         * need a stronger, longer push than the console's to be felt. */
        if (low && low < floor_v) low = floor_v;
        if (high && high < floor_v) high = floor_v;
        if (now < sl->buzz_until) {
            low = 65535u;
            high = 49152u;
        }
        low = low * pct / 100u;
        high = high * pct / 100u;
        /* Let a pulse finish its minimum length before it is cut short. */
        if (!(low | high) && (sl->applied_low | sl->applied_high) && now < sl->hold_until) {
            low = sl->applied_low;
            high = sl->applied_high;
        }
    }
    if (low == sl->applied_low && high == sl->applied_high &&
        (!(low | high) || now - sl->applied_at < RUMBLE_REFRESH_MS))
        return;
    if ((low | high) && (low != sl->applied_low || high != sl->applied_high))
        sl->hold_until = now + (ULONGLONG)(cfg->rumble_min_ms > 0 ? cfg->rumble_min_ms : 0);
    sl->applied_low = (WORD)low;
    sl->applied_high = (WORD)high;
    sl->applied_at = now;
    hold_ms = RUMBLE_HOLD_MS;
    if ((DWORD)cfg->rumble_min_ms + 100 > hold_ms) hold_ms = (DWORD)cfg->rumble_min_ms + 100;
    send_rumble(s, low, high, (low | high) ? hold_ms : 0);
}

/* The reader thread owns the native handle and holds H.cs. */
static void send_rumble(int s, unsigned low, unsigned high, DWORD hold_ms)
{
    Device *dv = &H.dev[H.slot[s].device];
#ifdef XBOXRECOMP_HAVE_SDL3
    if (dv->backend == 1 && dv->gp) {
        static int logged;
        bool ok = SDL_RumbleGamepad(dv->gp, (Uint16)low, (Uint16)high, hold_ms);
        if ((low | high) && logged < 12) {
            logged++;
            fprintf(stderr, "[INPUT] rumble %u %u on player %d (%s): %s%s\n", low, high,
                    s + 1, dv->name, ok ? "sent" : "FAILED ", ok ? "" : SDL_GetError());
            fflush(stderr);
        }
        return;
    }
#endif
#if defined(_WIN32)
    if (dv->backend == 2) {
        XINPUT_VIBRATION v;
        v.wLeftMotorSpeed = (WORD)low;
        v.wRightMotorSpeed = (WORD)high;
        XInputSetState(dv->xi_index, &v);
    }
#endif
}

static void to_state(const InputPad *p, XBOX_INPUT_STATE *out, DWORD packet)
{
    memset(out, 0, sizeof(*out));
    out->dwPacketNumber = packet;
    out->Gamepad.wButtons = (WORD)(p->buttons & 0xFF);
    memcpy(out->Gamepad.bAnalogButtons, p->analog, 8);
    out->Gamepad.sThumbLX = p->lx;
    out->Gamepad.sThumbLY = p->ly;
    out->Gamepad.sThumbRX = p->rx;
    out->Gamepad.sThumbRY = p->ry;
}

static void poll_once(void)
{
    InputPad next[SLOTS];
    InputPad pads[SLOTS];
    InputRaw raws[SLOTS];
    uint8_t keys[INPUT_KEY_COUNT];
    InputHostConfig cfg;
    ULONGLONG now = GetTickCount64();
    int focused, ui;
    unsigned frame_epoch, focus_epoch;
    int s, live;

    EnterCriticalSection(&H.cs);
    cfg = H.cfg;
    focused = InterlockedCompareExchange(&H.focused, 0, 0);
    ui = InterlockedCompareExchange(&H.ui_active, 0, 0);
    frame_epoch = H.frame_epoch;
    focus_epoch = H.focus_epoch;
    memcpy(keys, H.key, sizeof(keys));
    for (s = 0; s < INPUT_CONTROL_COUNT; s++)
        if (H.script_held[s] && cfg.keys.count[s]) keys[cfg.keys.key[s][0]] = 1;
    LeaveCriticalSection(&H.cs);
    live = focused || cfg.ignore_focus;
    keys[INPUT_KEY_WHEEL_UP] = now < H.wheel_until[0];
    keys[INPUT_KEY_WHEEL_DOWN] = now < H.wheel_until[1];

    memset(next, 0, sizeof(next));
    memset(raws, 0, sizeof(raws));
    for (s = 0; s < SLOTS; s++) {
        InputRaw raw;
        Device *dv;
        int have = 0;
        if (H.slot[s].device < 0) continue;
        dv = &H.dev[H.slot[s].device];
#ifdef XBOXRECOMP_HAVE_SDL3
        if (dv->backend == 1 && dv->gp) { read_sdl(dv->gp, dv->id, &raw); have = 1; }
#endif
#if defined(_WIN32)
        if (dv->backend == 2) have = read_xinput(dv->xi_index, &raw);
#endif
        if (have && live) {
            if (dv->focus_epoch != focus_epoch) {
                dv->focus_epoch = focus_epoch;
                dv->reading = 0;
            }
            withhold_held(dv,&raw,&cfg.padmap,now);
            device_activity(dv,&raw,&cfg.padmap);
            raws[s] = raw;
            if (!ui) input_pad_map(&cfg.padmap, &raw, &next[s]);
        } else {
            dv->reading = 0;
        }
    }
    memcpy(pads, next, sizeof pads);
    if (live && !ui) {
        InputPad kp;
        if (H.kb_slot >= 0 || H.kb_merge) {
            input_keys_resolve(&cfg.keys, keys, &kp);
            if (H.kb_slot >= 0) next[H.kb_slot] = kp;
            else input_pad_merge(&next[0], &kp);
        }
    }

    EnterCriticalSection(&H.cs);
    if (H.frame_epoch != frame_epoch) {
        LeaveCriticalSection(&H.cs);
        return;
    }
    for (s = 0; s < SLOTS; s++) {
        publish_pad(&H.frame[s], &pads[s]);
        if (memcmp(&next[s], &H.last[s], sizeof(InputPad)) != 0) {
            H.last[s] = next[s];
            H.packet[s]++;
        }
        H.out[s] = next[s];
        H.raw[s] = raws[s];
    }
    for (s = 0; s < SLOTS; s++)
        apply_rumble(s, H.focused && (!H.ui_active || now < H.slot[s].buzz_until), &H.cfg);
    LeaveCriticalSection(&H.cs);
}

#ifdef XBOXRECOMP_HAVE_SDL3
/* Only the main thread pumps SDL's window queue. Its event loop can drain
 * the pad events too. The watch can run on either thread and only wakes
 * the reader, which reconciles all current device IDs at once. */
static SDL_AtomicInt pads_changed;
static int watching_pads;
static ULONGLONG next_pad_scan;

static bool SDLCALL pad_watch(void *user, SDL_Event *e)
{
    (void)user;
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        remember_button(e->gbutton.which, e->gbutton.button);
    if (e->type == SDL_EVENT_GAMEPAD_REMOVED || e->type == SDL_EVENT_GAMEPAD_REMAPPED)
        (void)take_buttons(e->gdevice.which);
    if (e->type == SDL_EVENT_GAMEPAD_ADDED || e->type == SDL_EVENT_GAMEPAD_REMOVED ||
        e->type == SDL_EVENT_GAMEPAD_REMAPPED)
        SDL_SetAtomicInt(&pads_changed, 1);
    return true;
}
#endif

static void hotplug_once(void)
{
#ifdef XBOXRECOMP_HAVE_SDL3
    if (H.sdl) {
        SDL_Event drop[16];
        SDL_UpdateGamepads();
        while (SDL_PeepEvents(drop, 16, SDL_GETEVENT, SDL_EVENT_JOYSTICK_AXIS_MOTION,
                              SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED) > 0)
            ;
        if (SDL_SetAtomicInt(&pads_changed, 0) ||
            (next_pad_scan && GetTickCount64() >= next_pad_scan)) {
            int ok = reconcile_gamepads();
            next_pad_scan = ok && watching_pads ? 0 : GetTickCount64() + 500;
        }
        return;
    }
#endif
#if defined(_WIN32)
    {
    int d;
    static ULONGLONG xi_scan;
    ULONGLONG now = GetTickCount64();
    if (H.cfg.no_pads || now - xi_scan < 1000) return;
    xi_scan = now;
    for (d = 0; d < XUSER_MAX_COUNT; d++) {
        InputRaw raw;
        int i, known = -1;
        for (i = 0; i < MAX_DEVICES; i++)
            if (H.dev[i].used && H.dev[i].backend == 2 && H.dev[i].xi_index == (DWORD)d) known = i;
        if (read_xinput((DWORD)d, &raw)) {
            if (known < 0) {
                char name[32];
                snprintf(name, sizeof(name), "XInput pad %d", d + 1);
                known = new_device(2, name);
                if (known >= 0) {
                    H.dev[known].xi_index = (DWORD)d;
                    describe_device(&H.dev[known]);
                    EnterCriticalSection(&H.cs);
                    assign_device(known);
                    LeaveCriticalSection(&H.cs);
                }
            }
        } else if (known >= 0) {
            EnterCriticalSection(&H.cs);
            free_device(known);
            LeaveCriticalSection(&H.cs);
        }
    }
    }
#endif
}

static DWORD WINAPI reader_thread(LPVOID unused)
{
    int d, i;
    (void)unused;
    timeBeginPeriod(1);

#ifdef XBOXRECOMP_HAVE_SDL3
    if (H.cfg.use_sdl && (!H.cfg.no_pads || H.cfg.virtual_pads)) {
        /* SDL's default, and RecompLauncher's rule: other windows keep the
         * pads (its overlay uses them). A test that ignores focus needs them. */
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, H.cfg.ignore_focus ? "1" : "0");
        if (SDL_Init(SDL_INIT_GAMEPAD)) {
            H.sdl = 1;
            SDL_SetAtomicInt(&pads_changed, 0);
            watching_pads = SDL_AddEventWatch(pad_watch, NULL);
            next_pad_scan = watching_pads ? 0 : GetTickCount64() + 500;
            attach_virtual_pads(H.cfg.virtual_pads);
        } else {
            log_line("[INPUT] SDL gamepads unavailable (%s); using XInput\n", SDL_GetError(), 0);
        }
    }
    if (H.sdl) {
        /* Pads can take a moment to appear; wait until the count holds still. */
        int stable = 0, last = -1, waited;
        SDL_JoystickID *ids = NULL;
        int count = 0;
        for (waited = 0; waited < 400 && stable < 100; waited += 25) {
            SDL_UpdateGamepads();
            ids = SDL_GetGamepads(&count);
            SDL_free(ids);
            stable = count == last ? stable + 25 : 0;
            last = count;
            if (count > 0 && stable >= 100) break;
            SDL_Delay(25);
        }
        ids = SDL_GetGamepads(&count);
        if (!ids) next_pad_scan = GetTickCount64() + 500;
        for (i = 0; ids && i < count && i < MAX_DEVICES; i++) {
            SDL_Gamepad *gp;
            if (H.cfg.no_pads && !is_virtual_id(ids[i])) continue;
            if (is_steam_duplicate(ids[i])) {
                fprintf(stderr, "[INPUT] %s ignored: Steam's virtual gamepad stands for it\n",
                        SDL_GetGamepadNameForID(ids[i]));
                continue;
            }
            gp = try_sdl_gamepad(ids[i]);
            if (!gp) {
                next_pad_scan = GetTickCount64() + 500;
                continue;
            }
            d = new_device(1, SDL_GetGamepadName(gp));
            if (d < 0) { SDL_CloseGamepad(gp); continue; }
            H.dev[d].gp = gp;
            H.dev[d].id = ids[i];
            H.dev[d].is_virtual = is_virtual_id(ids[i]);
            H.dev[d].vjoy = virtual_joystick(ids[i]);
            describe_device(&H.dev[d]);
            log_gamepad(gp);
            H.found++;
        }
        SDL_free(ids);
    }
#endif
#if defined(_WIN32)
    if (!H.sdl && !H.cfg.no_pads) {
        for (i = 0; i < XUSER_MAX_COUNT; i++) {
            InputRaw raw;
            if (read_xinput((DWORD)i, &raw)) {
                char name[32];
                snprintf(name, sizeof(name), "XInput pad %d", i + 1);
                d = new_device(2, name);
                if (d >= 0) { H.dev[d].xi_index = (DWORD)i; describe_device(&H.dev[d]); H.found++; }
            }
        }
    }
#endif

    EnterCriticalSection(&H.cs);
    plan_slots(H.found > SLOTS ? SLOTS : H.found);
    for (d = 0; d < MAX_DEVICES; d++)
        if (H.dev[d].used) assign_device(d);
    LeaveCriticalSection(&H.cs);
    fprintf(stderr, "[INPUT] %d pad(s) found (%s); keyboard %s; %d player(s)\n", H.found,
            H.sdl ? "SDL" : "XInput",
            H.kb_slot >= 0 ? "its own player" : H.kb_merge ? "merged into player 1" : "off",
            H.players);
    if (H.kb_slot >= 0) fprintf(stderr, "[INPUT] keyboard and mouse are player %d\n", H.kb_slot + 1);
    fflush(stderr);
    SetEvent(H.ready);

    {
        ULONGLONG started = GetTickCount64();
        int late_done = 0;
        while (WaitForSingleObject(H.stop, POLL_MS) == WAIT_TIMEOUT) {
#ifdef XBOXRECOMP_HAVE_SDL3
            /* Test hook: one more virtual pad arrives while the game runs. */
            if (H.sdl && H.cfg.virtual_late_ms && !late_done &&
                GetTickCount64() - started >= (ULONGLONG)H.cfg.virtual_late_ms) {
                late_done = 1;
                attach_virtual_pads(g_virtual_count + 1);
                fprintf(stderr, "[INPUT] a virtual pad was plugged in\n");
                fflush(stderr);
            }
#else
            (void)started; (void)late_done;
#endif
#ifdef XBOXRECOMP_HAVE_SDL3
            if (H.sdl && H.cfg.virtual_chord_ms && g_virtual_joys[0]) {
                ULONGLONG t = GetTickCount64() - started;
                ULONGLONG c = (ULONGLONG)H.cfg.virtual_chord_ms;
                bool clicks = t >= c && t < c + 1800;
                bool east = t >= c + 3500 && t < c + 3800;
                SDL_SetJoystickVirtualButton(g_virtual_joys[0], SDL_GAMEPAD_BUTTON_LEFT_STICK, clicks);
                SDL_SetJoystickVirtualButton(g_virtual_joys[0], SDL_GAMEPAD_BUTTON_RIGHT_STICK, clicks);
                SDL_SetJoystickVirtualButton(g_virtual_joys[0], SDL_GAMEPAD_BUTTON_EAST, east);
            }
#endif
            hotplug_once();
            poll_once();
        }
    }

    /* free_device stops each motor before giving up its native handle. */
    EnterCriticalSection(&H.cs);
    for (d = 0; d < MAX_DEVICES; d++)
        if (H.dev[d].used) free_device(d);
    LeaveCriticalSection(&H.cs);
#ifdef XBOXRECOMP_HAVE_SDL3
    if (H.sdl) {
        for (i = 0; i < SLOTS; i++) {
            if (g_virtual_joys[i]) SDL_CloseJoystick(g_virtual_joys[i]);
            if (g_virtual_ids[i]) SDL_DetachVirtualJoystick(g_virtual_ids[i]);
            g_virtual_joys[i] = NULL;
            g_virtual_ids[i] = 0;
        }
        g_virtual_count = 0;
        if (watching_pads) SDL_RemoveEventWatch(pad_watch, NULL);
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
#endif
    timeEndPeriod(1);
    return 0;
}

/* ---- the public interface ---------------------------------------------------- */

int xbox_HostInputStart(const InputHostConfig *cfg)
{
    static int cs_ready;
    int i;
    if (H.running) return H.found;
    if (!cs_ready) { InitializeCriticalSection(&H.cs); cs_ready = 1; }
    EnterCriticalSection(&H.cs);
    memset(H.dev, 0, sizeof(H.dev));
    memset(H.slot, 0, sizeof(H.slot));
    memset(H.out, 0, sizeof(H.out));
    memset(H.frame, 0, sizeof H.frame);
    memset(H.key_pressed, 0, sizeof H.key_pressed);
    memset(H.last, 0, sizeof(H.last));
    memset(H.packet, 0, sizeof(H.packet));
    memset(H.key, 0, sizeof(H.key));
    memset(H.script_held, 0, sizeof(H.script_held));
    memset(&H.identity,0,sizeof(H.identity));
    H.prompt_family=INPUT_FAMILY_AUTO;
    H.wheel_until[0] = H.wheel_until[1] = 0;
    for (i = 0; i < SLOTS; i++) H.slot[i].device = -1;
    H.found = 0;
    H.sdl = 0;
#ifdef XBOXRECOMP_HAVE_SDL3
    forget_buttons();
#endif
    const char *status_log = getenv("TOPSPIN_INPUT_STATUS");
    H.status_log = status_log && !strcmp(status_log, "1");
    H.status_focus = H.status_reads = H.status_buttons = 0;
    if (H.status_log)
        fprintf(stderr,"[INPUT-STATUS] initial focus=%d\n", !cfg->start_unfocused);
    H.ui_active = 0;
    H.cfg = *cfg;
    LeaveCriticalSection(&H.cs);
    InterlockedExchange(&H.focused, cfg->start_unfocused ? 0 : 1);
    H.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    H.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    H.thread = H.ready && H.stop ? CreateThread(NULL, 0, reader_thread, NULL, 0, NULL) : NULL;
    if (!H.thread) return 0;
    H.running = 1;
    WaitForSingleObject(H.ready, 10000);
    return H.found;
}

void xbox_HostInputStop(void)
{
    if (!H.running) return;
    H.running = 0;
    SetEvent(H.stop);
    WaitForSingleObject(H.thread, 5000);
    CloseHandle(H.thread);
    CloseHandle(H.ready);
    CloseHandle(H.stop);
    H.thread = H.ready = H.stop = NULL;
}

int xbox_HostInputActive(void) { return H.running; }
int xbox_HostInputUsesSdl(void) { return H.running && H.sdl; }

void xbox_HostInputConfigure(const InputHostConfig *cfg)
{
    if (!H.running) return;
    EnterCriticalSection(&H.cs);
    /* The layout fixed at start stays. */
    {
        int kb = H.cfg.keyboard, players = H.cfg.players;
        H.cfg = *cfg;
        H.cfg.keyboard = kb;
        H.cfg.players = players;
        clear_frame_inputs();
    }
    LeaveCriticalSection(&H.cs);
}

int xbox_HostInputSlotIsVirtual(int slot)
{
    int v = 0;
    if (!H.running || slot < 0 || slot >= SLOTS) return 0;
    EnterCriticalSection(&H.cs);
    if (H.slot[slot].device >= 0) v = H.dev[H.slot[slot].device].is_virtual;
    LeaveCriticalSection(&H.cs);
    return v;
}

void xbox_HostInputScriptVirtual(int slot, const uint8_t *held)
{
#ifdef XBOXRECOMP_HAVE_SDL3
    /* Control order: d-pad, start, back, thumbs, A B X Y Black White, triggers,
     * then the sticks' four directions each. */
    static const int buttons[16] = {
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK,
        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
        SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
        SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        -1, -1 };
    SDL_Joystick *joy = NULL;
    int c, v;
    if (!H.running || slot < 0 || slot >= SLOTS || !held) return;
    EnterCriticalSection(&H.cs);
    if (H.slot[slot].device >= 0) joy = H.dev[H.slot[slot].device].vjoy;
    LeaveCriticalSection(&H.cs);
    if (!joy) return;
    for (c = 0; c < 16; c++)
        if (buttons[c] >= 0) SDL_SetJoystickVirtualButton(joy, buttons[c], held[c] != 0);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, held[INPUT_LEFT_TRIGGER] ? 32767 : -32768);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, held[INPUT_RIGHT_TRIGGER] ? 32767 : -32768);
    /* SDL's Y axes point down. */
    v = (held[INPUT_LSTICK_RIGHT] ? 32767 : 0) - (held[INPUT_LSTICK_LEFT] ? 32767 : 0);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFTX, (Sint16)v);
    v = (held[INPUT_LSTICK_DOWN] ? 32767 : 0) - (held[INPUT_LSTICK_UP] ? 32767 : 0);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFTY, (Sint16)v);
    v = (held[INPUT_RSTICK_RIGHT] ? 32767 : 0) - (held[INPUT_RSTICK_LEFT] ? 32767 : 0);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHTX, (Sint16)v);
    v = (held[INPUT_RSTICK_DOWN] ? 32767 : 0) - (held[INPUT_RSTICK_UP] ? 32767 : 0);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_RIGHTY, (Sint16)v);
#else
    (void)slot; (void)held;
#endif
}

void xbox_HostInputSetUiActive(int active)
{
    if (!H.running) {
        InterlockedExchange(&H.ui_active, active ? 1 : 0);
        return;
    }
    EnterCriticalSection(&H.cs);
    if (InterlockedExchange(&H.ui_active, !!active) != !!active) {
        clear_frame_inputs();
        for (int s = 0; s < SLOTS; ++s) cancel_slot_rumble(&H.slot[s]);
    }
    LeaveCriticalSection(&H.cs);
}

void xbox_HostInputRumbleTest(int slot)
{
    if (!H.running || slot < 0 || slot >= SLOTS) return;
    EnterCriticalSection(&H.cs);
    if (H.focused && H.slot[slot].device >= 0)
        H.slot[slot].buzz_until = GetTickCount64() + 400;
    LeaveCriticalSection(&H.cs);
}

int xbox_HostInputUiActive(void) { return InterlockedCompareExchange(&H.ui_active, 0, 0); }

int xbox_HostInputRawPad(int slot, InputRaw *raw)
{
    int have = 0;
    if (raw) memset(raw, 0, sizeof(*raw));
    if (!H.running || slot < 0 || slot >= SLOTS || !raw) return 0;
    EnterCriticalSection(&H.cs);
    have = H.slot[slot].device >= 0;
    if (have) *raw = H.raw[slot];
    LeaveCriticalSection(&H.cs);
    return have;
}

void xbox_HostInputScriptControls(const uint8_t *held)
{
    if (!H.running || !held) return;
    EnterCriticalSection(&H.cs);
    memcpy(H.script_held, held, sizeof(H.script_held));
    LeaveCriticalSection(&H.cs);
}

int xbox_HostInputPlayerCount(void) { return H.players < 1 ? 1 : H.players; }
int xbox_HostInputKeyboardSlot(void) { return H.kb_slot; }

void xbox_HostInputKey(int code, int down)
{
    if (!H.running || code<0 || code>=INPUT_KEY_COUNT) return;
    EnterCriticalSection(&H.cs);
    if (down && !H.key[code] && (H.focused || H.cfg.ignore_focus)) {
        if (!H.ui_active) H.key_pressed[code] = 1;
        uint64_t generation=H.identity.generation+1;
        memset(&H.identity,0,sizeof(H.identity));
        H.identity.generation=generation;
        H.identity.kind=INPUT_DEVICE_KEYBOARD;
        H.identity.family=H.identity.detected_family=INPUT_FAMILY_KEYBOARD;
        H.identity.slot=H.kb_merge?0:H.kb_slot;
        snprintf(H.identity.name,sizeof(H.identity.name),"Keyboard");
    }
    H.key[code] = down && (H.focused || H.cfg.ignore_focus);
    LeaveCriticalSection(&H.cs);
}

static int is_pad_family(int family)
{
    return family==INPUT_FAMILY_XBOX || family==INPUT_FAMILY_PLAYSTATION || family==INPUT_FAMILY_NINTENDO;
}

/* Before any input, prompts still need a family: player 1's pad, else the
 * launcher's hint. Called with H.cs held. Own work: djultra64. */
static void prompts_before_input(InputDeviceIdentity *identity)
{
    const Device *d = NULL;
    for (int s = 0; s < SLOTS && !d; s++)
        if (H.slot[s].device >= 0 && sets_prompts(&H.dev[H.slot[s].device]))
            d = &H.dev[H.slot[s].device];
    if (d && d->family != INPUT_FAMILY_UNKNOWN) {
        identity->family = identity->detected_family = d->family;
        memcpy(identity->face_label, d->face_label, sizeof(identity->face_label));
    } else if (is_pad_family(H.cfg.default_family)) {
        identity->family = H.cfg.default_family;
        for (unsigned p = 0; p < 4; p++)
            identity->face_label[p] = (uint8_t)input_family_face_label(identity->family, p);
    }
}

int xbox_HostInputLastDevice(InputDeviceIdentity *identity)
{
    if (!identity) return 0;
    memset(identity,0,sizeof(*identity));
    if (!H.running) return 0;
    EnterCriticalSection(&H.cs);
    *identity=H.identity;
    if (identity->kind==INPUT_DEVICE_NONE) prompts_before_input(identity);
    if (identity->kind!=INPUT_DEVICE_KEYBOARD && H.prompt_family!=INPUT_FAMILY_AUTO) {
        identity->family=H.prompt_family;
        for(unsigned p=0;p<4;p++) identity->face_label[p]=(uint8_t)input_family_face_label(H.prompt_family,p);
    }
    LeaveCriticalSection(&H.cs);
    return identity->kind!=INPUT_DEVICE_NONE;
}

int xbox_HostInputSetPromptFamily(int family)
{
    if (family!=INPUT_FAMILY_AUTO && !is_pad_family(family)) return 0;
    if (!H.running) return 0;
    EnterCriticalSection(&H.cs);
    if (H.prompt_family!=family) {H.prompt_family=family;H.identity.generation++;}
    LeaveCriticalSection(&H.cs);
    return 1;
}

void xbox_HostInputWheel(int notches)
{
    if (notches > 0) H.wheel_until[0] = GetTickCount64() + 120;
    if (notches < 0) H.wheel_until[1] = GetTickCount64() + 120;
}

void xbox_HostInputFocus(int focused)
{
    if (!H.running) {
        InterlockedExchange(&H.focused, !!focused);
        return;
    }
    EnterCriticalSection(&H.cs);
    if (InterlockedExchange(&H.focused, !!focused) != !!focused) {
        if (H.status_log && H.status_focus++ < 24)
            fprintf(stderr,"[INPUT-STATUS] focus=%d\n", !!focused);
        if (!focused)
            for (int s = 0; s < SLOTS; ++s) cancel_slot_rumble(&H.slot[s]);
        if (!H.cfg.ignore_focus) {
            ++H.focus_epoch;
            clear_frame_inputs();
            if (!focused) {
                memset(H.out, 0, sizeof H.out);
                memset(H.key, 0, sizeof H.key);
                H.wheel_until[0] = H.wheel_until[1] = 0;
            }
        }
    }
    LeaveCriticalSection(&H.cs);
}

DWORD xbox_HostInputGetState(int slot, XBOX_INPUT_STATE *state)
{
    int present;
    if (!H.running || slot < 0 || slot >= SLOTS || !state) return ERROR_DEVICE_NOT_CONNECTED;
    EnterCriticalSection(&H.cs);
    present = H.slot[slot].device >= 0 || slot == H.kb_slot || (H.kb_merge && slot == 0);
    if (present) to_state(&H.out[slot], state, H.packet[slot]);
    LeaveCriticalSection(&H.cs);
    return present ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD xbox_HostInputConsumeFrame(int slot, XBOX_INPUT_STATE *state)
{
    if (!H.running || (unsigned)slot >= SLOTS || !state) return ERROR_DEVICE_NOT_CONNECTED;
    EnterCriticalSection(&H.cs);
    const int keyboard = slot == H.kb_slot || (H.kb_merge && slot == 0);
    const int present = H.slot[slot].device >= 0 || keyboard;
    InputFrame *frame = &H.frame[slot];
    InputPad out = {0};
    if (present && !H.ui_active && (H.focused || H.cfg.ignore_focus)) {
        out = frame->pad;
        out.buttons |= frame->pressed.buttons;
        for (unsigned i = 0; i < 8; ++i)
            if (frame->pressed.analog[i] && out.analog[i] <= XBOX_ANALOG_BUTTON_THRESHOLD)
                out.analog[i] = frame->pressed.analog[i];
        if (keyboard) {
            /* Read key events under the same lock as the event producer.
             * Merging the polling thread's keyboard copy could replay a tap. */
            uint8_t keys[INPUT_KEY_COUNT];
            InputPad kp;
            const ULONGLONG now = GetTickCount64();
            for (unsigned i = 0; i < INPUT_KEY_COUNT; ++i)
                keys[i] = H.key[i] || H.key_pressed[i];
            keys[INPUT_KEY_WHEEL_UP] = now < H.wheel_until[0];
            keys[INPUT_KEY_WHEEL_DOWN] = now < H.wheel_until[1];
            input_keys_resolve(&H.cfg.keys, keys, &kp);
            input_pad_merge(&out, &kp);
        }
    }
    if (keyboard) memset(H.key_pressed, 0, sizeof H.key_pressed);
    memset(&frame->pressed, 0, sizeof frame->pressed);
    if (memcmp(&out, &frame->previous, sizeof out)) {
        frame->previous = out;
        ++frame->packet;
    }
    to_state(&out, state, frame->packet);
    if (H.status_log && present) {
        const unsigned bit = 1u << slot;
        if (!(H.status_reads & bit)) {
            H.status_reads |= bit;
            fprintf(stderr,"[INPUT-STATUS] first title read P%d focus=%d\n", slot+1, !!H.focused);
        }
        if (!(H.status_buttons & bit) && (out.buttons || out.analog[0] || out.analog[1])) {
            H.status_buttons |= bit;
            fprintf(stderr,"[INPUT-STATUS] first button delivered to title P%d\n", slot+1);
        }
    }
    LeaveCriticalSection(&H.cs);
    return present ? ERROR_SUCCESS : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD xbox_HostInputRumble(int slot, WORD low, WORD high)
{
    if (!H.running || slot < 0 || slot >= SLOTS) return ERROR_DEVICE_NOT_CONNECTED;
    EnterCriticalSection(&H.cs);
    if (H.running && H.focused && !H.ui_active && H.slot[slot].device >= 0) {
        H.slot[slot].low = low;
        H.slot[slot].high = high;
    }
    LeaveCriticalSection(&H.cs);
    return ERROR_SUCCESS;
}

/* Snapshot all four ports under one lock. A replacement can be complete
 * between two queries. A merged keyboard keeps its logical port present. */
unsigned xbox_HostInputPortSnapshot(uint32_t revisions[4])
{
    unsigned mask = 0;
    if (!H.running || !revisions) return 0;
    EnterCriticalSection(&H.cs);
    for (int slot=0;slot<SLOTS;++slot) {
        const int keyboard = slot == H.kb_slot || (H.kb_merge && slot == 0);
        if (keyboard || H.slot[slot].device >= 0) mask |= 1u << slot;
        revisions[slot] = keyboard ? 0 : H.port_revision[slot];
    }
    LeaveCriticalSection(&H.cs);
    return mask;
}

int xbox_HostInputSlotInfo(int slot, char *name, int size)
{
    int what = 0;
    if (!H.running || slot < 0 || slot >= SLOTS) return 0;
    EnterCriticalSection(&H.cs);
    if (H.slot[slot].device >= 0) what |= 1;
    if (slot == H.kb_slot || (H.kb_merge && slot == 0)) what |= 2;
    if (name && size > 0) {
        if (what == 1) snprintf(name, (size_t)size, "%s", H.dev[H.slot[slot].device].name);
        else if (what == 2) snprintf(name, (size_t)size, "Keyboard and mouse");
        else if (what == 3) snprintf(name, (size_t)size, "%s + keyboard", H.dev[H.slot[slot].device].name);
        else name[0] = 0;
    }
    LeaveCriticalSection(&H.cs);
    return what;
}

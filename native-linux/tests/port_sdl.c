/* Port enumeration against the real PC host layer with SDL virtual pads only:
 * arrival, removal, replacement, four ports and both modes. No window, no
 * physical device, no title data. Own work: djultra64. */
#include "port_host.h"
#include "input/input_host.h"
#include "kernel/xbox_memory_layout.h"

#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Thread_local uint32_t g_eax, g_esp;
ptrdiff_t g_xbox_mem_offset;
void TOPSPIN_PORTS_WRAP_DEVICES(void);
void TOPSPIN_PORTS_WRAP_INITIALIZE(void);
void TOPSPIN_PORTS_WRAP_CHANGES(void);
void TOPSPIN_PORTS_WRAP_OPEN(void);
void TOPSPIN_PORTS_WRAP_CLOSE(void);
void TOPSPIN_PORTS_WRAP_CAPS(void);

enum { STACK = 0x11000, BLOCK = 0x20000, CAPS = 0x30000, INSERTIONS = 0x31000, REMOVALS = 0x31004 };
static unsigned char memory[0x40000];
static unsigned fallbacks;
static SDL_AtomicInt legacy_players;
static void report_players(int n) { SDL_SetAtomicInt(&legacy_players, n); }

ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)(uintptr_t)memory; }
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment)
{
    (void)alignment;
    return size <= 0x1000 ? BLOCK : 0;
}
void TOPSPIN_PORTS_ORIGINAL_DEVICES(void) { ++fallbacks; g_esp += 8; }
void TOPSPIN_PORTS_ORIGINAL_INITIALIZE(void) { ++fallbacks; g_esp += 12; }
static void start_compatibility_hub(void) { ++fallbacks; }
void TOPSPIN_PORTS_ORIGINAL_CHANGES(void) { ++fallbacks; g_esp += 16; }
void TOPSPIN_PORTS_ORIGINAL_OPEN(void) { ++fallbacks; g_esp += 20; }
void TOPSPIN_PORTS_ORIGINAL_CLOSE(void) { ++fallbacks; g_esp += 8; }
void TOPSPIN_PORTS_ORIGINAL_CAPS(void) { ++fallbacks; g_esp += 12; }
void TOPSPIN_PORTS_SET_ERROR(void) { g_esp += 8; }

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); goto fail; \
    } } while (0)

static void put(uint32_t address, uint32_t value) { memcpy(memory + address, &value, 4); }
static uint32_t word(uint32_t address) { uint32_t v; memcpy(&v, memory + address, 4); return v; }

static uint32_t call(void (*entry)(void), const uint32_t *frame, unsigned words)
{
    for (unsigned i = 0; i < words; ++i) put(STACK + i * 4, frame[i]);
    g_esp = STACK;
    entry();
    return g_esp == STACK + words * 4 ? g_eax : 0xbadbad;
}

static uint32_t devices(void)
{
    const uint32_t frame[] = {TOPSPIN_PORTS_DEVICES_RETURN, TOPSPIN_PORTS_TYPE};
    return call(TOPSPIN_PORTS_WRAP_DEVICES, frame, 2);
}

/* insertions | removals << 8, or -1 when the return value disagrees */
static int changes(void)
{
    const uint32_t frame[] = {TOPSPIN_PORTS_CHANGES_RETURN, TOPSPIN_PORTS_TYPE, INSERTIONS, REMOVALS};
    const uint32_t any = call(TOPSPIN_PORTS_WRAP_CHANGES, frame, 4);
    const uint32_t in = word(INSERTIONS), out = word(REMOVALS);
    return any == (uint32_t)(in || out) ? (int)(in | out << 8) : -1;
}

static uint32_t open_port(uint32_t port)
{
    const uint32_t frame[] = {TOPSPIN_PORTS_OPEN_RECONNECT, TOPSPIN_PORTS_TYPE, port, 0, 0};
    return call(TOPSPIN_PORTS_WRAP_OPEN, frame, 5);
}

static void close_handle(uint32_t handle)
{
    const uint32_t frame[] = {0x777000, handle};
    call(TOPSPIN_PORTS_WRAP_CLOSE, frame, 2);
}

static uint32_t capabilities(uint32_t handle)
{
    const uint32_t frame[] = {0x888000, handle, CAPS};
    return call(TOPSPIN_PORTS_WRAP_CAPS, frame, 3);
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
    Uint64 deadline = SDL_GetTicks() + 5000;
    do {
        if (present == !!xbox_HostInputSlotInfo(slot, NULL, 0)) return 1;
        SDL_Delay(5);
    } while (SDL_GetTicks() < deadline);
    return 0;
}

static SDL_JoystickID virtual_pad_in_slot_one(void)
{
    int count = 0;
    SDL_JoystickID found = 0, *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i)
        if (SDL_IsJoystickVirtual(ids[i]) && (!found || ids[i] < found)) found = ids[i];
    SDL_free(ids);
    return found;
}

static int start(InputHostConfig *config, int pads, int late_ms, const char *mode)
{
    config->virtual_pads = pads;
    config->virtual_late_ms = late_ms;
    if (xbox_HostInputStart(config) != pads) return 0;
#ifdef _WIN32
    _putenv_s("TOPSPIN_NATIVE_PORTS", mode);
#else
    if (*mode) setenv("TOPSPIN_NATIVE_PORTS", mode, 1);
    else unsetenv("TOPSPIN_NATIVE_PORTS");
#endif
    if (!topspin_native_ports_init("abc", 3, 1, 1)) return 0;
    topspin_controller_transport(start_compatibility_hub);
    const uint32_t init[] = {TOPSPIN_PORTS_INITIALIZE_RETURN,0,0};
    return call(TOPSPIN_PORTS_WRAP_INITIALIZE,init,3)==0 && !fallbacks;
}

int main(void)
{
    InputHostConfig config;
    isolate_sdl();
#ifdef _WIN32
    _putenv_s("RECOMP_PAD_PORT", "");
    _putenv_s("RECOMP_USB_PADS", "");
    _putenv_s("RECOMP_USB_NDP", "");
    _putenv_s("RECOMP_USB_HC", "");
    _putenv_s("RECOMP_USB_STATS", "");
    _putenv_s("RECOMP_USB_TRACE", "");
#else
    unsetenv("RECOMP_PAD_PORT");
    unsetenv("RECOMP_USB_PADS");
    unsetenv("RECOMP_USB_NDP");
    unsetenv("RECOMP_USB_HC");
    unsetenv("RECOMP_USB_STATS");
    unsetenv("RECOMP_USB_TRACE");
#endif
    xbox_HostInputDefaults(&config);
    config.no_pads = 1;
    config.keyboard = INPUT_HOST_KEYBOARD_OFF;
    config.rumble_on_connect = 0;
    config.players = 0;
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;

    /* Live: two pads, the first is unplugged and a third takes its port. */
    CHECK(start(&config, 2, 2500, "live"));
    CHECK(wait_slot(0, 1) && wait_slot(1, 1) && devices() == 0 && changes() == 3 && changes() == 0);
    const uint32_t first = open_port(0), second = open_port(1);
    CHECK(first == BLOCK && second == BLOCK + 0xc0);
    CHECK(capabilities(first) == ERROR_SUCCESS && capabilities(second) == ERROR_SUCCESS);
    CHECK(SDL_DetachVirtualJoystick(virtual_pad_in_slot_one()) && wait_slot(0, 0));
    CHECK(changes() == 0x100 && changes() == 0);
    CHECK(capabilities(first) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(capabilities(second) == ERROR_SUCCESS);
    close_handle(first);
    CHECK(wait_slot(0, 1) && changes() == 1);
    CHECK(open_port(0) == first && capabilities(first) == ERROR_SUCCESS);
    xbox_HostInputStop();
    CHECK(devices() == 3);              /* the reader stopped: last answer */

    /* A complete unplug/replug between two XGetDeviceChanges calls must
     * notify both edges once, even though the final mask is unchanged. */
    CHECK(start(&config, 1, 1250, "live"));
    CHECK(wait_slot(0, 1) && devices() == 0 && changes() == 1 && open_port(0) == first);
    CHECK(SDL_DetachVirtualJoystick(virtual_pad_in_slot_one()) && wait_slot(0, 0));
    CHECK(wait_slot(0, 1));
    CHECK(changes() == 0x101 && changes() == 0);
    close_handle(first);
    CHECK(open_port(0) == first && capabilities(first) == ERROR_SUCCESS);
    xbox_HostInputStop();

    /* Default: a late pad appears; unplugging one changes nothing. */
    CHECK(start(&config, 1, 1500, ""));
    CHECK(wait_slot(0, 1) && devices() == 0 && changes() == 1);
    /* Selecting the diagnostic transport late must seed the pads already
     * enumerated and receive subsequent arrivals, without starting USB. */
    xbox_HostInputOnPadSlot(report_players);
    CHECK(SDL_GetAtomicInt(&legacy_players) == 1);
    CHECK(wait_slot(1, 1) && changes() == 2);
    CHECK(SDL_GetAtomicInt(&legacy_players) == 2);
    xbox_HostInputOnPadSlot(NULL);
    SDL_SetAtomicInt(&legacy_players, 0);
    CHECK(open_port(0) == first && open_port(1) == second);
    CHECK(SDL_DetachVirtualJoystick(virtual_pad_in_slot_one()) && wait_slot(0, 0));
    CHECK(changes() == 0 && capabilities(first) == ERROR_SUCCESS);
    xbox_HostInputStop();

    /* All four ports. */
    CHECK(start(&config, 4, 0, "live"));
    for (int port = 0; port < 4; ++port) CHECK(wait_slot(port, 1));
    CHECK(devices() == 0 && changes() == 0xf && changes() == 0);
    for (uint32_t port = 0; port < 4; ++port) {
        const uint32_t handle = open_port(port);
        CHECK(handle == BLOCK + port * 0xc0 && capabilities(handle) == ERROR_SUCCESS);
    }
    xbox_HostInputStop();
    /* The keyboard is always the first logical player in merged mode. */
    config.keyboard = INPUT_HOST_KEYBOARD_MERGE;
    CHECK(start(&config, 1, 0, "live"));
    CHECK(xbox_HostInputSlotInfo(0, NULL, 0)==3);
    CHECK(devices()==0 && changes()==1 && open_port(0)==first);
    CHECK(SDL_DetachVirtualJoystick(virtual_pad_in_slot_one()));
    Uint64 timeout = SDL_GetTicks()+5000;
    while (xbox_HostInputSlotInfo(0,NULL,0)!=2 && SDL_GetTicks()<timeout) SDL_Delay(5);
    CHECK(xbox_HostInputSlotInfo(0,NULL,0)==2);
    CHECK(changes()==0 && capabilities(first)==ERROR_SUCCESS);
    xbox_HostInputStop();

    CHECK(!fallbacks);
    CHECK(SDL_GetAtomicInt(&legacy_players) == 0);
    puts("PASS: virtual pads, full replacement, merged keyboard, four ports, no USB startup");
    return EXIT_SUCCESS;

fail:
    xbox_HostInputStop();
    return EXIT_FAILURE;
}

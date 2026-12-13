/* One image's pad lifecycle against synthetic guest memory and fake originals:
 * XGetDevices/XGetDeviceChanges/XInputOpen/Close/GetCapabilities with the
 * native reader and motor writer on the handles they produce. No title code or
 * data is loaded. Own work: djultra64. */
#include "port_host.h"
#include "menu_input_actions.h"
#include "rumble_host.h"
#include "input/input_host.h"
#include "kernel/xbox_memory_layout.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Thread_local uint32_t g_eax, g_esp;
ptrdiff_t g_xbox_mem_offset;
extern unsigned legacy_calls; /* rumble_writer_stub.c */
extern void TOPSPIN_RUMBLE_WRITER(void);
void TOPSPIN_PORTS_WRAP_DEVICES(void);
void TOPSPIN_PORTS_WRAP_INITIALIZE(void);
void TOPSPIN_PORTS_WRAP_CHANGES(void);
void TOPSPIN_PORTS_WRAP_OPEN(void);
void TOPSPIN_PORTS_WRAP_CLOSE(void);
void TOPSPIN_PORTS_WRAP_CAPS(void);
void TOPSPIN_INPUT_WRAP(void);

enum {
    MEMORY = 0x600000, STACK = 0x11000, BLOCK = 0x20000, CAPS = 0x30000,
    INSERTIONS = 0x31000, REMOVALS = 0x31004, STRIDE = 0xc0, OTHER_TYPE = 0x40000
};
static unsigned char memory[MEMORY];

/* The host layer: four slots as input_host describes them. */
static int slots[4], players = 1, host_active = 1, heap_fails;
static uint32_t slot_revision[4];
static int motor_slot = -1;
static unsigned motor_calls, motor_low, motor_high, frames;
int xbox_HostInputActive(void) { return host_active; }
int xbox_HostInputUsesSdl(void) { return 1; }
int xbox_HostInputPlayerCount(void) { return players; }
unsigned xbox_HostInputPortSnapshot(uint32_t revisions[4])
{
    unsigned mask = 0;
    for (unsigned i=0;i<4;++i) {
        if (slots[i]) mask |= 1u << i;
        revisions[i] = slot_revision[i];
    }
    return mask;
}
int xbox_HostInputSlotInfo(int slot, char *name, int size)
{
    (void)name; (void)size;
    return slot >= 0 && slot < 4 ? slots[slot] : 0;
}
DWORD xbox_HostInputRumble(int slot, WORD low, WORD high)
{
    ++motor_calls;
    motor_slot = slot; motor_low = low; motor_high = high;
    return ERROR_SUCCESS;
}
DWORD xbox_HostInputConsumeFrame(int slot, XBOX_INPUT_STATE *state)
{
    ++frames;
    if (!slots[slot]) return ERROR_DEVICE_NOT_CONNECTED;
    memset(state, 0, sizeof *state);
    state->Gamepad.wButtons = (WORD)(1u << slot);
    return ERROR_SUCCESS;
}
ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)(uintptr_t)memory; }
uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment)
{
    return heap_fails || size > 0x1000 || BLOCK % alignment ? 0 : BLOCK;
}

/* The originals: count the call and pop as the XDK's stdcall does. */
static unsigned original[6], errors_set, hub_starts;
static void start_hub(void) { ++hub_starts; }
static uint32_t last_error;
static void passed(unsigned which, unsigned words) { ++original[which]; g_eax = 0xfeed0000u + which; g_esp += words * 4; }
void TOPSPIN_PORTS_ORIGINAL_DEVICES(void) { passed(0, 2); }
void TOPSPIN_PORTS_ORIGINAL_INITIALIZE(void) { passed(5, 3); }
void TOPSPIN_PORTS_ORIGINAL_CHANGES(void) { passed(1, 4); }
void TOPSPIN_PORTS_ORIGINAL_OPEN(void) { passed(2, 5); }
void TOPSPIN_PORTS_ORIGINAL_CLOSE(void) { passed(3, 2); }
void TOPSPIN_PORTS_ORIGINAL_CAPS(void) { passed(4, 3); }
void TOPSPIN_PORTS_SET_ERROR(void)
{
    ++errors_set;
    memcpy(&last_error, memory + g_esp + 4, 4);
    g_eax = 0x5e7;
    g_esp += 8;
}
void TOPSPIN_INPUT_SYMBOL(void) { g_eax = 0xfeed; g_esp += 12; }

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); exit(EXIT_FAILURE); \
    } } while (0)

static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    if (*value) setenv(name, value, 1); else unsetenv(name);
#endif
}

static uint32_t word(uint32_t address)
{
    uint32_t value;
    memcpy(&value, memory + address, 4);
    return value;
}

static void put(uint32_t address, uint32_t value) { memcpy(memory + address, &value, 4); }

/* Run one intercepted stdcall; the arguments must survive it untouched. */
static uint32_t call(void (*entry)(void), const uint32_t *frame, unsigned words)
{
    for (unsigned i = 0; i < words; ++i) put(STACK + i * 4, frame[i]);
    g_esp = STACK;
    g_eax = 0xdeadbeef;
    entry();
    CHECK(g_esp == STACK + words * 4);
    CHECK(!memcmp(memory + STACK, frame, words * 4));
    return g_eax;
}

static uint32_t devices_at(uint32_t type, uint32_t from)
{
    const uint32_t frame[] = {from, type};
    return call(TOPSPIN_PORTS_WRAP_DEVICES, frame, 2);
}
static uint32_t devices(void) { return devices_at(TOPSPIN_PORTS_TYPE, TOPSPIN_PORTS_DEVICES_RETURN); }

static uint32_t changes(uint32_t *inserted, uint32_t *removed)
{
    const uint32_t frame[] = {TOPSPIN_PORTS_CHANGES_RETURN, TOPSPIN_PORTS_TYPE, INSERTIONS, REMOVALS};
    put(INSERTIONS, 0x1111); put(REMOVALS, 0x2222);
    const uint32_t any = call(TOPSPIN_PORTS_WRAP_CHANGES, frame, 4);
    *inserted = word(INSERTIONS);
    *removed = word(REMOVALS);
    return any;
}

#define EXPECT_CHANGES(any_, in_, out_) do { uint32_t in, out; \
    const uint32_t any = changes(&in, &out); \
    CHECK(any == (any_) && in == (in_) && out == (out_)); } while (0)

static uint32_t open_at(uint32_t from, uint32_t type, uint32_t port, uint32_t slot)
{
    const uint32_t frame[] = {from, type, port, slot, 0x55000};
    return call(TOPSPIN_PORTS_WRAP_OPEN, frame, 5);
}
static uint32_t open_port(uint32_t from, uint32_t port) { return open_at(from, TOPSPIN_PORTS_TYPE, port, 0); }

static uint32_t open_error(uint32_t port, uint32_t slot)
{
    const unsigned before = errors_set;
    CHECK(open_at(TOPSPIN_PORTS_OPEN_INIT, TOPSPIN_PORTS_TYPE, port, slot) == 0);
    CHECK(errors_set == before + 1);
    return last_error;
}

static void close_handle(uint32_t handle)
{
    const uint32_t frame[] = {0x777000, handle};
    call(TOPSPIN_PORTS_WRAP_CLOSE, frame, 2);
}

static uint32_t capabilities(uint32_t handle, uint32_t out)
{
    const uint32_t frame[] = {0x888000, handle, out};
    return call(TOPSPIN_PORTS_WRAP_CAPS, frame, 3);
}

static void expect_caps(uint32_t handle)
{
    static const uint8_t expected[25] = {2, 0, 0, 0xff, 0,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    memset(memory + CAPS - 1, 0x9b, 27);
    CHECK(capabilities(handle, CAPS) == ERROR_SUCCESS);
    CHECK(!memcmp(memory + CAPS, expected, 25));
    CHECK(memory[CAPS - 1] == 0x9b && memory[CAPS + 25] == 0x9b);
}

static void expect_gone(uint32_t handle)
{
    memset(memory + CAPS - 1, 0x9b, 27);
    CHECK(capabilities(handle, CAPS) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(memory[CAPS] == 0x9b && memory[CAPS + 1] == 0 && memory[CAPS + 2] == 0);
    CHECK(memory[CAPS + 3] == 0x9b && memory[CAPS + 24] == 0x9b);
}

/* The title reads its port through the shared reader and drives its motors
 * through the shared writer with the handle in the player record. */
static void read_and_rumble(uint32_t handle, int port)
{
    const uint32_t state = TOPSPIN_INPUT_STATE + port * 22u;
    const uint32_t read[] = {TOPSPIN_INPUT_UPDATE, handle, state};
    const unsigned before = frames;
    CHECK(call(TOPSPIN_INPUT_WRAP, read, 3) == ERROR_SUCCESS);
    CHECK(frames == before + 1 && memory[state + 4] == 1u << port);

    const uint32_t feedback = TOPSPIN_RUMBLE_FEEDBACK + 0xdcu * port;
    put(feedback, 0xffffffff);
    put(feedback + 4, 0);
    put(feedback + 0x60, handle);
    const uint16_t low = 0x1200 + port, high = 0x3400 + port;
    memcpy(memory + feedback + 0x42, &low, 2);
    memcpy(memory + feedback + 0x44, &high, 2);
    const uint32_t write[] = {TOPSPIN_RUMBLE_UPDATE, handle, feedback};
    const unsigned motors = motor_calls;
    CHECK(call(TOPSPIN_RUMBLE_WRITER, write, 3) == ERROR_SUCCESS);
    CHECK(motor_calls == motors + 1 && motor_slot == port && motor_low == low && motor_high == high);
    CHECK(!legacy_calls);
}

static int init(const char *mode)
{
    set_env("TOPSPIN_NATIVE_PORTS", mode);
    int active=topspin_native_ports_init("abc", 3, 1, 1);
    unsigned before=hub_starts;
    topspin_controller_transport(start_hub);
    CHECK(hub_starts==before+!active);
    const uint32_t frame[]={TOPSPIN_PORTS_INITIALIZE_RETURN, 2, BLOCK+4096};
    CHECK(call(TOPSPIN_PORTS_WRAP_INITIALIZE,frame,3)==(active?0u:0xfeed0005u));
    CHECK(hub_starts==before+!active);
    return active;
}

/* With ports off every entry point keeps the emulated path. */
static void expect_originals(void)
{
    const unsigned before[5] = {original[0], original[1], original[2], original[3], original[4]};
    CHECK(devices() == 0xfeed0000u);
    uint32_t in, out;
    CHECK(changes(&in, &out) == 0xfeed0001u && in == 0x1111 && out == 0x2222);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_INIT, 0) == 0xfeed0002u);
    close_handle(BLOCK);
    CHECK(capabilities(BLOCK, CAPS) == 0xfeed0004u);
    for (int i = 0; i < 5; ++i) CHECK(original[i] == before[i] + 1);
}

static void gates(void)
{
    static const char *const hub[] = {"RECOMP_PAD_PORT", "RECOMP_USB_PADS",
                                      "RECOMP_USB_NDP", "RECOMP_USB_HC",
                                      "RECOMP_USB_STATS", "RECOMP_USB_TRACE"};
    for (unsigned i = 0; i < sizeof hub/sizeof *hub; ++i) set_env(hub[i], "");
    CHECK(init(""));
    CHECK(!init("0"));
    expect_originals();
    CHECK(!init("yes"));
    set_env("TOPSPIN_NATIVE_PORTS", "1");
    CHECK(!topspin_native_ports_init("abc", 3, 0, 1));
    CHECK(!topspin_native_ports_init("abc", 3, 1, 0));
    CHECK(!topspin_native_ports_init("abd", 3, 1, 1));
    CHECK(!topspin_native_ports_init(NULL, 0, 1, 1));
    expect_originals();
    host_active = 0;
    CHECK(!init("1"));
    host_active = 1;
    heap_fails = 1;
    CHECK(!init("1"));
    heap_fails = 0;
    for (unsigned i = 0; i < sizeof hub/sizeof *hub; ++i) {
        set_env(hub[i], "2");
        CHECK(!init("1"));
        set_env(hub[i], "");
    }
    expect_originals();
}

static void unexpected_caller(void)
{
    CHECK(init("1"));
    unsigned before=hub_starts;
    const uint32_t unknown[]={TOPSPIN_PORTS_INITIALIZE_RETURN+1u,0,0};
    CHECK(call(TOPSPIN_PORTS_WRAP_INITIALIZE,unknown,3)==0xfeed0005u);
    CHECK(call(TOPSPIN_PORTS_WRAP_INITIALIZE,unknown,3)==0xfeed0005u);
    CHECK(hub_starts==before+1);
}

/* A handle that did reach the original XInput code must fail cleanly. */
static void stand_in_block(void)
{
    const uint32_t type = word(BLOCK + 0xa3);
    CHECK(type >= BLOCK && type < BLOCK + 0x1000);
    CHECK(memory[type + 0x28] == 0x20 && word(type + 0x1c) == 0);
    CHECK(memory[word(type + 8)] == sizeof(XBOX_GAMEPAD));
    for (int port = 0; port < 4; ++port) {
        const uint32_t handle = BLOCK + port * STRIDE;
        CHECK(word(handle) == 0 && word(handle + 8) == 0 && word(handle + 0xa3) == type);
    }
}

/* Default mode: ports appear as with the emulated hub and never leave. */
static void appearing_only(void)
{
    memset(slots, 0, sizeof slots);
    slots[0] = 2; players = 1; host_active = 1;
    CHECK(init("1"));
    stand_in_block();
    /* Preconnected pads must produce one insertion. Menu's state starts
     * with flag 1 (unavailable). Opening a handle during enumeration does
     * not clear it, even when every subsequent state read succeeds. */
    CHECK(devices() == 0);
    CHECK(devices() == 0);
    EXPECT_CHANGES(1, 1, 0);
    EXPECT_CHANGES(0, 0, 0);
    CHECK(devices() == 1);
    CHECK(devices_at(OTHER_TYPE, TOPSPIN_PORTS_DEVICES_RETURN) == 0xfeed0000u);
    CHECK(devices_at(TOPSPIN_PORTS_TYPE, TOPSPIN_PORTS_DEVICES_RETURN + 1) == 0xfeed0000u);
    CHECK(open_at(TOPSPIN_PORTS_OPEN_INIT + 1, TOPSPIN_PORTS_TYPE, 0, 0) == 0xfeed0002u);
    CHECK(open_at(TOPSPIN_PORTS_OPEN_INIT, OTHER_TYPE, 0, 0) == 0xfeed0002u);

    const uint32_t one = open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 0);
    CHECK(one == BLOCK);
    expect_caps(one);
    read_and_rumble(one, 0);
    CHECK(open_error(0, 0) == 0x20);
    CHECK(open_error(1, 0) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(open_error(0, 1) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(open_error(4, 0) == ERROR_DEVICE_NOT_CONNECTED);

    slots[1] = 1;                       /* a second pad is plugged in */
    EXPECT_CHANGES(1, 2, 0);
    EXPECT_CHANGES(0, 0, 0);
    const uint32_t two = open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 1);
    CHECK(two == BLOCK + STRIDE);
    expect_caps(two);
    read_and_rumble(two, 1);
    slots[1] = 0;                       /* and pulled again: nothing changes */
    EXPECT_CHANGES(0, 0, 0);
    expect_caps(two);

    slots[3] = 1;                       /* a pad in slot 4 brings ports 3 and 4 */
    EXPECT_CHANGES(1, 0xc, 0);
    CHECK(devices() == 0xf);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 2) == BLOCK + 2 * STRIDE);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 3) == BLOCK + 3 * STRIDE);

    motor_calls = 0;
    close_handle(two);
    CHECK(motor_calls == 1 && motor_slot == 1 && motor_low == 0 && motor_high == 0);
    close_handle(two);                  /* twice is harmless */
    CHECK(motor_calls == 1);
    expect_gone(two);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 1) == two);

    const unsigned closes = original[3], queries = original[4];
    close_handle(0x123456);             /* not ours */
    close_handle(BLOCK + 1);
    close_handle(BLOCK + 4 * STRIDE);
    CHECK(capabilities(0x123456, CAPS) == 0xfeed0004u);
    CHECK(original[3] == closes + 3 && original[4] == queries + 1);
    memset(memory + 0x100, 0x9b, 32);
    CHECK(capabilities(one, 0x100) == 0x57 && memory[0x100] == 0x9b && memory[0x101] == 0x9b);

    host_active = 0;                    /* shutdown: the last answer stands */
    const unsigned passthrough = original[0];
    slots[0] = slots[3] = 0;
    CHECK(devices() == 0xf && original[0] == passthrough);
    host_active = 1;
}

/* Live mode: the ports are the PC's devices, removals included. */
static void live(void)
{
    memset(slots, 0, sizeof slots);
    slots[0] = 3; slots[2] = 1; players = 2; host_active = 1;
    CHECK(init("live"));
    CHECK(devices() == 0);
    EXPECT_CHANGES(1, 5, 0);            /* slots 2 and 4 are empty */
    EXPECT_CHANGES(0, 0, 0);
    CHECK(devices() == 5);
    CHECK(open_error(1, 0) == ERROR_DEVICE_NOT_CONNECTED);
    const uint32_t third = open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 2);
    CHECK(third == BLOCK + 2 * STRIDE);
    expect_caps(third);
    read_and_rumble(third, 2);

    /* A physical replacement finished between two queries. */
    slot_revision[2]++;
    EXPECT_CHANGES(1, 4, 4);
    EXPECT_CHANGES(0, 0, 0);

    slots[2] = 0;                       /* unplugged */
    EXPECT_CHANGES(1, 0, 4);
    expect_gone(third);
    close_handle(third);
    CHECK(open_error(2, 0) == ERROR_DEVICE_NOT_CONNECTED);
    slots[2] = 1;                       /* back */
    EXPECT_CHANGES(1, 4, 0);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 2) == third);

    slots[2] = 0;                       /* a removal seen between two polls... */
    expect_gone(third);
    slots[2] = 1;                       /* ...and undone before the next one */
    EXPECT_CHANGES(1, 4, 4);
    close_handle(third);
    CHECK(open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 2) == third);

    slots[2] = 0; slots[2] = 1;         /* nothing sampled in between */
    EXPECT_CHANGES(0, 0, 0);
    expect_caps(third);

    slots[1] = 1;                       /* reported, then pulled before the open */
    EXPECT_CHANGES(1, 2, 0);
    slots[1] = 0;
    const uint32_t late = open_port(TOPSPIN_PORTS_OPEN_RECONNECT, 1);
    CHECK(late == BLOCK + STRIDE);
    expect_gone(late);
    EXPECT_CHANGES(1, 0, 2);
    close_handle(late);

    slots[0] = 2;                       /* player 1's pad goes: keyboard stays */
    EXPECT_CHANGES(0, 0, 0);
    slots[0] = 0;
    EXPECT_CHANGES(1, 0, 1);
}

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    set_env("TOPSPIN_NATIVE_INPUT", "");
    set_env("TOPSPIN_MENU_NATIVE_ACTIONS", "");
    set_env("TOPSPIN_NATIVE_RUMBLE", "");
    set_env("RECOMP_PAD_HOST", "1");
    set_env("RECOMP_PAD_PORT", "");
    CHECK(topspin_native_input_init("abc", 3));
    CHECK(topspin_native_rumble_init(1));
    gates();
    unexpected_caller();
    appearing_only();
    live();
    CHECK(!legacy_calls);
    puts("PASS: gates, stand-in handles, open/close/capabilities, hub-like and live ports");
    return EXIT_SUCCESS;
}

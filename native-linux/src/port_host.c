/* PC controller enumeration and port handles for the nine USA images.
 * Own work: djultra64.
 *
 * The verified XInitDevices call and five gamepad operations use the host
 * directly. Other device queries retain their original empty device records. */
#include "port_host.h"
#include "menu_pc_sha256.h"
#include "input/input_host.h"
#include "kernel/xbox_memory_layout.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PLAYERS = 4,
    GUEST_RAM_END = 0x04000000,
    CAPS_SIZE = 25,                     /* XINPUT_CAPABILITIES, packed */
    XAPI_NOT_CONNECTED = 0x48f,
    XAPI_ALREADY_OPEN = 0x20,
    XAPI_BAD_PARAMETER = 0x57,
    /* The guest block behind the four handles. If a handle ever reaches the
     * original XInput code it must fail cleanly, so it looks like an XID
     * handle without a device: GetState then returns a neutral report and
     * 0x48f, and SetState is refused by the type flags before any USB work. */
    HANDLE_STRIDE = 0xc0,               /* the XDK's own object is 0xab */
    HANDLE_TYPE = 0xa3,
    TYPE_INFO = PLAYERS * HANDLE_STRIDE,
    TYPE_REPORT = 0x8,                  /* -> byte: input report size */
    TYPE_FLAGS = 0x28,
    TYPE_NO_OUTPUT = 0x20,
    REPORT_BYTES = TYPE_INFO + 0x30,
    BLOCK_SIZE = REPORT_BYTES + 4
};

/* What the emulated S-type pad answers today (usb_gamepad.c): subtype 2 and
 * every button, axis and motor supported. */
static const uint8_t gamepad_caps[CAPS_SIZE] = {
    2, 0, 0,                                        /* SubType, Reserved */
    0xff, 0x00,                                     /* wButtons */
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, /* bAnalogButtons */
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, /* thumbsticks */
    0xff, 0xff, 0xff, 0xff                          /* rumble motors */
};

extern _Thread_local uint32_t g_eax, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern void TOPSPIN_PORTS_REAL_DEVICES(void);
extern void TOPSPIN_PORTS_REAL_INITIALIZE(void);
extern void TOPSPIN_PORTS_REAL_CHANGES(void);
extern void TOPSPIN_PORTS_REAL_OPEN(void);
extern void TOPSPIN_PORTS_REAL_CLOSE(void);
extern void TOPSPIN_PORTS_REAL_CAPS(void);
extern void TOPSPIN_PORTS_SET_ERROR(void);      /* this image's SetLastError */

/* XPP_DEVICE_TYPE's three masks, plus which ports have a handle out. Like the
 * reader and the motor writer this takes no lock: each image reaches these from
 * one init and one update path. */
static struct {
    int on, live;
    void (*start_compatibility)(void);
    int count;                          /* ports so far, when not live */
    uint32_t block;
    uint32_t revision[PLAYERS];
    unsigned current, change, previous, open;
    int log_first_insertion;
} ports;

static uint8_t *guest(uint32_t address)
{
    return (uint8_t *)((uintptr_t)g_xbox_mem_offset + address);
}

static int in_guest(uint32_t address, uint32_t size)
{
    return address >= 0x10000 && address <= GUEST_RAM_END - size;
}

/* The return address and arguments of an intercepted stdcall. */
static int read_call(uint32_t *call, unsigned words)
{
    if (!ports.on || !g_xbox_mem_offset || !in_guest(g_esp, words * 4)) return 0;
    memcpy(call, guest(g_esp), words * 4);
    return 1;
}

static void finish(uint32_t result, unsigned words)
{
    g_eax = result;
    g_esp += words * 4;
}

static int port_of(uint32_t handle)
{
    const uint32_t offset = handle - ports.block;
    if (!ports.block || offset >= TYPE_INFO || offset % HANDLE_STRIDE) return -1;
    return (int)(offset / HANDLE_STRIDE);
}

/* Bring the masks up to the host's slots, as the XID driver does for the pads
 * it sees. Once the reader has stopped the last answer stands: falling back to
 * the originals then would hand the title different handles. */
static void sample(void)
{
    if (!xbox_HostInputActive()) return;
    uint32_t revision[PLAYERS] = {0};
    unsigned now = xbox_HostInputPortSnapshot(revision);
    if (ports.live) {
        for (int port = 0; port < PLAYERS; ++port) {
            const unsigned bit = 1u << port;
            if ((now & ports.current & bit) && ports.revision[port] != revision[port])
                ports.change |= bit;
            ports.revision[port] = revision[port];
        }
    } else {
        /* The emulated hub only ever gains pads: one per player the host
         * started with and per slot a later pad took. */
        int count = xbox_HostInputPlayerCount();
        for (int port = 0; port < PLAYERS; ++port)
            if ((now >> port & 1) && count <= port) count = port + 1;
        if (count > PLAYERS) count = PLAYERS;
        if (count > ports.count) ports.count = count;
        now = (1u << ports.count) - 1;
    }
    ports.change |= now ^ ports.current;
    ports.current = now;
}

static void set_last_error(uint32_t code)
{
    const uint32_t frame[2] = {0, code}; /* unused return address, argument */
    g_esp -= sizeof frame;
    memcpy(guest(g_esp), frame, sizeof frame);
    TOPSPIN_PORTS_SET_ERROR();           /* stdcall ret 4 pops both */
}

static int env_set(const char *name)
{
    const char *value = getenv(name);
    return value && *value;
}

int topspin_native_ports_init(const void *image, size_t size,
                              int native_input, int native_rumble)
{
    const char *mode = getenv("TOPSPIN_NATIVE_PORTS");
    memset(&ports, 0, sizeof ports);
    if (!mode || !*mode) mode = "1";
    if (strcmp(mode, "1") && strcmp(mode, "live")) return 0;
    /* The diagnostic hub settings belong to the emulated path. */
    if (!native_input || !native_rumble || !xbox_HostInputActive() ||
        env_set("RECOMP_PAD_PORT") || env_set("RECOMP_USB_PADS") ||
        env_set("RECOMP_USB_NDP") || env_set("RECOMP_USB_HC") ||
        env_set("RECOMP_USB_TRACE") || env_set("RECOMP_USB_STATS") ||
        !image || !size || !menu_pc_sha_is(image, size, TOPSPIN_PORTS_SHA256)) {
        fputs("[INPUT] native ports need native reads and vibration on a verified "
              "image without diagnostic hub settings\n", stderr);
        return 0;
    }
    const ptrdiff_t memory = xbox_GetMemoryOffset();
    const uint32_t block = memory ? xbox_HeapAlloc(BLOCK_SIZE, 16) : 0;
    if (!block) return 0;
    uint8_t *at = (uint8_t *)((uintptr_t)memory + block);
    const uint32_t type_info = block + TYPE_INFO, report_bytes = block + REPORT_BYTES;
    memset(at, 0, BLOCK_SIZE);
    for (int port = 0; port < PLAYERS; ++port)
        memcpy(at + port * HANDLE_STRIDE + HANDLE_TYPE, &type_info, sizeof type_info);
    memcpy(at + TYPE_INFO + TYPE_REPORT, &report_bytes, sizeof report_bytes);
    at[TYPE_INFO + TYPE_FLAGS] = TYPE_NO_OUTPUT;
    at[REPORT_BYTES] = (uint8_t)sizeof(XBOX_GAMEPAD);
    ports.block = block;
    ports.live = !strcmp(mode, "live");
    const char *status = getenv("TOPSPIN_INPUT_STATUS");
    ports.log_first_insertion = status && !strcmp(status, "1");
    ports.on = 1;
    return 1;
}

void topspin_controller_transport(void (*start_compatibility)(void))
{
    if (ports.on) ports.start_compatibility = start_compatibility;
    else start_compatibility();
}

/* XInitDevices(count, optional preallocation table) is void, ret 8.
 * All USA images call it once and immediately enumerate pad ports.
 * The PC input thread already owns those devices. */
void TOPSPIN_PORTS_WRAP_INITIALIZE(void)
{
    uint32_t call[3];
    if (read_call(call, 3) && call[0] == TOPSPIN_PORTS_INITIALIZE_RETURN) {
        finish(0, 3);
        return;
    }
    if (ports.start_compatibility) {
        void (*start)(void) = ports.start_compatibility;
        ports.start_compatibility = NULL;
        start();
    }
    TOPSPIN_PORTS_REAL_INITIALIZE();
}

/* DWORD XGetDevices(PXPP_DEVICE_TYPE) */
void TOPSPIN_PORTS_WRAP_DEVICES(void)
{
    uint32_t call[2];
    if (read_call(call, 2) && call[0] == TOPSPIN_PORTS_DEVICES_RETURN &&
        call[1] == TOPSPIN_PORTS_TYPE) {
        /* Only the title's startup enumeration comes here. Report ports
         * already announced to its update loop. A pad opened in the init
         * loop has a handle but never sets the per-player insertion flag.
         * The menu then ignores it (also for a merged keyboard). Let the
         * first change query publish every ready slot once. No delay, USB
         * polling or fabricated disconnect is needed. */
        finish(ports.previous, 2);
        return;
    }
    TOPSPIN_PORTS_REAL_DEVICES();
}

/* BOOL XGetDeviceChanges(PXPP_DEVICE_TYPE, PDWORD insertions, PDWORD removals) */
void TOPSPIN_PORTS_WRAP_CHANGES(void)
{
    uint32_t call[4];
    if (read_call(call, 4) && call[0] == TOPSPIN_PORTS_CHANGES_RETURN &&
        call[1] == TOPSPIN_PORTS_TYPE && in_guest(call[2], 4) && in_guest(call[3], 4)) {
        uint32_t inserted = 0, removed = 0;
        sample();
        if (ports.change) {
            const unsigned again = ports.change & ports.previous & ports.current;
            inserted = (ports.current & ~ports.previous) | again;
            removed = (ports.previous & ~ports.current) | again;
            ports.change = 0;
            ports.previous = ports.current;
        }
        if (inserted && ports.log_first_insertion) {
            fprintf(stderr, "[INPUT-STATUS] first port insertion mask=0x%x\n", inserted);
            ports.log_first_insertion = 0;
        }
        memcpy(guest(call[2]), &inserted, sizeof inserted);
        memcpy(guest(call[3]), &removed, sizeof removed);
        finish(inserted || removed, 4);
        return;
    }
    TOPSPIN_PORTS_REAL_CHANGES();
}

/* HANDLE XInputOpen(PXPP_DEVICE_TYPE, DWORD port, DWORD slot, polling) */
void TOPSPIN_PORTS_WRAP_OPEN(void)
{
    uint32_t call[5];
    if (read_call(call, 5) && call[1] == TOPSPIN_PORTS_TYPE &&
        (call[0] == TOPSPIN_PORTS_OPEN_INIT || call[0] == TOPSPIN_PORTS_OPEN_RECONNECT) &&
        in_guest(g_esp - 8, 8)) {
        const uint32_t port = call[2], slot = call[3];
        uint32_t handle = 0, error = 0;
        /* A port the title has been told about opens even if its pad left a
         * moment ago: the next poll reports that. The title's init does not
         * check for NULL before it asks for capabilities. */
        if (slot != 0 || port >= PLAYERS || !(ports.previous >> port & 1))
            error = XAPI_NOT_CONNECTED;
        else if (ports.open >> port & 1)
            error = XAPI_ALREADY_OPEN;
        else {
            ports.open |= 1u << port;
            handle = ports.block + port * HANDLE_STRIDE;
            fprintf(stderr, "[INPUT] player %u port opened natively\n", port + 1);
        }
        if (error) set_last_error(error);
        finish(handle, 5);
        return;
    }
    TOPSPIN_PORTS_REAL_OPEN();
}

/* VOID XInputClose(HANDLE). Our handles never reach the original. */
void TOPSPIN_PORTS_WRAP_CLOSE(void)
{
    uint32_t call[2];
    int port;
    if (read_call(call, 2) && (port = port_of(call[1])) >= 0) {
        if (ports.open >> port & 1) {
            ports.open &= ~(1u << port);
            /* Nothing can stop the motors through a closed handle. */
            xbox_HostInputRumble(port, 0, 0);
            fprintf(stderr, "[INPUT] player %d port closed\n", port + 1);
        }
        finish(0, 2);
        return;
    }
    TOPSPIN_PORTS_REAL_CLOSE();
}

/* DWORD XInputGetCapabilities(HANDLE, PXINPUT_CAPABILITIES) */
void TOPSPIN_PORTS_WRAP_CAPS(void)
{
    uint32_t call[3];
    int port;
    if (read_call(call, 3) && (port = port_of(call[1])) >= 0) {
        uint32_t status = XAPI_BAD_PARAMETER;
        if (in_guest(call[2], CAPS_SIZE)) {
            sample();
            if ((ports.open & ports.current) >> port & 1) {
                memcpy(guest(call[2]), gamepad_caps, CAPS_SIZE);
                status = 0;
            } else {
                memset(guest(call[2] + 1), 0, 2); /* as the XDK leaves them */
                status = XAPI_NOT_CONNECTED;
            }
        }
        finish(status, 3);
        return;
    }
    TOPSPIN_PORTS_REAL_CAPS();
}

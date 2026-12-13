/* Validate port, levels, fallback and the original title's two preference filters
 * with synthetic guest memory and a fake motor sink. Own work: djultra64. */
#include "rumble_host.h"
#include "input/input_host.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Thread_local uint32_t g_eax, g_esp, g_ecx, g_ebx;
ptrdiff_t g_xbox_mem_offset;
extern unsigned legacy_calls;
extern void TOPSPIN_RUMBLE_WRITER(void);
static int using_sdl = 1;
static int observed_slot;
static uint16_t observed_low, observed_high;
static DWORD host_status;
static unsigned motor_calls;
static unsigned char memory[0x600000];

int xbox_HostInputUsesSdl(void) { return using_sdl; }
DWORD xbox_HostInputRumble(int slot, WORD low, WORD high)
{
    ++motor_calls;
    observed_slot = slot;
    observed_low = low;
    observed_high = high;
    return host_status;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); return EXIT_FAILURE; \
    } } while (0)

enum { STACK = 0x11000, STRIDE = 0xdc, PAD_HANDLE = 0x20000 };
static void set_env(const char *name, const char *value)
{
#ifdef _WIN32
    _putenv_s(name, value);
#else
    if (*value) setenv(name, value, 1); else unsetenv(name);
#endif
}

static void write_word(uint32_t address, uint32_t value)
{
    memcpy(memory + address, &value, sizeof value);
}

static uint32_t read_word(uint32_t address)
{
    uint32_t value;
    memcpy(&value, memory + address, sizeof value);
    return value;
}

static void write_motors(uint32_t feedback, uint16_t low, uint16_t high)
{
    memcpy(memory + feedback + 0x42, &low, sizeof low);
    memcpy(memory + feedback + 0x44, &high, sizeof high);
}

static void setup(uint32_t caller, uint32_t feedback)
{
    g_esp = STACK;
    write_word(STACK, caller);
    write_word(STACK + 4, PAD_HANDLE);
    write_word(STACK + 8, feedback);
    write_word(feedback, 0x00103020);
    write_word(feedback + 4, 0);
    write_word(feedback + 0x60, PAD_HANDLE);
}

#if defined(TOPSPIN_TEST_RUMBLE_game) || defined(TOPSPIN_TEST_RUMBLE_training)
#if defined(TOPSPIN_TEST_RUMBLE_game)
#define PREF_HOOK sub_00088FD0
#define PREF_ORIGINAL sub_00088FD0_gen
#define MIXER_RETURN 0xfcadb
#define PAD_VTABLE 0x22c5f8
#define APP_GLOBAL 0x412ce4
#else
#define PREF_HOOK sub_00063190
#define PREF_ORIGINAL sub_00063190_gen
#define MIXER_RETURN 0x50dfb
#define PAD_VTABLE 0x235c74
#define APP_GLOBAL 0x405d8c
#endif

extern void PREF_HOOK(void);
enum { APP = 0x30000, PAD = 0x40000, MIXER_STACK = STACK + 32 };
/* The original title converts two floats and submits the packed output.
 * This stub translates two known inputs into distinct motor values. */
void PREF_ORIGINAL(void)
{
    unsigned feedback = TOPSPIN_RUMBLE_FEEDBACK + STRIDE * g_ebx;
    setup(TOPSPIN_RUMBLE_UPDATE, feedback);
    write_motors(feedback, read_word(MIXER_STACK + 4) ? 0x2345 : 0,
                           read_word(MIXER_STACK + 8) ? 0x4567 : 0);
    TOPSPIN_RUMBLE_WRITER();
}

static void preference(int enabled)
{
    write_word(APP_GLOBAL, APP);
    write_word(APP + 0xa98, 0xa9c);
    write_word(APP + 12 + 32, 1); /* first record is not human */
    write_word(APP + 12 + 48 + 36, 2);
    memory[APP + 12 + 48 + 40] = (unsigned char)enabled;
    write_word(PAD, PAD_VTABLE);
    g_ebx = 2;
    g_ecx = PAD;
    g_esp = MIXER_STACK;
    write_word(MIXER_STACK, MIXER_RETURN);
    write_word(MIXER_STACK + 4, 0x3f800000);
    write_word(MIXER_STACK + 8, 0x3f000000);
    PREF_HOOK();
}
#endif

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    set_env("RECOMP_PAD_PORT", "");
    set_env("TOPSPIN_NATIVE_RUMBLE", "");
    CHECK(topspin_native_rumble_init(1));
    set_env("TOPSPIN_NATIVE_RUMBLE", "0");
    CHECK(!topspin_native_rumble_init(1));
    set_env("TOPSPIN_NATIVE_RUMBLE", "1");
    CHECK(!topspin_native_rumble_init(0));
    using_sdl = 0;
    CHECK(!topspin_native_rumble_init(1));
    using_sdl = 1;
    set_env("RECOMP_PAD_PORT", "3");
    CHECK(!topspin_native_rumble_init(1));
    setup(TOPSPIN_RUMBLE_UPDATE, TOPSPIN_RUMBLE_FEEDBACK);
    TOPSPIN_RUMBLE_WRITER();
    CHECK(legacy_calls == 1 && motor_calls == 0);
    set_env("RECOMP_PAD_PORT", "");
    CHECK(topspin_native_rumble_init(1));

    for (int slot = 0; slot < 4; ++slot) {
        uint32_t feedback = TOPSPIN_RUMBLE_FEEDBACK + STRIDE * (unsigned)slot;
        setup(TOPSPIN_RUMBLE_UPDATE, feedback);
        write_motors(feedback, 0x1234 + slot, 0xabcd - slot);
        host_status = slot == 3 ? ERROR_DEVICE_NOT_CONNECTED : ERROR_SUCCESS;
        TOPSPIN_RUMBLE_WRITER();
        CHECK(observed_slot == slot && observed_low == 0x1234 + slot && observed_high == 0xabcd - slot);
        CHECK(g_esp == STACK + 12 && g_eax == host_status && read_word(feedback) == host_status);
        CHECK(read_word(feedback + 0x60) == PAD_HANDLE);
        setup(TOPSPIN_RUMBLE_STOP, feedback);
        write_motors(feedback, 0, 0);
        TOPSPIN_RUMBLE_WRITER();
        CHECK(observed_slot == slot && observed_low == 0 && observed_high == 0);
    }
    CHECK(motor_calls == 8 && legacy_calls == 1);

    setup(0x10001, TOPSPIN_RUMBLE_FEEDBACK);
    TOPSPIN_RUMBLE_WRITER();
    setup(TOPSPIN_RUMBLE_UPDATE, TOPSPIN_RUMBLE_FEEDBACK);
    write_word(TOPSPIN_RUMBLE_FEEDBACK + 4, 0x1234);
    TOPSPIN_RUMBLE_WRITER();
    setup(TOPSPIN_RUMBLE_UPDATE, TOPSPIN_RUMBLE_FEEDBACK);
    write_word(TOPSPIN_RUMBLE_FEEDBACK + 0x60, PAD_HANDLE + 4);
    TOPSPIN_RUMBLE_WRITER();
    setup(TOPSPIN_RUMBLE_UPDATE, TOPSPIN_RUMBLE_FEEDBACK + 1);
    TOPSPIN_RUMBLE_WRITER();
    setup(TOPSPIN_RUMBLE_UPDATE, TOPSPIN_RUMBLE_FEEDBACK + STRIDE * 4);
    TOPSPIN_RUMBLE_WRITER();
    g_esp = 0x04000000;
    TOPSPIN_RUMBLE_WRITER();
    CHECK(motor_calls == 8 && legacy_calls == 7);

#if defined(PREF_HOOK)
    host_status = ERROR_SUCCESS;
    preference(1);
    CHECK(observed_slot == 2 && observed_low == 0x2345 && observed_high == 0x4567);
    preference(0);
    CHECK(observed_slot == 2 && observed_low == 0 && observed_high == 0);
    CHECK(read_word(MIXER_STACK + 4) == 0x3f800000 && read_word(MIXER_STACK + 8) == 0x3f000000);
    preference(1);
    CHECK(motor_calls == 11 && legacy_calls == 7 && observed_low == 0x2345 && observed_high == 0x4567);
#endif
    return EXIT_SUCCESS;
}

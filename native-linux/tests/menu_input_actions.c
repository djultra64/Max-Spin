/* Native read contract at the three verified call sites. Own work: djultra64. */
#include "input/input_host.h"
#include "menu_input_actions.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void TOPSPIN_INPUT_WRAP(void);
enum { STACK = 0x10000, STATE_SIZE = 22 };
static uint8_t memory[TOPSPIN_INPUT_STATE + 5 * STATE_SIZE + 2];
ptrdiff_t g_xbox_mem_offset;
_Thread_local uint32_t g_esp, g_eax;
static unsigned original_calls, host_calls;
static int host_active = 1, connected = 1, selected;
static XBOX_INPUT_STATE sample;

int xbox_HostInputActive(void) { return host_active; }
DWORD xbox_HostInputConsumeFrame(int slot, XBOX_INPUT_STATE *state)
{
    ++host_calls;
    selected = slot;
    if (!connected) return ERROR_DEVICE_NOT_CONNECTED;
    *state = sample;
    return ERROR_SUCCESS;
}

void TOPSPIN_INPUT_SYMBOL(void)
{
    ++original_calls;
    g_eax = 0xfeed1234;
    g_esp += 12;
}

static int poll(uint32_t caller, uint32_t destination, int slot)
{
    const uint32_t call[] = {caller, 1, destination};
    const int direct = slot >= 0;
    const unsigned originals = original_calls, reads = host_calls;
    memset(memory + TOPSPIN_INPUT_STATE - 1, 0x9b, 5 * STATE_SIZE + 2);
    memcpy(memory + STACK, call, sizeof call);
    g_esp = STACK;
    g_eax = 0xdeadbeef;
    selected = -1;
    TOPSPIN_INPUT_WRAP();

    uint8_t expected[5 * STATE_SIZE + 2];
    memset(expected, 0x9b, sizeof expected);
    if (direct) {
        uint8_t *bytes = expected + 1 + slot * STATE_SIZE;
        if (connected) {
            memcpy(bytes, &sample.dwPacketNumber, 4);
            memcpy(bytes + 4, &sample.Gamepad, 18);
        } else memset(bytes, 0, STATE_SIZE);
    }
    const uint32_t status = direct ? (connected ? 0 : ERROR_DEVICE_NOT_CONNECTED) : 0xfeed1234;
    if (g_eax != status || g_esp != STACK + sizeof call ||
        original_calls != originals + !direct || host_calls != reads + direct ||
        selected != slot || memcmp(memory + TOPSPIN_INPUT_STATE - 1, expected, sizeof expected)) {
        fprintf(stderr, "FAIL caller=%x destination=%x slot=%d selected=%d original=%u host=%u\n",
                caller, destination, slot, selected, original_calls, host_calls);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    (void)argv;
    const uint32_t sites[] = { TOPSPIN_INPUT_INIT, TOPSPIN_INPUT_RECONNECT, TOPSPIN_INPUT_UPDATE };
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    sample = (XBOX_INPUT_STATE){123, {0xab, {31, 30, 255, 0, 73, 16, 52, 250},
                                        -32768, 32767, 0, -12}};
    if (topspin_native_input_init("other", 5) || !poll(sites[2], TOPSPIN_INPUT_STATE, -1)) return 1;
    const int ready = topspin_native_input_init("abc", 3);
    if (argc > 1) {
        if (ready || !poll(sites[2], TOPSPIN_INPUT_STATE, -1)) return 1;
        puts("PASS: legacy input override");
        return 0;
    }
    if (!ready || !poll(sites[2] + 1, TOPSPIN_INPUT_STATE, -1) ||
        !poll(sites[2], TOPSPIN_INPUT_STATE + 1, -1) ||
        !poll(sites[2], TOPSPIN_INPUT_STATE + 4 * STATE_SIZE, -1)) return 1;
    host_active = 0;
    if (!poll(sites[2], TOPSPIN_INPUT_STATE, -1)) return 1;
    host_active = 1;
    for (unsigned i = 0; i < 3; ++i)
        for (int slot = 0; slot < 4; ++slot) {
            uint32_t output = TOPSPIN_INPUT_STATE + slot * STATE_SIZE;
            connected = 1;
            if (!poll(sites[i], output, slot)) return 1;
            connected = 0;
            if (!poll(sites[i], output, slot)) return 1;
        }
    puts("PASS: 4 players, 3 call sites, full 22-byte native reports, disconnect and fallbacks");
    return 0;
}

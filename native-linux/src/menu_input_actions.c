/* Shared native controller read for the nine USA images. Own work: djultra64. */
#include "menu_input_actions.h"
#include "menu_pc_sha256.h"
#include "input/input_host.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { STATE_SIZE = 22, PLAYERS = 4, GUEST_RAM_END = 0x04000000 };
_Static_assert(sizeof(XBOX_GAMEPAD) == 18 && offsetof(XBOX_INPUT_STATE, Gamepad) == 4,
               "controller state fields must fit the title's packed buffer");
_Static_assert(TOPSPIN_INPUT_STATE >= 0x10000 &&
               TOPSPIN_INPUT_STATE <= GUEST_RAM_END - PLAYERS * STATE_SIZE,
               "controller slot outside title memory");

extern _Thread_local uint32_t g_esp, g_eax;
extern ptrdiff_t g_xbox_mem_offset;
extern void TOPSPIN_INPUT_REAL(void);
static int direct_input;

int topspin_native_input_init(const void *image, size_t size)
{
    const char *mode = getenv("TOPSPIN_NATIVE_INPUT");
    const char *host = getenv("RECOMP_PAD_HOST");
#ifdef TOPSPIN_INPUT_MENU
    if (!mode) mode = getenv("TOPSPIN_MENU_NATIVE_ACTIONS");
#endif
    direct_input = image && size && xbox_HostInputActive() &&
        (!mode || strcmp(mode, "0") != 0) && (!host || *host != '0') &&
        !getenv("RECOMP_PAD_SCRIPT") && !getenv("RECOMP_PAD_PRESS") &&
        !getenv("RECOMP_PAD_LIVE") && !getenv("RECOMP_INPUT_DIAG") &&
        !getenv("TOPSPIN_CREATOR_INPUT_DIAGNOSTICS") &&
        menu_pc_sha_is(image, size, TOPSPIN_INPUT_SHA256);
    return direct_input;
}

void TOPSPIN_INPUT_WRAP(void)
{
    /* Only the three verified reads of the four player buffers use this ABI.
     * Unknown calls and scripted USB diagnostics keep their original path. */
    uint32_t call[3];
    if (direct_input && g_xbox_mem_offset && g_esp >= 0x10000 &&
        g_esp <= GUEST_RAM_END - sizeof call && xbox_HostInputActive()) {
        memcpy(call, (const void *)((uintptr_t)g_xbox_mem_offset + g_esp), sizeof call);
        const uint32_t offset = call[2] - TOPSPIN_INPUT_STATE;
        if (offset < PLAYERS * STATE_SIZE && offset % STATE_SIZE == 0 &&
            (call[0] == TOPSPIN_INPUT_INIT || call[0] == TOPSPIN_INPUT_RECONNECT ||
             call[0] == TOPSPIN_INPUT_UPDATE)) {
            XBOX_INPUT_STATE state = {0};
            DWORD result = xbox_HostInputConsumeFrame((int)(offset / STATE_SIZE), &state);
            uint8_t *dst = (uint8_t *)((uintptr_t)g_xbox_mem_offset + call[2]);
            /* Host ABI padding after the right stick belongs to the next
             * player in title memory. No USB packet or handle is read here. */
            if (result == ERROR_SUCCESS) {
                memcpy(dst, &state.dwPacketNumber, 4);
                memcpy(dst + 4, &state.Gamepad, sizeof state.Gamepad);
            } else {
                memset(dst, 0, STATE_SIZE);
            }
            g_eax = result;
            g_esp += sizeof call; /* stdcall ret 8 */
            return;
        }
    }
    TOPSPIN_INPUT_REAL();
}

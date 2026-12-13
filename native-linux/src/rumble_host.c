/* Gamepad output for the nine verified USA images. Own work: djultra64. */
#include "rumble_host.h"
#include "input/input_host.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    PLAYERS = 4,
    GUEST_RAM_END = 0x04000000,
    FEEDBACK_STRIDE = 0xdc,
    FEEDBACK_EVENT = 4,
    FEEDBACK_LOW = 0x42,
    FEEDBACK_HIGH = 0x44,
    SLOT_HANDLE = 0x60
};
_Static_assert(TOPSPIN_RUMBLE_FEEDBACK >= 0x10000 &&
               TOPSPIN_RUMBLE_FEEDBACK <= GUEST_RAM_END - PLAYERS * FEEDBACK_STRIDE,
               "feedback outside title memory");

extern _Thread_local uint32_t g_eax, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern void TOPSPIN_RUMBLE_REAL(void);
static int direct_rumble;

int topspin_native_rumble_init(int native_input)
{
    const char *mode = getenv("TOPSPIN_NATIVE_RUMBLE");
    const char *port = getenv("RECOMP_PAD_PORT");
    /* The same verified image, input owner and default player order gate
     * both directions. The diagnostic hub may rotate its root ports. */
    direct_rumble = native_input && (!mode || strcmp(mode, "1") == 0) &&
                    (!port || !*port) && xbox_HostInputUsesSdl();
    return direct_rumble;
}

void TOPSPIN_RUMBLE_WRAP(void)
{
    uint32_t call[3]; /* return address, XID handle, feedback pointer */
    if (direct_rumble && g_xbox_mem_offset && g_esp >= 0x10000 &&
        g_esp <= GUEST_RAM_END - sizeof call) {
        memcpy(call, (const void *)((uintptr_t)g_xbox_mem_offset + g_esp), sizeof call);
        const uint32_t offset = call[2] - TOPSPIN_RUMBLE_FEEDBACK;
        if (call[1] && offset < PLAYERS * FEEDBACK_STRIDE && offset % FEEDBACK_STRIDE == 0 &&
            (call[0] == TOPSPIN_RUMBLE_STOP || call[0] == TOPSPIN_RUMBLE_UPDATE)) {
            uint8_t *feedback = (uint8_t *)((uintptr_t)g_xbox_mem_offset + call[2]);
            uint32_t event, handle;
            memcpy(&event, feedback + FEEDBACK_EVENT, sizeof event);
            memcpy(&handle, feedback + SLOT_HANDLE, sizeof handle);
            /* Other callers or completion events require the original
             * XID submission semantics. The title's own calls use no event. */
            if (!event && handle == call[1]) {
                uint16_t low, high;
                memcpy(&low, feedback + FEEDBACK_LOW, sizeof low);
                memcpy(&high, feedback + FEEDBACK_HIGH, sizeof high);
                uint32_t status = xbox_HostInputRumble((int)(offset / FEEDBACK_STRIDE), low, high);
                memcpy(feedback, &status, sizeof status);
                g_eax = status;
                g_esp += sizeof call; /* stdcall ret 8 */
                return;
            }
        }
    }
    TOPSPIN_RUMBLE_REAL();
}

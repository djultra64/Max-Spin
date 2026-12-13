/* PC controller enumeration and port handles for the nine USA images.
 * Own work: djultra64. */
#ifndef TOPSPIN_PORT_HOST_H
#define TOPSPIN_PORT_HOST_H

#include <stddef.h>

/* TOPSPIN_NATIVE_PORTS=1 (default, keep assigned player slots), =live (track
 * unplug as well as arrival), or =0 (compatibility). Returns 1 when the
 * title's XInitDevices, XGetDevices, XGetDeviceChanges, XInputOpen, XInputClose and
 * XInputGetCapabilities calls for gamepads are answered from the PC devices.
 * The first change query announces preconnected pads to the title.
 * native_input and native_rumble are the two init results: the handles made
 * here are only meaningful to those two adapters. Call after guest memory is
 * mapped. */
int topspin_native_ports_init(const void *image, size_t size,
                              int native_input, int native_rumble);
/* Start a compatibility hub only for a non-native path or a caller outside
 * the verified initialization sequence. The native pad path needs no USB. */
void topspin_controller_transport(void (*start_compatibility)(void));

#endif

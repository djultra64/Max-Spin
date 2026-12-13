/* Completion of the USA display queue on the PC scheduler. djultra64. */
#ifndef TOPSPIN_PC_FRAME_QUEUE_H
#define TOPSPIN_PC_FRAME_QUEUE_H
#include <stdint.h>

int topspin_frame_queue_init(int verified);
#ifdef TOPSPIN_DISPLAY_HANDLER
int topspin_display_init(uint32_t device_pointer);
#endif
/* Returns zero without consuming a slot when the call is not recognized. */
int topspin_complete_frames(uint32_t displayed_address);
/* The render owner applies the latest complete red, green and blue curves. */
int topspin_take_display_curve(uint8_t rgb[768]);

#endif

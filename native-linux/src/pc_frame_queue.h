/* Completion of the USA display queue on the PC scheduler. djultra64. */
#ifndef TOPSPIN_PC_FRAME_QUEUE_H
#define TOPSPIN_PC_FRAME_QUEUE_H
#include <stdint.h>

/* Wave 2 can tag playback on the guest thread. Zero restores interval-based
 * classification. All other samples come from the single render owner. */
void pc_frame_stats_set_phase(int replay);
uint32_t nv2a_pb_frame_timing(uint64_t *exec_ns);
void pc_frame_stats_present(const char *image, uint64_t now, uint32_t interval,
                            uint64_t exec_ns, uint64_t fence_ns, uint32_t shaders,
                            uint32_t pipelines, int accepted);
void pc_frame_stats_report(const char *image);

int topspin_frame_queue_init(int verified);
#ifdef TOPSPIN_DISPLAY_HANDLER
int topspin_display_init(uint32_t device_pointer);
#endif
/* Returns zero without consuming a slot when the call is not recognized. */
int topspin_complete_frames(uint32_t displayed_address);
/* The render owner applies the latest complete red, green and blue curves. */
int topspin_take_display_curve(uint8_t rgb[768]);

#endif

/**
 * XAudio2 Audio Output Backend
 */
#ifndef APU_XAUDIO2_H
#define APU_XAUDIO2_H

#include <stdint.h>

/* Initialize XAudio2. Returns 1 on success, 0 on failure. */
int xa2_init(void);

/* Shut down XAudio2 and release all resources. */
void xa2_shutdown(void);

/* Returns 1 if XAudio2 is active. */
int xa2_is_active(void);

/* Submit interleaved stereo 16-bit PCM. Count is in stereo frames. */
int xa2_submit_samples(const int16_t *samples, int num_samples);

/* Get the preferred buffer size in samples. */
int xa2_get_buffer_size(void);

typedef struct {
    uint64_t submitted_frames;
    unsigned dropped_buffers;
    unsigned starvation_events;
} Xa2QueueStats;

/* Read and clear the interval counters. Call from the submission thread. */
Xa2QueueStats xa2_take_queue_stats(void);

#endif /* APU_XAUDIO2_H */

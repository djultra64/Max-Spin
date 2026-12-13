/* Batch already mixed 48 kHz stereo PCM for the host device. djultra64. */
#ifndef APU_PCM_BATCH_H
#define APU_PCM_BATCH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { APU_PCM_MAX_FRAMES = 2048 };

typedef struct {
    int16_t samples[APU_PCM_MAX_FRAMES * 2];
    size_t used;
} ApuPcmBatch;

typedef void (*ApuPcmSubmit)(void *opaque, const int16_t *samples, size_t frames);

/* The device's block size stays fixed while it is open. The callback
 * consumes the block synchronously and may copy it to a device buffer. */
static inline void apu_pcm_batch_push(ApuPcmBatch *batch, size_t block_frames,
                                      const int16_t *samples, size_t frames,
                                      ApuPcmSubmit submit, void *opaque)
{
    if (!block_frames || block_frames > APU_PCM_MAX_FRAMES || batch->used >= block_frames)
        return;

    while (frames) {
        const size_t available = block_frames - batch->used;
        const size_t copy = frames < available ? frames : available;
        memcpy(batch->samples + batch->used * 2, samples, copy * 2 * sizeof *samples);
        batch->used += copy;
        samples += copy * 2;
        frames -= copy;
        if (batch->used == block_frames) {
            submit(opaque, batch->samples, block_frames);
            batch->used = 0;
        }
    }
}

#endif

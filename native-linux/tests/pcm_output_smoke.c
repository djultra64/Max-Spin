/* Native PCM backend smoke with synthetic stereo samples. djultra64. */
#include "apu_xaudio2.h"
#include "apu_pcm_batch.h"

#include <inttypes.h>
#include <stdio.h>

typedef struct {
    size_t frames;
    size_t block_size;
    int mismatch;
} BatchCheck;

static void check_pcm_block(void *opaque, const int16_t *data, size_t frames)
{
    BatchCheck *check = opaque;
    if (frames != check->block_size)
        check->mismatch = 1;
    for (size_t i = 0; i < frames; ++i) {
        int16_t expected = (int16_t)(check->frames + i);
        if (data[2 * i] != expected || data[2 * i + 1] != -expected)
            check->mismatch = 1;
    }
    check->frames += frames;
}

static int exercise_batch(size_t block_size)
{
    enum { CHUNK = 256, TOTAL = 4096 };
    ApuPcmBatch batch = {0};
    BatchCheck check = {.block_size=block_size};
    int16_t input[CHUNK * 2];
    for (size_t first = 0; first < TOTAL; first += CHUNK) {
        for (size_t i = 0; i < CHUNK; ++i) {
            input[2 * i] = (int16_t)(first + i);
            input[2 * i + 1] = (int16_t)-input[2 * i];
        }
        apu_pcm_batch_push(&batch, block_size, input, CHUNK, check_pcm_block, &check);
        if (check.mismatch || check.frames != (first + CHUNK) / block_size * block_size)
            return 0;
    }
    return batch.used == TOTAL % block_size;
}

static int exercise_output(void)
{
    enum { FRAMES = 1024, CHANNELS = 2 };
    int16_t tone[FRAMES * CHANNELS];
    for (int frame = 0; frame < FRAMES; ++frame) {
        /* A bounded triangle wave with opposite stereo phases. */
        const int phase = frame % 96;
        tone[frame * CHANNELS] = (int16_t)((phase < 48 ? phase : 96 - phase) - 24);
        tone[frame * CHANNELS + 1] = (int16_t)-tone[frame * CHANNELS];
    }

    if (!xa2_init()) return 0;
    const int frames = xa2_get_buffer_size();
    int success = 0;
    if (frames < 1 || frames > FRAMES || xa2_submit_samples(NULL, 0)) goto done;

    unsigned accepted = 0;
    enum { SUBMISSIONS = 16 };
    for (unsigned i = 0; i < SUBMISSIONS; ++i)
        accepted += xa2_submit_samples(tone, frames) != 0;

    const Xa2QueueStats stats = xa2_take_queue_stats();
    const Xa2QueueStats after = xa2_take_queue_stats();
    if (!accepted || stats.submitted_frames != (uint64_t)accepted * (unsigned)frames ||
        stats.dropped_buffers != SUBMISSIONS - accepted ||
        after.submitted_frames || after.dropped_buffers) goto done;
    printf("PCM: accepted %" PRIu64 " stereo frames, refused %u buffers\n",
           stats.submitted_frames, stats.dropped_buffers);
    success = 1;
done:
    xa2_shutdown();
    return success && !xa2_is_active();
}

int main(void)
{
    if (!exercise_batch(1024) || !exercise_batch(2048) || !exercise_batch(1000)) {
        fputs("FAIL: PCM block boundaries or sample order\n", stderr);
        return 1;
    }
    puts("PASS: PCM frame order and block boundaries");
    if (!exercise_output() || !exercise_output()) {
        fputs("FAIL: native PCM output contract\n", stderr);
        return 1;
    }
    puts("PASS: PCM submission, counters, shutdown and restart");
    return 0;
}

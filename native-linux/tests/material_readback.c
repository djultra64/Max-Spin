/* Synthetic red/green test: a failed GPU readback must reject the coherent
 * source instead of publishing the zeroed staging buffer. Own work: djultra64.
 *
 * Real code under test (compiled unchanged):
 *   - d3d8_vk_coherence.inc: production readback and identity checks
 *   - material_producer_capture.c, material_coherence_bridge.c,
 *     material_coherence.c (the save-side commit into guest memory)
 * Only the GPU, the kernel allocator and the executor queue are stubs.
 * All data is invented: a 16x16 gradient, fake addresses and identities. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "resource_coherence_backend.h"
#include "resource_epoch_api.h"
#include "resource_mip_layout.h"
#include "nv2a_executor_job.h"
#include "material_coherence_bridge.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Stub renderer and kernel state ------------------------------------ */
typedef uint64_t VkImage;
typedef struct {
    struct { uint32_t width, height, color_pitch, format; } desc;
    int depth_only;
    struct { VkImage img; } tex;
    struct { uint64_t written; } life;
} RtColor;
typedef struct { uint64_t content_version, storage_identity; } VksSource;
static struct { int ready; } vk = {1};
static int sn_versions;
static RtColor target = {{16, 16, 64, 0x0128u}, 0, {1}};
static VksSource registry = {9, 5};
static int executor_owner, readback_mode = 1, classification = -1, readbacks;
#define EPOCH 7u
#define W 16u
#define H 16u
#define BYTES (W * H * 4u)

static int sn_accessible(void) { return 1; }
static int completed = 1;
static int frame_submit(void) { return completed; }
static RtColor *rt_find(uint32_t address) { (void)address; return &target; }
static int rt_color_reused(const RtColor *color) { (void)color; return 0; }
static VksSource *vkr_image(int *versions, VkImage image)
{
    (void)versions;
    return image == target.tex.img ? &registry : NULL;
}
int rjp_enabled(void) { return 1; }
int rjp_cpu_classify(uint32_t address, uint32_t bytes, uint64_t epoch)
{
    (void)address; (void)bytes; (void)epoch;
    return classification;
}
int rjp_query(const RjpQuery *q, RjpProof *out)
{
    *out = (RjpProof){1, q->guest_epoch, q->allocation, q->contents, 3, 2};
    return 1;
}
int rjp_query_diagnostic(const RjpQuery *q, RjpQueryDiagnostic *out)
{
    (void)q;
    memset(out, 0, sizeof *out);
    return 1;
}
int xbox_ContiguousEpoch(uint32_t address, uint32_t bytes, uint32_t *base,
                         uint32_t *size, uint64_t *epoch)
{
    (void)bytes;
    *base = address;
    *size = BYTES;
    *epoch = EPOCH;
    return 1;
}
int xbox_Nv2aDrainSnapshot(XboxNv2aDrainState *out)
{
    *out = (XboxNv2aDrainState){0x1000, 0x1000};
    return 1;
}
/* Same contract as the real function: 1 copied, 0 refused, -1 failed (for
 * example the host-visible staging buffer could not be allocated). */
int d3d8_vk_rt_readback(uint32_t address, void *rgba, uint32_t pitch)
{
    (void)address;
    readbacks++;
    if (readback_mode != 1)
        return readback_mode;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++) {
            unsigned char *p = (unsigned char *)rgba + (size_t)y * pitch + 4u * x;
            p[0] = (unsigned char)(x * 16u);
            p[1] = (unsigned char)(y * 16u);
            p[2] = 0x80;
            p[3] = 0xff;
        }
    return 1;
}

#include "d3d8_vk_coherence.inc"

/* ---- Stub executor: run the job synchronously as the owner ------------- */
int nv2a_executor_is_owner(void) { return executor_owner; }
int nv2a_executor_invoke_drained(Nv2aExecutorWork work, const void *input,
                                 uint32_t input_bytes, void *output,
                                 uint32_t output_bytes, uint32_t timeout_ms,
                                 int *callback_result)
{
    (void)timeout_ms;
    executor_owner = 1;
    int result = work(input, input_bytes, output, output_bytes);
    executor_owner = 0;
    if (callback_result)
        *callback_result = result;
    return NV2A_EXECUTOR_DONE;
}

/* ---- Synthetic guest texture (level 0 of a swizzled A8R8G8B8 parent) --- */
extern int topspin_creator_material_producer_capture(const McLock *, McSnapshot *,
                                                     unsigned char *, size_t);
static unsigned char guest_pixels[BYTES];
static McLock lock;

static void build_fixture(void)
{
    uint32_t data = 0x01000000u; /* invented physical address */
    uint32_t format = (6u << 8) | 0x20u | (1u << 16) | (4u << 20) | (4u << 24);
    uint32_t parent_resource = 0x00300000u;
    uint32_t parent[5] = {0x00040001u, data, 0, format, 0};
    uint32_t surface[6] = {0x00050001u, data, 0, format, 0, parent_resource};

    memset(&lock, 0, sizeof lock);
    lock.resource = 0x00200000u;
    lock.data = data;
    lock.bits = 0x80000000u | data;
    lock.format = 6;
    lock.width = W;
    lock.height = H;
    lock.pitch = W * 4u;
    lock.caller = 0x7b93cu; /* one of the original encoder callers */
    memcpy(lock.header, surface, sizeof lock.header);
    memcpy(lock.parent_header, parent, sizeof lock.parent_header);
    lock.memory_epoch = EPOCH;
}

static int revalidate(void *context, McLock *current, void **destination,
                      size_t *capacity)
{
    (void)context;
    *current = lock;
    *destination = guest_pixels;
    *capacity = sizeof guest_pixels;
    return 1;
}

static int failures;
#define CHECK(condition, message)                                   \
    do {                                                            \
        if (condition) printf("  ok    %s\n", message);             \
        else { printf("  FAIL  %s\n", message); failures++; }       \
    } while (0)

static int all_bytes(const void *buffer, size_t n, unsigned char value)
{
    const unsigned char *p = buffer;
    while (n--)
        if (*p++ != value)
            return 0;
    return 1;
}

/* Save-side path: producer capture -> bridge -> mc_commit into guest memory. */
static int transfer(int mode, int class_result)
{
    readback_mode = mode;
    classification = class_result;
    readbacks = 0;
    memset(guest_pixels, 0xab, sizeof guest_pixels);
    return mc_bridge_transfer(&lock, revalidate, NULL);
}

int main(void)
{
#ifdef _WIN32
    if (_putenv_s("TOPSPIN_CREATOR_MATERIAL_COHERENCE", "1")) return 2;
#else
    if (setenv("TOPSPIN_CREATOR_MATERIAL_COHERENCE", "1", 1)) return 2;
#endif
    build_fixture();
    if (!mc_bridge_configure(topspin_creator_material_producer_capture)) {
        puts("bridge configuration failed");
        return 2;
    }

    puts("readback succeeds");
    int result = transfer(1, -1);
    CHECK(result == 1 && readbacks == 1, "committed (1)");
    /* Morton texel 3 is (x=1,y=1); guest order is B,G,R,A. */
    CHECK(guest_pixels[12] == 0x80 && guest_pixels[13] == 16 &&
          guest_pixels[14] == 16 && guest_pixels[15] == 0xff,
          "guest memory holds the GPU pixels");

    puts("GPU work has not completed");
    completed = 0;
    result = transfer(1, -1);
    CHECK(result == -1 && !readbacks && all_bytes(guest_pixels, sizeof guest_pixels, 0xab),
          "do not publish pixels from an incomplete submission");
    completed = 1;

    puts("readback fails (-1, e.g. staging allocation)");
    result = transfer(-1, -1);
    printf("  info  transfer result=%d, guest zeroed=%d\n", result,
           all_bytes(guest_pixels, sizeof guest_pixels, 0));
    CHECK(result == -1, "source rejected before publication");
    CHECK(all_bytes(guest_pixels, sizeof guest_pixels, 0xab),
          "guest memory untouched");

    puts("readback refused (0)");
    result = transfer(0, -1);
    CHECK(result == -1 && all_bytes(guest_pixels, sizeof guest_pixels, 0xab),
          "rejected, guest memory untouched");

    puts("retry after a refused read");
    result = transfer(1, -1);
    CHECK(result == 1 && readbacks == 1 && guest_pixels[12] == 0x80 &&
          guest_pixels[13] == 16 && guest_pixels[14] == 16 &&
          guest_pixels[15] == 0xff, "fresh pixels on retry");

    puts("never written by the GPU");
    result = transfer(-1, 0);
    CHECK(result == 2 && readbacks == 0 &&
          all_bytes(guest_pixels, sizeof guest_pixels, 0xab),
          "accepted as CPU data (2) without readback");

    puts("backend call and diagnostic");
    RjpQuery q = {0};
    q.resource = 0x00300000u;
    memcpy(q.header, lock.parent_header, sizeof lock.parent_header);
    q.resolved_data = lock.bits;
    q.width = W;
    q.height = H;
    q.pitch = W * 4u;
    q.format = 6;
    q.guest_epoch = EPOCH;
    unsigned char out[BYTES];
    D3D8VkCoherenceProof proof, untouched;
    D3D8VkCoherenceDiagnostic diagnostic;
    memset(out, 0xcd, sizeof out);
    memset(&proof, 0x5a, sizeof proof);
    memset(&untouched, 0x5a, sizeof untouched);
    memset(&diagnostic, 0, sizeof diagnostic);
    readback_mode = -1;
    classification = -1;
    executor_owner = 1;
    cd_enabled = 1;
    d3d8_vk_coherence_diagnostic_scope(&diagnostic);
    int read = d3d8_vk_coherence_read(&q, out, BYTES, &proof);
    d3d8_vk_coherence_diagnostic_scope(NULL);
    int source = d3d8_vk_coherence_source(&q, out, BYTES, &proof);
    executor_owner = 0;
    CHECK(read == 0, "coherence_read returns 0");
    CHECK(source == -1, "coherence_source returns -1");
    CHECK(all_bytes(out, sizeof out, 0xcd) &&
          !memcmp(&proof, &untouched, sizeof proof),
          "caller buffer and proof preserved (header contract)");
    CHECK(diagnostic.stage == MCD_READBACK, "diagnostic stage is MCD_READBACK");

    printf("%s material readback (%d failed)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}

/* Completion of the USA display queue on the PC scheduler. djultra64. */
#ifndef TOPSPIN_PC_FRAME_QUEUE_H
#define TOPSPIN_PC_FRAME_QUEUE_H
#include <stdint.h>

/* Guest publishes the phase separately from the executor's actual interval. */
typedef enum {
    PC_FRAME_LIVE, PC_FRAME_REPLAY, PC_FRAME_SCENE, PC_FRAME_INTRO,
    PC_FRAME_STARTUP, PC_FRAME_SCENE30, PC_FRAME_PHASES
} PcFramePhase;
enum { PC_EXEC_HISTORY = 240 };
typedef struct {
    uint64_t total;
    unsigned count;
    uint64_t ns[PC_EXEC_HISTORY]; /* newest first */
} PcExecHistory;
void pc_frame_stats_set_phase(PcFramePhase phase);
void pc_frame_stats_history(PcFramePhase phase, unsigned limit, PcExecHistory *out);
uint32_t nv2a_pb_frame_timing(uint64_t *exec_ns);
void pc_frame_stats_present(const char *image, uint64_t now, uint32_t interval,
                            uint64_t exec_ns, uint64_t fence_ns, uint32_t shaders,
                            uint32_t pipelines, int accepted);
void pc_frame_stats_report(const char *image);

/* ---- Frames joined by tag ----------------------------------------------
 * Only forward declarations of the SDK types here: standalone clients build
 * this pair of files without the SDK include path. Q itself never calls the
 * SDK. main.c registers the callbacks and forwards the renderer's events. */
#define PC_FRAME_STATS_VERSION 1u
struct PcFrameTag;                      /* kernel/pc_frame_tag.h */
struct PcFrameCallbacks;                /* kernel/pc_frame_tag.h */
struct PcVkFrameEvent;                  /* d3d/pc_vulkan.h */

/* PcFrameTag.image, in the order of config/images.json. */
typedef enum {
    PC_IMAGE_UNKNOWN, PC_IMAGE_BOOT, PC_IMAGE_MENU, PC_IMAGE_GAME, PC_IMAGE_CAREER,
    PC_IMAGE_TRAINING, PC_IMAGE_PLAYER_CREATOR, PC_IMAGE_SHOP, PC_IMAGE_ONLINE, PC_IMAGE_STOP
} PcFrameImage;

/* Why the guest produced no commands for an update serial it consumed. */
typedef enum {
    PC_FRAME_OMIT_DEADLINE = 1,         /* the next whole step was threatened */
    PC_FRAME_OMIT_HELD                  /* no safe intermediate pose for this pair */
} PcFrameOmission;

/* PcFrameSample.missed */
enum {
    PC_FRAME_MISS_SERVICE = 1u << 0,    /* work still pending at its scheduled deadline */
    PC_FRAME_MISS_GPU     = 1u << 1,    /* measured GPU time above the requested period */
    PC_FRAME_READY_UNKNOWN = 1u << 2    /* readiness not measured: not a miss, not a success */
};

/* One presentation of a sequence. Times are on the clock of pc_frame_tag.h,
 * UINT64_MAX if unknown. */
typedef struct {
    uint64_t ordinal;                   /* from 1 in the sequence, without gaps */
    uint64_t present_id;                /* logical presentation, 0 if unknown */
    uint64_t deadline_ns;               /* scheduled deadline from the fixed phase origin */
    uint64_t service_ns;                /* serialized critical path without pacing waits */
    uint64_t gpu_ns;                    /* measured GPU time of all its submissions */
    int64_t debt_ns;                    /* elapsed minus expected foreground time, positive is late */
    uint32_t update;                    /* guest update serial, 0 if unknown */
    uint32_t phase;                     /* PC_TAG_PHASE_* */
    uint32_t flags;                     /* flags of the tag, with discontinuities */
    uint32_t interval;                  /* actual requested vblanks, 0 if unknown */
    uint32_t missed;                    /* PC_FRAME_MISS_* and PC_FRAME_READY_UNKNOWN */
    int32_t result;                     /* PcVkResult */
} PcFrameSample;

/* Guest update thread. Opens tag->sequence before its first update is marked.
 * Returns 1 if tracked, 0 if refused. The caller continues either way. */
int pc_frame_sequence_begin(const struct PcFrameTag *tag);
/* Guest update thread. Nothing after last_update belongs to the sequence. Its
 * report waits until the last submission retires. */
void pc_frame_sequence_end(uint32_t sequence, uint32_t last_update);
/* Guest update thread. Presentations with an ordinal above `after`, oldest
 * first and at most `limit` of the last PC_EXEC_HISTORY. A sample appears
 * once its GPU work retired. Returns the number copied. */
unsigned pc_frame_sequence_samples(uint32_t sequence, uint64_t after,
                                   PcFrameSample *out, unsigned limit);
/* Guest update thread. Explains the serial in tag->update that will never
 * reach the renderer. */
void pc_frame_omitted(const struct PcFrameTag *tag, PcFrameOmission reason);

/* Host thread, before the guest starts. Callbacks for pc_frame_tag_register,
 * NULL if there are none. The table is static. */
const struct PcFrameCallbacks *pc_frame_host_callbacks(void);
/* Render owner. One event drained from pc_vk_frame_events, in order. */
void pc_frame_gpu_event(const struct PcVkFrameEvent *event);

#ifdef TOPSPIN_PC_COMMANDS
/* Host glue. Consume the executor's one-shot identity, then attach the
 * independent SDL timestamp before draining any returned events. */
uint64_t pc_frame_take_present(void);
void pc_frame_post_return(uint64_t sdl_ns, uint64_t exec_ns, uint32_t shaders,
                          uint32_t pipelines, int result);
void pc_frame_drain_done(uint64_t lost);
/* The end, with a picture kept that the window will not get any more. */
void pc_frame_kept_lost(void);
/* Host event thread. Print at most one pending diagnostic snapshot. */
void pc_frame_poll_report(void);
uint64_t pc_frame_clock_ns(void);
void pc_frame_worker_start(const char *image, uint32_t generation, uint32_t leg,
                           uint64_t start_ns);
void pc_frame_worker_finish(uint64_t shutdown_ns, uint64_t vk_done_ns, uint64_t endpoints[2]);
void pc_frame_visible(int visible);
/* Repeat the last image instead of the one that update draws. The guest update
 * thread asks before the title requests that swap. The render owner takes the
 * answer once, when the image is complete, and tells if it could. */
void pc_frame_hold(uint32_t update);
int pc_frame_take_hold(void);
void pc_frame_held(void);
#endif

int topspin_frame_queue_init(int verified);
#ifdef TOPSPIN_DISPLAY_HANDLER
int topspin_display_init(uint32_t device_pointer);
int topspin_frame_pump(uint32_t request);
#endif
/* Returns zero without consuming a slot when the call is not recognized. */
int topspin_complete_frames(uint32_t displayed_address);
/* The render owner applies the latest complete red, green and blue curves. */
int topspin_take_display_curve(uint8_t rgb[768]);

#endif

/* Identity of guest work from its update to the displayed image, and the
 * optional host callbacks that receive it. Own work: djultra64.
 *
 * Everything is passed by value or valid only during the call. No guest
 * pointers. No dependency on host symbols: the host registers callbacks.
 * All functions here have their single definition in pc_commands.c.
 *
 * Every *_ns value is on the system monotonic clock in nanoseconds:
 * QueryPerformanceCounter converted by its frequency on Windows and
 * CLOCK_MONOTONIC on Linux. It is comparable between worker processes. */
#ifndef PC_FRAME_TAG_H
#define PC_FRAME_TAG_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PC_FRAME_TAG_VERSION 7u
#define PC_FRAME_NS_UNKNOWN UINT64_MAX  /* a time or duration that was not measured */

/* Phase of the guest update that produced the work. Never inferred later. */
enum {
    PC_TAG_PHASE_UNKNOWN,
    PC_TAG_PHASE_STARTUP,               /* worker start to its first interactive or match update */
    PC_TAG_PHASE_LOAD,                  /* loading, including the pan while data still arrives */
    PC_TAG_PHASE_INPUT_WAIT,            /* loaded, waiting for the player (PRESS START) */
    PC_TAG_PHASE_INTRO,                 /* fly-over or walk-on, neither loading nor waiting */
    PC_TAG_PHASE_LIVE,                  /* live play and ordinary interactive screens */
    PC_TAG_PHASE_REACTION,              /* scene between points */
    PC_TAG_PHASE_WIPE,                  /* wipe into or out of a replay or scene */
    PC_TAG_PHASE_REPLAY,                /* replay playback */
    PC_TAG_PHASE_PAUSED,                /* guest pause */
    PC_TAG_PHASE_TRANSITION,            /* cut between phases that belongs to neither */
    PC_TAG_PHASE_SUSPENDED,             /* no foreground output, for example a minimized window */
    PC_TAG_PHASES
};

enum {
    PC_BALL_TRAILS = 10, PC_TRAIL_RING = 40, PC_TRAIL_SAMPLES = 9,
    PC_BALL_LIGHTS = 8,
    PC_BALL_VISIBLE = 0, PC_BALL_SHADOW, PC_BALL_CAST,
    PC_BALL_TRAIL = PC_BALL_CAST + PC_BALL_LIGHTS,
    PC_BALL_GROUPS = PC_BALL_TRAIL + PC_BALL_TRAILS
};

/* Pass numbers published by the scene adapter. A known overlay keeps
 * the new original's geometry, including the border of an inset. */
enum {
    PC_TAG_PASS_NONE, PC_TAG_PASS_SCENE, PC_TAG_PASS_OVERLAY,
    PC_TAG_PASS_BALL,                    /* visible model, world available for this update and view */
    PC_TAG_PASS_BALL_HELD,               /* same traversal without a confirmed position */
    PC_TAG_PASS_BALL_SHADOW,             /* projection of that model onto the court */
    PC_TAG_PASS_BALL_SHADOW_HELD,
    PC_TAG_PASS_BALL_TRAIL,              /* ten depth-sorted slots, never a temporal identity */
    PC_TAG_PASS_BALL_TRAIL_HELD = PC_TAG_PASS_BALL_TRAIL + PC_BALL_TRAILS,
    PC_TAG_PASS_TRAINING_MODEL,          /* five visits including the separate racket traversal */
    PC_TAG_PASS_TRAINING_CAST = PC_TAG_PASS_TRAINING_MODEL + 5,
    PC_TAG_PASS_TRAINING_END = PC_TAG_PASS_TRAINING_CAST + 2 * 9, /* simple or up to eight lights */
    PC_TAG_PASS_BALL_CAST = PC_TAG_PASS_TRAINING_END,
    PC_TAG_PASS_BALL_CAST_HELD = PC_TAG_PASS_BALL_CAST + PC_BALL_LIGHTS
};

enum { PC_TRAINING_PROJECTIONS = (PC_TAG_PASS_TRAINING_END - PC_TAG_PASS_TRAINING_CAST) / 2 };

static inline unsigned pc_ball_group(uint32_t pass)
{
    if (pass == PC_TAG_PASS_BALL || pass == PC_TAG_PASS_BALL_HELD) return PC_BALL_VISIBLE;
    if (pass == PC_TAG_PASS_BALL_SHADOW || pass == PC_TAG_PASS_BALL_SHADOW_HELD) return PC_BALL_SHADOW;
    if (pass == PC_TAG_PASS_BALL_CAST_HELD) return PC_BALL_CAST;
    if (pass >= PC_TAG_PASS_BALL_CAST && pass < PC_TAG_PASS_BALL_CAST_HELD)
        return PC_BALL_CAST + (pass - PC_TAG_PASS_BALL_CAST);
    if (pass == PC_TAG_PASS_BALL_TRAIL_HELD) return PC_BALL_TRAIL;
    if (pass >= PC_TAG_PASS_BALL_TRAIL && pass < PC_TAG_PASS_BALL_TRAIL_HELD)
        return PC_BALL_TRAIL + (pass - PC_TAG_PASS_BALL_TRAIL);
    return PC_BALL_GROUPS;
}

static inline int pc_ball_held(uint32_t pass)
{
    return pass == PC_TAG_PASS_BALL_HELD || pass == PC_TAG_PASS_BALL_SHADOW_HELD ||
           pass == PC_TAG_PASS_BALL_TRAIL_HELD || pass == PC_TAG_PASS_BALL_CAST_HELD;
}

/* PcFrameTag.valid. A field whose bit is clear is unknown and must read zero. */
enum {
    PC_TAG_HAS_WORKER      = 1u << 0,   /* generation, image and leg */
    PC_TAG_HAS_PHASE       = 1u << 1,
    PC_TAG_HAS_SEQUENCE    = 1u << 2,
    PC_TAG_HAS_UPDATE      = 1u << 3,
    PC_TAG_HAS_SHOT        = 1u << 4,
    PC_TAG_HAS_VIEW        = 1u << 5,
    PC_TAG_HAS_VIEW_COUNT  = 1u << 6,
    PC_TAG_HAS_PASS        = 1u << 7,
    PC_TAG_HAS_ACTOR       = 1u << 8,
    PC_TAG_HAS_PUBLICATION = 1u << 9,
    PC_TAG_HAS_RANGE       = 1u << 10,  /* wrap, packet_begin and packet_end */
    PC_TAG_HAS_INTERVAL    = 1u << 11,
    PC_TAG_HAS_FLIP        = 1u << 12,
    PC_TAG_HAS_PRESENT     = 1u << 13
};

/* PcFrameTag.flags. Neither WHOLE nor INTERMEDIATE means unknown. */
enum {
    PC_TAG_WHOLE          = 1u << 0,    /* authoritative original step */
    PC_TAG_INTERMEDIATE   = 1u << 1,    /* visual sample between two original steps */
    PC_TAG_DISCONTINUITY  = 1u << 2,    /* first update after a cut, seek, skip or resume */
    PC_TAG_VERIFIED_SCENE = 1u << 3,    /* view and pass come from a verified match scene, not the HUD */
    /* Joined work disagreed: the disagreeing fields are cleared. The draws of an
     * image disagree only if two of them claim different values. One that leaves
     * a field unknown does not deny it. */
    PC_TAG_MIXED          = 1u << 4,
    /* The view of this work is a small one that shows another shot than in the
     * update before, or that was not there. Of the work alone, never of a
     * whole presentation. */
    PC_TAG_VIEW_CUT       = 1u << 5
};

typedef struct PcFrameTag {
    uint64_t present_id;    /* C: logical presentation, from 1, never reused in a worker */
    uint32_t version;       /* PC_FRAME_TAG_VERSION */
    uint32_t valid;         /* PC_TAG_HAS_* */
    uint32_t flags;         /* PC_TAG_WHOLE and following */
    uint32_t generation;    /* A: worker start number in this session, from 1 */
    uint32_t image;         /* A: opaque host image number, nonzero */
    uint32_t leg;           /* A: review route leg, 0 outside the route */
    uint32_t phase;         /* B: PC_TAG_PHASE_* */
    uint32_t sequence;      /* B: distinct replay, scene or intro, from 1 in a worker */
    uint32_t update;        /* B: guest update serial, also consumed by an omitted intermediate */
    uint32_t shot;          /* B: camera shot within the sequence, from 1 */
    uint32_t view;          /* B: view in this update, from 0 for the main one */
    uint32_t view_count;    /* B: views drawn by this update */
    uint32_t pass;          /* B: pass number, equal across updates for the same view pass */
    uint32_t actor;         /* B: token stable in a sequence, never a guest address */
    uint32_t publication;   /* C: PUT publication serial of the last command word */
    uint32_t wrap;          /* C: times the producer returned to the start of its buffer */
    uint32_t packet_begin;  /* C: first command byte, contiguous offset (address & 0x0fffffff) */
    uint32_t packet_end;    /* C: exclusive end, same units and wrap */
    uint32_t interval;      /* C: vblanks in the actual swap request, 1 to 7 */
    uint32_t flip;          /* C: executor flip counter of this image */
} PcFrameTag;               /* 88 bytes, no padding */

/* ---- Worker identity and registration (A to C) ------------------------ */

typedef struct PcFrameWorker {
    uint32_t generation;    /* worker start number in this session, from 1; 0 if unknown */
    uint32_t image;         /* opaque host image number, nonzero */
    uint32_t leg;           /* review route leg, 0 outside the route */
} PcFrameWorker;

/* Points in the life of one logical presentation. */
enum {
    PC_FRAME_STAGE_REQUESTED = 1,       /* swap request decoded, before its display dispatch */
    PC_FRAME_STAGE_COMPLETED,           /* flip increment: all its commands were executed */
    PC_FRAME_STAGE_STALLED,             /* executor starts waiting for the display slot */
    PC_FRAME_STAGE_RELEASED             /* display slot free, presentation follows */
};

/* Executor time since the previous present callback. PC_FRAME_NS_UNKNOWN if
 * not sampled. The five spans never overlap. */
typedef struct PcFrameCost {
    uint64_t busy_ns;       /* exclusive command execution */
    uint64_t idle_ns;       /* nothing published */
    uint64_t stall_ns;      /* waiting for the display slot */
    uint64_t software_ns;   /* waiting for software methods */
    uint64_t wake_late_ns;  /* wake overshoot past the requested time */
} PcFrameCost;

enum {
    PC_FRAME_SPAN_FILE_OPEN = 1,
    PC_FRAME_SPAN_FILE_READ,
    PC_FRAME_SPAN_SAVE                  /* one save stage */
};
typedef struct PcFrameSpan {
    uint64_t begin_ns, end_ns;          /* both on the shared clock */
    uint64_t bytes;                     /* transferred, 0 if not applicable */
    uint32_t kind;                      /* PC_FRAME_SPAN_* */
    uint32_t stage;                     /* save stage in commit order from 1, else 0 */
} PcFrameSpan;

/* Any member may be NULL. A callback must not block, call the guest or keep
 * a pointer it received. */
typedef struct PcFlipSlot {
    uint64_t epoch, before, due, after;
    uint32_t context, serial;
    int released;
} PcFlipSlot;

/* The latest three samples and up to six more for checking the previous
 * update. A view can append the same position as the one before it. */
typedef struct PcBallPath {
    uint32_t head;
    float xyz[PC_TRAIL_SAMPLES][3];
} PcBallPath;

/* F2F5F projects the copy using the nearest player. The order of the
 * light records changes with that player's position, their sources do not. */
typedef struct PcBallLight {
    uint32_t actor, tracks, count;       /* count 0 for the simple projection */
    float source[3], player[3], direction[3];
} PcBallLight;

/* Matrices selected by the title before the visible replay ball's material
 * traversal. Keep model, view-projection and their product independent. */
typedef struct PcReplayBall {
    float world[4][4], camera[4][4], clip[4][4];
    float ground;                        /* height of a verified horizontal receiver */
    union {
        PcBallPath path;                 /* only for the depth-sorted copies */
        PcBallLight light;               /* only for the player-dependent projection */
    };
} PcReplayBall;

/* Only a match can infer the opening pan from unmarked flips. Other
 * callers need an explicit route and complete per-picture identity. */
enum { PC_FRAME_PAN_NONE, PC_FRAME_PAN_MATCH, PC_FRAME_PAN_TRAINING };

/* A completed image has no per-draw pass. The draw path checks it
 * separately. Both ends must still identify the same original step. */
static inline int pc_frame_training_picture(const PcFrameTag *t)
{
    const uint32_t need = PC_TAG_HAS_WORKER | PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE |
                          PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_VIEW_COUNT;
    return t->version == PC_FRAME_TAG_VERSION && (t->valid & need) == need &&
           t->generation && t->image && t->sequence && t->sequence != UINT32_MAX &&
           t->update && t->view_count == 1 &&
           (t->phase == PC_TAG_PHASE_LOAD || t->phase == PC_TAG_PHASE_INPUT_WAIT ||
            (t->phase == PC_TAG_PHASE_REACTION && (t->valid & PC_TAG_HAS_SHOT) && t->shot == 1)) &&
           (t->flags & (PC_TAG_WHOLE | PC_TAG_MIXED | PC_TAG_INTERMEDIATE)) == PC_TAG_WHOLE;
}

static inline int pc_frame_training_scene(const PcFrameTag *t)
{
    if (!(t->valid & PC_TAG_HAS_ACTOR)) return t->pass == PC_TAG_PASS_SCENE;
    return t->phase == PC_TAG_PHASE_REACTION && t->actor >= 1 && t->actor <= 4 &&
           t->pass >= PC_TAG_PASS_TRAINING_MODEL && t->pass < PC_TAG_PASS_TRAINING_END;
}

static inline int pc_frame_training_draw(const PcFrameTag *t)
{
    return pc_frame_training_picture(t) && (t->valid & PC_TAG_HAS_VIEW) && !t->view &&
           (t->valid & PC_TAG_HAS_PASS) && (pc_frame_training_scene(t) ||
           (t->pass == PC_TAG_PASS_OVERLAY && !(t->valid & PC_TAG_HAS_ACTOR)));
}

typedef struct PcFrameCallbacks {
    uint32_t version;                   /* PC_FRAME_TAG_VERSION */
    /* Executor thread. detail is the raw 0x0100 parameter for REQUESTED, else 0. */
    void (*stage)(const PcFrameTag *tag, uint32_t stage, uint32_t detail, uint64_t now_ns);
    /* Executor thread, after RELEASED and immediately before the host present
     * of the same image. Exactly once for each present_id. */
    void (*present)(const PcFrameTag *tag, const PcFrameCost *cost);
    /* Any thread, possibly several at once. */
    void (*span)(const PcFrameSpan *span);
    /* Zero epoch selects the oldest waiting image. Otherwise follow this
     * exact serial through release. Zero epoch with released set, right after
     * an image was let go: the tick that did it (due) and the one after it.
     * Return zero if the slot is unknown. */
    int (*next_flip)(PcFlipSlot *slot);
    /* Executor only. A copy in the title's column order, keyed by replay,
     * original update and view. Zero means the sample is unavailable. */
    int (*replay_ball)(const PcFrameTag *tag, PcReplayBall *pose);
    uint32_t pan_source;                /* PC_FRAME_PAN_* */
} PcFrameCallbacks;

/* Once per process, before the guest or the executor starts. Copies both
 * arguments. Returns 1 if stored, 0 for a wrong version, a missing argument
 * or a second registration. There is no unregistration. */
int pc_frame_tag_register(const PcFrameCallbacks *callbacks, const PcFrameWorker *worker);
/* Any thread. Never NULL. The table never changes once registered. */
const PcFrameCallbacks *pc_frame_callbacks(void);

/* ---- Production (B to C) ---------------------------------------------- */

/* Any thread. Clears the tag, then sets its version and worker identity. */
void pc_frame_tag_init(PcFrameTag *tag);

/* Guest thread that owns the command buffer, before it publishes PUT.
 * Command words from `at` on belong to this tag until the next mark. `at` is
 * the guest address of the next word to be written. PC_FRAME_MARK_NEXT starts
 * at the next publication when that address is unknown. For a span buffered
 * across scopes, mark its original tag, then mark the current tag again.
 * Fields owned by C are ignored. Returns 1 if kept, 0 if dropped (counted). */
#define PC_FRAME_MARK_NEXT 0u
int pc_frame_tag_mark(uint32_t at, const PcFrameTag *tag);
/* Same thread. The producer left `at` and continues at `reset`. */
void pc_frame_tag_wrap(uint32_t at, uint32_t reset);

/* Totals since the worker started. Any thread. */
typedef struct PcFrameTagCounts {
    uint64_t marks;         /* accepted marks */
    uint64_t overflow;      /* marks or ranges lost to a full ring */
    uint64_t unknown;       /* presentations without a producer tag */
    uint64_t mixed;         /* presentations with PC_TAG_MIXED */
    uint64_t ambiguous;     /* consumed ranges that matched no single publication */
} PcFrameTagCounts;
void pc_frame_tag_counts(PcFrameTagCounts *out);

#ifdef __cplusplus
}
#endif
#endif

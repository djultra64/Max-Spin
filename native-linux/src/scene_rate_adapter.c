/* Identity of each guest update and a bounded account of the bodies it draws.
 * Reads guest memory, never writes it. Everything belongs to the first thread
 * that updates the match. Another one finds an empty state, writes no line and
 * is counted. Own work: djultra64. */
#include "scene_rate_hooks.h"
#ifdef TOPSPIN_MATCH_SCENE
#include "match_scene.h"
#endif
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"
#include "kernel/pc_between_options.h"
#include "replay_ball.h"

#include <fenv.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;

enum {
    PLAYERS = 2, SLOTS = 4,             /* one or two bodies for each player */
    VIEWS = 6,                          /* the main one, then the director's cameras */
    BEFORE = 16, AFTER = 16, RING = BEFORE + 1 + AFTER,
    DUMPS = 8,                          /* in one worker, and one in a sequence */
    LINES = 4000, NOTICES = 16,         /* of any kind in one worker, notices included */
    MODELS = 8,
    BLINK = 6,                          /* updates: a longer absence is a choice */
    TAIL = 30,                          /* images still watched after a sequence */
    HOLD_RUN = 2, HOLD_LIMIT = 32,      /* images held in a row, and in a sequence */
    SETTLE = 6, SETTLE_HOLDS = 3,       /* live images that can be held, and how many are */
    /* World units are centimetres. A body this far from its place in the last
     * image shown did not walk there: that image is at most two steps old and
     * it would have moved at 15 m/s. */
    HOLD_AWAY = 100
};

/* Bit and index of a body: player * tracks + track. */
typedef struct {
    uint16_t rect[4], inner[4];         /* what the title asks for, on 640x480 */
    uint16_t viewport[4];               /* what the renderer holds when bodies start */
    uint16_t enabled, known;            /* known: its enable byte could be read */
    /* Each mask is one gate, in the order of the title. */
    uint16_t asked, visible, started, refused, drawn;
    uint16_t early;                     /* drawn by an extra pass, not by its own */
    uint16_t hidden;                    /* the title told it not to draw */
    uint8_t tier[SLOTS];                /* tier + 1, 0 if none was chosen */
    /* Meshes of the body and of what it carries: with triangles, without. */
    uint8_t own[SLOTS], carried[SLOTS], silent[SLOTS];
    uint8_t broken[SLOTS], unread_bones[SLOTS];
    uint32_t bones[SLOTS];              /* digest of the bones it sent */
    uint16_t other;                     /* draws that belong to no body */
    uint8_t traversals, unread;         /* passes seen, and passes given up */
} ViewTrace;

typedef struct {
    uint32_t update, flags;
    float from, to, sampled_at;
    uint32_t index;
    uint16_t first, second;             /* bodies in the recorded endpoints */
    uint16_t applied, applied_known;    /* enable bytes after them */
    uint16_t roots;
    uint8_t tracks;                     /* bodies for each player, latched */
    uint8_t stepped, sampled, spacing, shot, director;
    uint8_t expected, returned;         /* views, by bit */
    uint8_t unclear;                    /* views drawn without knowing which */
    uint8_t ball_present;
    uint32_t ball[3];                   /* applied XYZ, keep the guest's exact bits */
    float root[SLOTS][3];
    ViewTrace view[VIEWS];
} UpdateTrace;

/* Why a body did not draw, in the order in which the title tests. More than
 * one can hold in the same image and each is counted.
 * UNSEEN: the title was not seen to ask for it or to start it.
 * CULL: the title's own visibility test said no.
 * RECORD: its enable byte was off, which a recording may do on purpose.
 * REFUSED: its routine repeated the visibility test and gave up.
 * EMPTY: its routine ran and none of its own meshes wrote a triangle. */
enum { CAUSE_UNSEEN, CAUSE_CULL, CAUSE_RECORD, CAUSE_REFUSED, CAUSE_EMPTY, CAUSES };

/* A quantity that leaves and comes back within a moment. */
typedef struct { uint8_t now, former, age; } Flap;

typedef struct {
    uint32_t update;                    /* last one judged */
    int32_t run;                        /* updates drawn, negative while absent */
    uint8_t known, after_absence, causes;
    Flap tier, own, carried;
    uint32_t bones;
} Presence;

typedef struct {
    uint32_t enabled, drawn, early, unknown, gone[CAUSES], blink[CAUSES], flash;
    uint32_t tier, tier_flap, own_flap, carried_flap, silent;
    uint32_t broken, unread_bones, still;
    uint32_t longest;                   /* updates of the longest blink */
    uint8_t tiers;                      /* bit = tier drawn */
    uint8_t own_min, own_max, carried_min, carried_max;
} BodyCounts;

typedef struct {
    uint32_t setup, cut, counter;       /* the title's identity of the shot */
    uint32_t shots, expected, returned, missed, blinks, empty;
    uint32_t cut_at;                    /* the update that began the last shot */
    int32_t absent;                     /* updates since it was last expected */
    uint8_t known;
    uint16_t rect[4], inner[4], viewport[4]; /* last ones */
} Camera;

/* The main camera as it was last handed to the renderer. */
typedef struct {
    int known;
    uint32_t object;
    float eye[3], target[3];
} Applied;

/* Kept between sequences. */
static _Thread_local struct {
    int ready, rendering;
    int cut;                            /* the next image does not follow the last */
    uint32_t app, serial, drawn, sequences;
    uint32_t image, phase;              /* sequence and phase of the last image */
    uint32_t entry;                     /* camera whose view is being drawn */
    Applied applied;
    PcFrameTag tag;
    UpdateTrace now;
    /* traversal of the bodies */
    uint32_t owner, manager[SLOTS];
    uint32_t drawing;                   /* the owner too, but in every image */
    unsigned tracks;                    /* of the traversal in progress */
    int view, gathered, subject, current;
    int route, token;                   /* of the body being drawn */
    int choosing;                       /* a call that chooses its tier */
    uint32_t model[MODELS];             /* managers drawing, each inside the last */
    unsigned models, meshes, emitted;
    unsigned ball_depth;
    uint32_t view_stack;                /* call slot of EA900's confirmed player traversal */
    uint32_t lines, suppressed, dumped;
    uint32_t notices, notify;
} m;
static _Atomic uint64_t threads;        /* given out so far, never reused */
static _Atomic uint64_t owner_thread;   /* number of the thread that owns the match */
static _Atomic uint32_t strangers;      /* calls from any other thread */
static int detailed;                    /* set before the guest starts */
static int watch_ball;
static ReplayBallHistory replay_balls;

/* One sequence. */
static _Thread_local struct {
    uint32_t id, phase, updates;
    uint32_t first, last, rendered;     /* updates that reached an image */
    uint32_t shots, doubtful;           /* cuts of the main camera, and leaps */
    uint32_t distant, turned;           /* why those were leaps, or both */
    float step_max, cut_min;            /* squared, longest step kept and shortest leap by distance */
    uint32_t blinks, flashes;           /* of any body in any view */
    uint32_t uncounted;                 /* images whose cameras were not as counted */
    uint32_t unclear;                   /* and those with a view nobody recognized */
    int shot_unsure, views_unsure;
    Applied shown;                      /* main camera of the last image */
    uint32_t excess, skipped, traversals, moved, other, altered;
    uint32_t records, samples, out_of_range, early_end, late_start, jumps;
    uint32_t ball_samples, ball_model, ball_visible, ball_matrices, ball_sent[VIEWS];
    uint32_t ball_shadows, ball_shadow_sent;
    uint32_t ball_casts, ball_cast_sent;
    uint32_t ball_trails, ball_trail_sent;
    float jump_max;                     /* squared */
    Camera camera[VIEWS];
    Presence presence[VIEWS][SLOTS];
    BodyCounts body[VIEWS][SLOTS];
    uint32_t history, remaining, reason, reasons;
    int dumped;
} s;
static _Thread_local UpdateTrace ring[RING];

/* The last main view that reached the display, kept between sequences, and what
 * was held in one sequence and in the images after it. */
static _Thread_local struct {
    int known, mode;                    /* mode: 0 not read, 1 on, -1 only counts */
    int run, missing;                   /* images held since one was shown, and by the oldest rule */
    uint8_t tracks;
    uint16_t drawn, roots;
    float root[SLOTS][3];
    Applied camera;
    uint32_t update;                    /* of the last image judged */
    uint32_t tail;                      /* images left to watch */
    uint32_t id, phase, images, after;
    uint32_t held, held_after, hidden, moved, both, cut, back, gone, capped, unclear;
    uint32_t left, passed;              /* images that lost a body and were shown */
    float left_max, passed_min;         /* squared: move of the body, step of the camera */
    /* The last main view drawn, whether it was held or not. */
    int drew;
    uint16_t drew_roots;
    float drew_root[SLOTS][3];
    Applied drew_camera;
    uint8_t drew_views;                 /* by bit, 0 in live play */
    int fresh;                          /* no live image yet after the sequence */
    uint32_t dropped, over, first;      /* held for the end of a sequence, by rule */
    uint32_t jumped;
    uint32_t needed;                    /* of the first three, those with a body moved away */
    uint32_t missed;                    /* images at an end that were shown */
    uint32_t wrong, wrong_at;           /* shown against a rule, and the first live one */
    uint32_t jumps;                     /* shown in a scene with a body moved away */
    float wrong_max;                    /* squared */
} hold;

static int ram(uint32_t p, uint32_t n)
{
    uint64_t end = (uint64_t)p + n;
    return p >= 0x10000 && !(p & 3) && end <= g_xbox_total_ram && end <= xbox_GetMappedSize();
}

/* The array of n items of the given size at p, without wrapping around. */
static int span(uint32_t p, uint32_t n, uint32_t size)
{
    const uint64_t bytes = (uint64_t)n*size;
    return n && bytes <= UINT32_MAX && ram(p,(uint32_t)bytes);
}

static const uint8_t *address(uint32_t p)
{
    return (const uint8_t *)((uintptr_t)g_xbox_mem_offset + p);
}

static uint32_t word(uint32_t p)
{
    uint32_t v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static float scalar(uint32_t p)
{
    float v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

int topspin_motion_read(uint32_t va, uint32_t *out)
{
    if (!ram(va,4)) return 0;
    *out = word(va);
    return 1;
}

void topspin_motion_connect(int detail)
{
    detailed = detail;
    watch_ball = pc_between_requested().replays;
    topspin_draw_observer = topspin_motion_draw;
}

int topspin_motion_ball(const PcFrameTag *tag, PcReplayBall *pose)
{
    return replay_ball_read(&replay_balls,tag,pose);
}

/* Each thread takes a number the first time it gets here. An address could be
 * given again to another thread once the first one is gone. */
static int mine(void)
{
    static _Thread_local uint64_t self;
    if (!self) self = atomic_fetch_add_explicit(&threads,1,memory_order_relaxed)+1;
    uint64_t owner = atomic_load_explicit(&owner_thread,memory_order_relaxed);
    if (owner == self) return 1;
    if (!owner && atomic_compare_exchange_strong(&owner_thread,&owner,self)) return 1;
    atomic_fetch_add_explicit(&strangers,1,memory_order_relaxed);
    return 0;
}

/* One budget for every line of a worker. Lines that belong together are all
 * written or none is, and what is dropped is counted. The notices are part of
 * the budget too, so they get rarer: each one gives the count so far. */
static int reserve(uint32_t lines)
{
    if (lines <= LINES-NOTICES-m.lines) {
        m.lines += lines;
        return 1;
    }
    m.suppressed += lines;
    if (m.notices < NOTICES && m.suppressed >= m.notify) {
        ++m.notices;
        m.notify = m.suppressed < UINT32_MAX/4 ? m.suppressed*4 : UINT32_MAX;
        fprintf(stderr,"[REPLAY-TRACE] budget of %d lines spent, suppressed=%u so far\n",
                LINES,m.suppressed);
    }
    return 0;
}

int topspin_motion_line(void) { return mine() && reserve(1); }

/* ---- Identity ----------------------------------------------------------- */

/* The device keeps the next command word in its first field. */
static void mark(void)
{
    uint32_t at = PC_FRAME_MARK_NEXT;
    if (ram(0x1b9438,4)) {
        uint32_t device = word(0x1b9438);
        if (ram(device,4)) at = word(device);
        if (at & 3) at = PC_FRAME_MARK_NEXT;
    }
    pc_frame_tag_mark(at,&m.tag);
}

/* The commands of an update belong to it and claim nothing else: only its image
 * can tell the phase and the sequence that the title ends up showing. */
static void neutral(void)
{
    pc_frame_tag_init(&m.tag);
    m.tag.update = m.serial;
    m.tag.valid |= PC_TAG_HAS_UPDATE;
}

void topspin_motion_update(uint32_t app)
{
    if (!mine()) return;
    m.ready = 1;
    m.rendering = 0;
    m.app = app;
    m.owner = m.drawing = 0;
    m.ball_depth = m.view_stack = 0;
    m.view = m.subject = m.current = -1;
    if (!++m.serial) m.serial = 1;
    memset(&m.now,0,sizeof m.now);
    m.now.update = m.serial;
    neutral();
    mark();
}

void topspin_motion_updated(void)
{
    if (s.id) ++s.updates;
}

/* Playback did not continue from its last step. */
void topspin_motion_discontinuity(void)
{
    if (!m.ready || !s.id) return;
    memset(s.presence,0,sizeof s.presence);
    m.cut = 1;
}

static void report_holds(void);

/* Nothing is marked or opened yet: a sequence exists for the renderer from its
 * first image on, and one that ends before it has none. */
uint32_t topspin_motion_begin(uint32_t phase, uint32_t app)
{
    if (!mine()) return 0;
    memset(&s,0,sizeof s);
    if (!++m.sequences) m.sequences = 1;
    s.id = m.sequences;
    s.phase = phase;
    s.cut_min = -1;
    m.app = app;
    m.cut = 1;
    report_holds();
    hold.id = s.id;
    hold.phase = phase;
    return s.id;
}

static const char *name(void)
{
    return s.phase == PC_TAG_PHASE_REPLAY ? "replay" : "scene";
}

/* ---- First anomaly: updates before and after it ----------------------- */

enum {
    ANOMALY_BLINK = 1, ANOMALY_FLASH = ANOMALY_BLINK+CAUSES, ANOMALY_TIER, ANOMALY_MESHES,
    ANOMALY_BONES, ANOMALY_VIEW, ANOMALY_CAMERA, ANOMALY_JUMP
};
static const char *const reasons[] = {
    "none", "blink-unseen", "blink-cull", "blink-record", "blink-refused", "blink-empty",
    "flash", "tier-flap", "mesh-flap", "bones", "view-lost", "camera-blink", "jump"
};

static void anomaly(uint32_t reason)
{
    s.reasons |= 1u << reason;
    if (!detailed || s.reason || s.dumped || m.dumped >= DUMPS) return;
    s.reason = reason;
    s.remaining = AFTER;
}

/* One hexadecimal digit for each body, the first one leftmost. */
static uint32_t digits(const uint8_t *value)
{
    uint32_t out = 0;
    for (unsigned i=0; i<SLOTS; ++i) out = out<<4 | (value[i] < 15 ? value[i] : 15u);
    return out;
}

static void dump(void)
{
    const uint32_t n = s.history < RING ? s.history : RING;
    s.dumped = 1;
    s.remaining = 0;
    if (!reserve(n+1)) {
        s.reason = 0;
        return;
    }
    ++m.dumped;
    fprintf(stderr,"[REPLAY-TRACE] first %s seq=%u reason=%s updates=%u"
            " (view=viewport:asked/visible/enabled/started/refused/drawn/extra/known"
            ":tiers:own:carried:silent, bodies are player*tracks+track, hexadecimal)\n",
            name(),s.id,reasons[s.reason],n);
    for (uint32_t i=s.history-n; i<s.history; ++i) {
        const UpdateTrace *u = &ring[i%RING];
        char views[VIEWS*128], sample[96] = " sample=none", cursor[48] = "held";
        size_t used = 0;
        views[0] = 0;
        for (unsigned v=0; v<VIEWS; ++v) {
            const ViewTrace *w = &u->view[v];
            const unsigned bit = 1u << v;
            if (!((u->expected | u->returned) & bit)) continue;
            int wrote = snprintf(views+used,sizeof views-used,
                                 " v%u%s=%u,%u,%u,%u:%X/%X/%X/%X/%X/%X/%X/%X:%04X:%04X:%04X:%04X",
                                 v,!(u->returned & bit) ? u->unclear ? "-unclear" : "-lost" : w->unread ? "-unknown" :
                                 w->traversals ? "" : "-empty",
                                 w->viewport[0],w->viewport[1],w->viewport[2],w->viewport[3],
                                 w->asked,w->visible,w->enabled,w->started,w->refused,w->drawn,
                                 w->early,w->known,digits(w->tier),digits(w->own),
                                 digits(w->carried),digits(w->silent));
            if (wrote < 0 || (size_t)wrote >= sizeof views-used) break;
            used += (size_t)wrote;
        }
        if (u->sampled)
            snprintf(sample,sizeof sample," sample=%.3f index=%u spacing=%u ends=%X/%X applied=%X/%X",
                     u->sampled_at,u->index,u->spacing,u->first,u->second,u->applied,
                     u->applied_known);
        if (u->stepped) snprintf(cursor,sizeof cursor,"%.3f>%.3f",u->from,u->to);
        fprintf(stderr,"[REPLAY-TRACE] at seq=%u update=%u%s cursor=%s director=%u%s"
                " shot=%u%s\n",s.id,u->update,u->flags & PC_TAG_DISCONTINUITY ? " cut" : "",
                cursor,u->director,sample,u->shot,views);
    }
    s.reason = s.remaining = 0;
}

/* ---- Recorded samples -------------------------------------------------- */

void topspin_motion_step(float from, float to)
{
    if (!s.id) return;
    m.now.from = from;
    m.now.to = to;
    m.now.stepped = 1;
}

void topspin_motion_director(void)
{
    if (s.id && m.now.director < UINT8_MAX) ++m.now.director;
}

/* Singles have one track for each player and doubles two. The owner has room
 * for no more, so any other count is a layout this trace does not know. */
static unsigned tracks(void)
{
    const uint32_t n = ram(0x41346c,4) ? word(0x41346c) : 0;
    return n == 1 || n == 2 ? n : 0;
}

/* Enable bytes shared by every view: descriptor+48, player 10h, track 34h.
 * Returns the bodies whose byte could be read. The others are not disabled,
 * they are unknown. */
static uint16_t enabled_mask(uint32_t descriptor, unsigned n, uint16_t *enabled)
{
    uint16_t known = 0;
    *enabled = 0;
    if (!n || !ram(descriptor,0x4c)) return 0;
    const uint32_t table = word(descriptor+0x48);
    if (!span(table,PLAYERS,0x10)) return 0;
    for (unsigned p=0; p<PLAYERS; ++p) {
        const uint32_t list = word(table+p*0x10+4);
        if (!span(list,n,0x34)) continue;
        for (unsigned t=0; t<n; ++t) {
            const uint16_t bit = (uint16_t)(1u << (p*n+t));
            known |= bit;
            if (*address(list+t*0x34)) *enabled |= bit;
        }
    }
    return known;
}

/* Records live in a ring: base, capacity, next one to write and how many are
 * filled. Only those hold a record, the rest of the ring is old data. */
static int record_mask(uint32_t r, uint32_t index, uint16_t *mask)
{
    const uint32_t base = word(r+0xe8), capacity = word(r+0xec);
    const uint32_t head = word(r+0xf0), fill = word(r+0xf4);
    if (!capacity || capacity > 0x10000 || fill > capacity || head > capacity ||
        index >= fill || !span(base,capacity,0x54)) return 0;
    const uint32_t slot = (head+capacity-fill+index)%capacity;
    memcpy(mask,address(base+slot*0x54+0x12),sizeof *mask);
    return 1;
}

void topspin_motion_sample(uint32_t r, uint32_t first, uint32_t second)
{
    m.now.ball_present = 0;
    if (!s.id || s.phase != PC_TAG_PHASE_REPLAY || !ram(m.app,0x647c) ||
        word(m.app+0x6418) != r || !ram(r,0xb10) || word(r) != 0x237c1c) return;
    UpdateTrace *u = &m.now;
    uint16_t a = 0, b = 0;
    if (first == second) ++s.records;
    else ++s.samples;
    if (!record_mask(r,first,&a) || !record_mask(r,second,&b)) {
        ++s.out_of_range;
        return;
    }
    u->sampled_at = scalar(r+0xa94);
    u->index = second;
    u->spacing = (uint8_t)(word(r+0xa88)+1);
    u->first = a & 0x7ff;
    u->second = b & 0x7ff;
    u->applied_known = enabled_mask(word(r+0x10),tracks(),&u->applied);
    u->sampled = 1;
    /* FFBC0 leaves the last position in memory if a record has no ball. */
    if (watch_ball && (a & b & 0x400) && word(r+0x10) == m.app+0x144 &&
        *address(m.app+0x144) == 1) {
        memcpy(u->ball,address(m.app+0x148),sizeof u->ball);
        u->ball_present = 1;
        ++s.ball_samples;
    }
    /* Interpolation needs both ends, so a body leaves early or enters late. */
    if (first != second) {
        if (a & ~b & 0x3ff) ++s.early_end;
        if (b & ~a & 0x3ff) ++s.late_start;
    }
}

/* ---- Views and shots ---------------------------------------------------- */

static uint32_t director(uint32_t app)
{
    const uint32_t d = word(app+0x499c);
    return ram(d,0xb0) && word(d) == 0x236774 && word(d+4) == app ? d : 0;
}

/* After 143C30 the renderer holds the camera at app+10, with the eye and the
 * target that it left in the application. The title can choose another one
 * before the image, which would still show this. */
void topspin_motion_camera(uint32_t app)
{
    m.applied.known = 0;
    if (!ram(app,0x647c) || word(app) != 0x2366fc) {
#ifdef TOPSPIN_MATCH_SCENE
        topspin_scene_camera(0,NULL,NULL);
#endif
        return;
    }
    m.applied.object = word(app+0x10);
    memcpy(m.applied.eye,address(app+0xd4),sizeof m.applied.eye);
    memcpy(m.applied.target,address(app+0xe0),sizeof m.applied.target);
    m.applied.known = m.applied.object != 0;
#ifdef TOPSPIN_MATCH_SCENE
    topspin_scene_camera(m.applied.object,m.applied.eye,m.applied.target);
#endif
}

/* One camera that moves far or turns sharply in a single step has probably cut
 * to another shot. Probably is not enough to number it.
 * World units are centimetres. The cameras that follow a path keep a real
 * target, and a quarter of the way to it is far. The match camera, which is
 * also the main one of a replay, leaves its target one unit in front of the
 * eye (15FFE0, 1600C0): that is a direction and says nothing about distance,
 * and a quarter of it is passed by any camera that moves at all.
 * Three metres in one step of 1/30 s would be 90 m/s. */
enum { LEAP_FAR = 1, LEAP_TURNED = 2 };
static int leap(const Applied *a, const Applied *b, float *step)
{
    const float real = 10*10, stride = 300*300;
    float aa = 0, bb = 0, ab = 0, moved = 0;
    int why = 0;
    for (unsigned i=0; i<3; ++i) {
        const float u = a->target[i]-a->eye[i], v = b->target[i]-b->eye[i];
        const float d = b->eye[i]-a->eye[i];
        aa += u*u;
        bb += v*v;
        ab += u*v;
        moved += d*d;
    }
    *step = -1;
    if (!(aa < 1e18f && bb < 1e18f && moved < 1e18f)) return LEAP_FAR | LEAP_TURNED;
    *step = moved;
    if (moved > (aa > real && bb > real ? 0.0625f*aa : stride)) why |= LEAP_FAR;
    if (ab <= 0 || ab*ab < 0.883f*aa*bb) why |= LEAP_TURNED;     /* 20 degrees */
    return why;
}

/* The bodies seen by a camera say nothing about those of its next shot. */
static void new_shot(unsigned view)
{
    ++s.camera[view].shots;
    s.camera[view].cut_at = m.serial;
    memset(s.presence[view],0,sizeof s.presence[view]);
}

/* The number of the shot is that of the main camera. The insets count theirs. */
static void observe_main(void)
{
    const Applied before = s.shown;
    float step = -1;
    int why = 0;
    s.shown = m.applied;
    if (!m.applied.known) s.shot_unsure = 1;
    else if (!s.rendered || (before.known && before.object != m.applied.object)) {
        ++s.shots;
        new_shot(0);
        if (s.rendered) m.cut = 1;
    } else if (!before.known || (why = leap(&before,&m.applied,&step))) {
        ++s.doubtful;
        s.distant += (why & LEAP_FAR) != 0;
        s.turned += (why & LEAP_TURNED) != 0;
        /* A camera that only turned says nothing about the distance limit. */
        if ((why & LEAP_FAR) && step >= 0 && (s.cut_min < 0 || step < s.cut_min)) s.cut_min = step;
        s.shot_unsure = 1;
        new_shot(0);
        m.cut = 1;
    } else if (step > s.step_max) s.step_max = step;
    m.now.shot = (uint8_t)(s.shots < UINT8_MAX ? s.shots : UINT8_MAX);
    if (s.shot_unsure) return;
    m.tag.shot = s.shots;
    m.tag.valid |= PC_TAG_HAS_SHOT;
}

/* A camera of the director that F0330 will draw. */
static int active(uint32_t entry) { return *address(entry) && *address(entry+1); }

static uint32_t cameras(uint32_t d, uint32_t *list)
{
    const uint32_t count = word(d+0x2c);
    *list = word(d+0x30);
    return count <= 64 && span(*list,count,0xa0) ? count : 0;
}

/* Which cameras the title will draw, each followed by its place in the list.
 * One that vanishes and returns to the same shot keeps its history: that is a
 * fault to report and not a cut. Nothing writes to the list before F0330 reads
 * it. If any part of it cannot be read, the number of views is unknown. */
static void observe_insets(uint32_t app)
{
    const uint32_t d = director(app);
    uint32_t expected = 1, views = 1, list = 0;
    if (!d) {
        s.views_unsure = 1;
        return;
    }
    if (*address(d+0xac) && !*address(app+0x6428) && (int32_t)word(d+0x2c) > 0) {
        const uint32_t count = cameras(d,&list);
        if (!count) {
            s.views_unsure = 1;
            return;
        }
        for (uint32_t i=0; i<count; ++i) {
            const uint32_t entry = list+i*0xa0;
            if (!active(entry)) continue;
            ++views;
            if (i+1 >= VIEWS) {
                ++s.excess;
                continue;
            }
            Camera *c = &s.camera[i+1];
            const uint32_t setup = word(entry+0x88), shot = word(entry+0x8c);
            const uint32_t counter = word(entry+0x98);
            const int same = c->known && c->setup == setup && c->cut == shot && counter >= c->counter;
            if (!same || c->absent > BLINK) new_shot(i+1);
            else if (c->absent) {
                ++c->blinks;
                anomaly(ANOMALY_CAMERA);
            }
            c->known = 1;
            c->setup = setup;
            c->cut = shot;
            c->counter = counter;
            c->absent = 0;
            expected |= 1u << (i+1);
        }
    }
    s.camera[0].known = 1;
    for (unsigned v=0; v<VIEWS; ++v) {
        Camera *c = &s.camera[v];
        if (expected & (1u << v)) ++c->expected;
        else if (c->known && c->absent < 1000000) ++c->absent;
    }
    m.now.expected = (uint8_t)expected;
    if (s.views_unsure) return;
    m.tag.view_count = views;
    m.tag.valid |= PC_TAG_HAS_VIEW_COUNT;
}

#define UNKNOWN_VIEW UINT32_MAX

/* view: 0 for the main one, else the place of the camera in the list plus 1. */
static void enter(uint32_t view, uint32_t pass)
{
    m.ball_depth = m.view_stack = 0;
    const int known = pass && view < VIEWS;
    m.view = view < VIEWS ? (int)view : -1;
    m.current = m.subject = -1;
    m.tag.view = known ? view : 0;
    m.tag.pass = pass;
    m.tag.actor = 0;
    m.tag.valid &= ~(PC_TAG_HAS_VIEW | PC_TAG_HAS_PASS | PC_TAG_HAS_ACTOR);
    if (pass) m.tag.valid |= PC_TAG_HAS_PASS;
    if (known) m.tag.valid |= PC_TAG_HAS_VIEW;
    m.tag.flags &= ~(PC_TAG_VERIFIED_SCENE | PC_TAG_VIEW_CUT);
    if (known && view && s.camera[view].cut_at == m.serial) m.tag.flags |= PC_TAG_VIEW_CUT;
    mark();
}

/* A body drawn by its own routine in a view that was recognized, with no wipe
 * over it. Nothing else is called a scene. */
static int plain_scene(void)
{
    const uint32_t wipe = ram(m.app,0x647c) ? word(m.app+0x6400) : 0;
    return (m.tag.valid & PC_TAG_HAS_VIEW) && m.tag.pass == PC_TAG_PASS_SCENE &&
           m.phase != PC_TAG_PHASE_WIPE && ram(wipe,0x244) && word(wipe) == 0x244f18 &&
           !*address(wipe+0x240);
}

/* This image belongs to the sequence that is still open. */
static int observing(void) { return m.rendering && s.id && m.image == s.id; }

/* The first images after a sequence are watched too, but only to hold them. */
static int watching(void)
{
    return observing() || (m.rendering && !s.id && hold.tail && m.phase == PC_TAG_PHASE_LIVE);
}

static void examine(void) __attribute__((noinline));
static void judge_main(void) __attribute__((noinline));

/* What an image says of itself is decided here and holds until the next update,
 * even if its sequence ends while it is being drawn. */
static void identify(uint32_t app, uint32_t phase, uint32_t flags)
{
    neutral();
    if (m.drawn == m.serial) {
        /* A second image of the same update. */
        memset(m.now.view,0,sizeof m.now.view);
        m.now.roots = 0;
        m.now.tracks = m.now.returned = m.now.unclear = 0;
    }
    if (m.phase == PC_TAG_PHASE_PAUSED && phase != PC_TAG_PHASE_PAUSED) m.cut = 1;
    /* A pause can last, and what follows it is live play. */
    if (phase == PC_TAG_PHASE_PAUSED && hold.tail) {
        hold.missed += hold.fresh != 0;
        report_holds();
    }
    m.phase = m.tag.phase = phase;
    m.tag.valid |= PC_TAG_HAS_PHASE;
    m.image = s.id;
    if (s.id) {
        m.tag.sequence = s.id;
        m.tag.valid |= PC_TAG_HAS_SEQUENCE;
        observe_main();
        observe_insets(app);
        if (!s.rendered) s.first = m.serial;
        s.last = m.serial;
    }
    m.tag.flags = flags | (m.cut ? PC_TAG_DISCONTINUITY : 0);
    m.now.flags = m.tag.flags;
    m.cut = 0;
    m.entry = 0;
    if (s.id && !s.rendered) pc_frame_sequence_begin(&m.tag);
    /* The view and the pass are unknown until the title is seen in one. */
    enter(UNKNOWN_VIEW,PC_TAG_PASS_NONE);
}

void topspin_motion_render_begin(uint32_t app, uint32_t phase, uint32_t flags)
{
    m.rendering = 0;
    if (!m.ready || app != m.app || !ram(app,0x647c) || word(app) != 0x2366fc) return;
    m.rendering = 1;
    /* The comparisons must not leave floating point flags behind. */
    fenv_t environment;
    const int saved = !fegetenv(&environment);
    identify(app,phase,flags);
    if (saved) fesetenv(&environment);
}

void topspin_motion_render_end(void)
{
    if (!m.rendering) return;
    /* What follows belongs to no view until the next image. */
    enter(UNKNOWN_VIEW,PC_TAG_PASS_NONE);
    m.drawn = m.serial;
    if (observing()) {
        fenv_t environment;
        const int saved = !fegetenv(&environment);
        examine();
        if (saved) fesetenv(&environment);
    }
    m.rendering = 0;
    m.owner = m.drawing = 0;
}

/* The title draws a view and nothing tells which one. Until this image ends no
 * view can be called lost. */
static void enter_unclear(void)
{
    enter(UNKNOWN_VIEW,PC_TAG_PASS_NONE);
    m.now.unclear = 1;
}

static uint32_t current_view(void)
{
    return m.tag.valid & PC_TAG_HAS_VIEW ? m.tag.view : UNKNOWN_VIEW;
}

void topspin_motion_overlay(void)
{
    if (m.rendering && m.tag.pass == PC_TAG_PASS_SCENE) enter(current_view(),PC_TAG_PASS_OVERLAY);
}

/* EA900 draws everything a camera sees. EB620 calls it for the main one and
 * returns to EB664. F0330 calls it for each inset and returns to F071E. */
void topspin_motion_leave(uint32_t pc)
{
    if (!m.rendering || (pc != 0xeb664 && pc != 0xf071e)) return;
    if (m.view >= 0 && (m.view == 0) == (pc == 0xeb664)) m.now.returned |= (uint8_t)(1u << m.view);
    if (pc == 0xeb664) judge_main();
    /* Borders come next, and after the main view only the end of the image. */
    enter(current_view(),pc == 0xeb664 ? PC_TAG_PASS_NONE : PC_TAG_PASS_OVERLAY);
}

/* The view of a camera, if it still is one that F0330 draws. */
static uint32_t inset(uint32_t entry)
{
    const uint32_t d = ram(m.app,0x647c) ? director(m.app) : 0;
    uint32_t list = 0;
    const uint32_t count = d ? cameras(d,&list) : 0;
    if (!count || entry < list) return UNKNOWN_VIEW;
    const uint32_t offset = entry-list, place = offset/0xa0;
    if (offset%0xa0 || place >= count || !active(entry)) return UNKNOWN_VIEW;
    return place+1;
}

/* F0527 clears the place of a camera, F0716 sets the part it draws and F07A2
 * goes back to the whole image. */
void topspin_motion_view(uint32_t esp, uint32_t entry)
{
    uint32_t rect[4];
    if (!m.rendering || !ram(esp,0x14)) return;
    const uint32_t pc = word(esp);
    if (pc != 0xf0527 && pc != 0xf0716 && pc != 0xf07a2) return;
    memcpy(rect,address(esp+4),sizeof rect);
    if (pc == 0xf07a2) {
        m.entry = 0;
        enter(0,PC_TAG_PASS_OVERLAY);
        return;
    }
    const uint32_t view = inset(entry);
    if (pc == 0xf0527) {
        m.entry = entry;
        /* The border and the camera come before anything of its scene. */
        enter(view,PC_TAG_PASS_NONE);
    } else {
        if (m.entry && entry == m.entry && view != UNKNOWN_VIEW) enter(view,PC_TAG_PASS_SCENE);
        else enter_unclear();
    }
    if (m.view < 0) return;
    ViewTrace *v = &m.now.view[m.view];
    uint16_t *out = pc == 0xf0716 ? v->inner : v->rect;
    for (unsigned i=0; i<4; ++i) out[i] = (uint16_t)rect[i];
}

/* The bodies are the first thing drawn in a view, two frames inside EA900. This
 * is where the main one is recognized and an inset is confirmed. */
static void confirm_view(uint32_t esp)
{
    const uint32_t pc = ram(esp,16) && word(esp) == 0xea941 ? word(esp+12) : 0;
    if (pc == 0xeb664 && !m.entry) enter(0,PC_TAG_PASS_SCENE);
    else if (pc != 0xf071e || !m.entry || m.tag.pass != PC_TAG_PASS_SCENE || !m.tag.view)
        enter_unclear();
    if (m.view >= 0 && m.tag.pass == PC_TAG_PASS_SCENE) m.view_stack = esp;
}

/* ---- Bodies -------------------------------------------------------------- */

static ViewTrace *view(void) { return watching() && m.view >= 0 ? &m.now.view[m.view] : NULL; }

/* The object that owns the bodies keeps two groups of two managers. */
enum { OWNER = 0x1bc, MANAGERS = 0x50, GROUP = 0xb0, TRACK = 0x58 };
_Static_assert(MANAGERS + (PLAYERS-1)*GROUP + (SLOTS/PLAYERS-1)*TRACK + 4 <= OWNER,
               "every manager lies inside the checked owner");

/* Nothing about the bodies of this view can be told from this pass. */
static void skip(ViewTrace *v)
{
    ++s.skipped;
    if (v && v->unread < UINT8_MAX) ++v->unread;
    m.owner = 0;
    m.subject = m.current = -1;
}

/* The traversal updates its transforms first. Read them at its first request. */
static void gather(ViewTrace *v)
{
    const unsigned n = m.tracks;
    if (m.gathered) return;
    m.gathered = 1;
    if (tracks() != n) {
        skip(v);
        return;
    }
    v->known = enabled_mask(word(m.owner+0x10),n,&v->enabled);
    for (unsigned p=0; p<PLAYERS; ++p) for (unsigned t=0; t<n; ++t) {
        const uint32_t manager = word(m.owner+MANAGERS+p*GROUP+t*TRACK);
        const unsigned slot = p*n+t;
        if (!ram(manager,0x11c)) {
            v->known &= (uint16_t)~(1u << slot);
            continue;
        }
        m.manager[slot] = manager;
        /* 79040 gives every tier the same mode: 0 test, 1 never, 2 always. */
        const uint32_t list = word(manager+0xa0);
        if (word(manager+0xa4) && ram(list,4) && ram(word(list),0x14c) &&
            word(word(list)+0x148) == 1) v->hidden |= (uint16_t)(1u << slot);
        /* Every view of an image must find a body in the same place. */
        if (!(m.now.roots & (1u << slot))) {
            memcpy(m.now.root[slot],address(manager+0x10),sizeof m.now.root[slot]);
            m.now.roots |= (uint16_t)(1u << slot);
        } else s.moved += memcmp(m.now.root[slot],address(manager+0x10),sizeof m.now.root[slot]) != 0;
    }
}

enum { ROUTE_NONE, ROUTE_MAIN, ROUTE_EXTRA };

void topspin_motion_actors(uint32_t owner, uint32_t esp, int begin)
{
    if (begin && m.rendering) confirm_view(esp);
    ViewTrace *v = view();
    if (!begin && m.owner && v) gather(v);
    m.owner = m.drawing = 0;
    m.subject = m.current = -1;
    m.route = ROUTE_NONE;
    m.models = m.meshes = 0;
    m.choosing = 0;
    if (!begin || !m.rendering) return;
    const int known = ram(owner,OWNER) && word(owner) == 0x236940;
    if (known) m.drawing = owner;
    if (!watching()) return;
    const unsigned n = tracks();
    if (!v || !n || (m.now.tracks && m.now.tracks != n) || !known) {
        skip(v);
        return;
    }
    m.tracks = m.now.tracks = (uint8_t)n;
    const uint32_t renderer = ram(0x30c148,4) ? word(0x30c148) : 0;
    if (ram(renderer,0x18c)) for (unsigned i=0; i<4; ++i)
        v->viewport[i] = (uint16_t)word(renderer+0x17c+i*4);
    ++s.traversals;
    if (v->traversals < UINT8_MAX) ++v->traversals;
    memset(m.manager,0,sizeof m.manager);
    m.gathered = 0;
    m.owner = owner;
}

static int slot_of(uint32_t manager)
{
    for (int i=0; manager && i<SLOTS; ++i) if (m.manager[i] == manager) return i;
    return -1;
}

/* The same place, read from the owner itself. */
static int slot_drawing(uint32_t manager)
{
    const unsigned n = tracks();
    for (unsigned p=0; manager && p<PLAYERS; ++p) for (unsigned t=0; t<n; ++t)
        if (word(m.drawing+MANAGERS+p*GROUP+t*TRACK) == manager) return (int)(p*n+t);
    return -1;
}

/* The drawing of one body, with everything it carries, until its token ends.
 * A call that starts inside another one belongs to the first. The renderer
 * treats bodies apart, so their draws are named in every image. Only a
 * sequence and the first images after it also keep an account of them. */
static int start_body(uint32_t manager, int route)
{
    ViewTrace *v = view();
    if (m.current >= 0) return 0;
    if (v && m.owner) gather(v);
    const int traced = v && m.owner;
    const int slot = traced ? slot_of(manager) : slot_drawing(manager);
    if (slot < 0) return 0;
    m.current = slot;
    m.route = route;
    m.models = m.meshes = 0;
    if (traced && route == ROUTE_MAIN) v->started |= (uint16_t)(1u << slot);
    m.tag.actor = (uint32_t)slot+1;
    m.tag.valid |= PC_TAG_HAS_ACTOR;
    /* The first images after a sequence are traced too, but verify nothing. */
    if (traced && observing() && route == ROUTE_MAIN && plain_scene())
        m.tag.flags |= PC_TAG_VERIFIED_SCENE;
    mark();
    if (++m.token <= 0) m.token = 1;
    return m.token;
}

/* F1D8B is the routine that draws a body in every traversal. F1BD8 is a pass
 * before it that only some scenes have. */
int topspin_motion_body(uint32_t object, uint32_t esp)
{
    if (!m.drawing || !ram(esp,4)) return 0;
    const uint32_t pc = word(esp);
    if ((pc != 0xf1d8b && pc != 0xf1bd8) || !ram(object,0x20)) return 0;
    return start_body(word(object+0x1c),pc == 0xf1d8b ? ROUTE_MAIN : ROUTE_EXTRA);
}

/* The second half of that pass, which goes straight to the manager. */
int topspin_motion_direct(uint32_t manager, uint32_t esp)
{
    if (!m.drawing || !ram(esp,4) || word(esp) != 0xf1c3b) return 0;
    return start_body(manager,ROUTE_EXTRA);
}

void topspin_motion_body_end(int token)
{
    if (!token || token != m.token || m.current < 0) return;
    /* Later draws of this view belong to nobody in particular. */
    m.current = -1;
    m.route = ROUTE_NONE;
    m.models = m.meshes = 0;
    m.tag.actor = 0;
    m.tag.valid &= ~PC_TAG_HAS_ACTOR;
    m.tag.flags &= ~PC_TAG_VERIFIED_SCENE;
    mark();
}

/* The manager drawing now is the one of the body, and not of its racket. */
static int own(void)
{
    return m.current >= 0 && m.models && m.models <= MODELS &&
           m.model[m.models-1] == m.manager[m.current];
}

static void add(uint8_t *count) { if (*count < UINT8_MAX) ++*count; }

/* 790DB asks for the tier of a visibility test and 79AFB for the one to draw. */
static void tier_start(ViewTrace *v, uint32_t esp)
{
    m.choosing = 0;
    if (!ram(esp,8)) return;
    const uint32_t pc = word(esp), position = word(esp+4);
    if (pc == 0x790db) {
        gather(v);
        m.subject = m.owner && position > 0x10 ? slot_of(position-0x10) : -1;
    } else m.choosing = pc == 0x79afb && m.route == ROUTE_MAIN && own();
}

/* A mesh is counted when it ends, by whether it wrote triangles. */
static void mesh_end(ViewTrace *v)
{
    const uint16_t bit = (uint16_t)(1u << m.current);
    if (m.route != ROUTE_MAIN) {
        if (m.emitted) v->early |= bit;
    } else if (!m.emitted) add(&v->silent[m.current]);
    else if (own()) {
        add(&v->own[m.current]);
        v->drawn |= bit;
    } else add(&v->carried[m.current]);
}

/* F14A0 compares coordinates numerically. Match both signs of zero
 * without doing floating-point work on the guest thread. */
static int ball_position(const uint32_t xyz[3], uint32_t at)
{
    for (unsigned c=0; c<3; ++c) {
        const uint32_t a=xyz[c], b=word(at+4*c);
        if ((a & 0x7fffffff) >= 0x7f800000 || (a != b && ((a | b) & 0x7fffffff))) return 0;
    }
    return 1;
}

static int ball_sample(uint32_t owner, uint32_t model)
{
    return m.now.ball_present && plain_scene() && word(owner+0x10) == m.app+0x144 &&
           *address(m.app+0x144) == 1 && ball_position(m.now.ball,m.app+0x148) &&
           ball_position(m.now.ball,model+0x130) && ball_position(m.now.ball,model+0x1a0);
}

/* Both later calls use the return slot occupied by EA941 at the start of
 * this view. Check the call and the virtual target together. */
static int ball_owner_call(uint32_t target)
{
    const uint32_t p=m.view_stack;
    if (!ram(p,16) || !ram(0x236954,8) || word(p+12) != (m.view ? 0xf071e : 0xeb664)) return 0;
    return (word(p) == 0xea9c2 && word(0x236958) == target) ||
           (word(p) == 0xea9d8 && word(0x236954) == target);
}

static int ball_shadow_call(uint32_t esp, uint32_t owner, uint32_t renderer)
{
    return ball_owner_call(0xf2bd0) && ram(renderer,0x148) &&
           esp+0x12c == ((m.view_stack-4) & ~15u) && word(esp+0x78) == owner &&
           word(esp+0x44) == renderer+0x110 && !*address(owner+0x31);
}

/* 134400 appends once per traversal, even when a second view sees the
 * same sample. Preserve the ring order separately from the draw order. */
static int ball_path(uint32_t trail, PcBallPath *path)
{
    const uint32_t ring=word(trail+0x14), head=word(trail+0x18);
    if (word(trail+0x10) != PC_TRAIL_RING || head >= PC_TRAIL_RING ||
        !span(ring,PC_TRAIL_RING,12) || !ball_position(m.now.ball,ring+12*head)) return 0;
    path->head = head;
    for (unsigned i=0, slot=head; i<PC_TRAIL_SAMPLES; ++i) {
        const uint32_t at=ring+12*slot;
        for (unsigned c=0; c<3; ++c)
            if ((word(at+4*c) & 0x7fffffff) >= 0x7f800000) return 0;
        memcpy(path->xyz[i],address(at),sizeof path->xyz[i]);
        slot = slot ? slot-1 : PC_TRAIL_RING-1;
    }
    return 1;
}

/* A vertical projection onto Y=h preserves X, Z and W. Read bits so
 * that checking the temporary receiver never affects the guest FPU. */
static int ball_plane(uint32_t renderer, float *ground)
{
    for (unsigned i=0; i<16; ++i) {
        const uint32_t x=word(renderer+0xd0+4*i);
        if (i == 13) {
            if ((x & 0x7fffffff) >= 0x7f800000) return 0;
            memcpy(ground,&x,4);
        } else if (i == 0 || i == 10 || i == 15) {
            if (x != 0x3f800000) return 0;
        } else if (x & 0x7fffffff) return 0;
    }
    return 1;
}

/* 146950 uses a directional light and a receiver at Y=0. Its projection
 * is singular. Validate the actual rows as bits on the guest thread. */
static int ball_cast_plane(uint32_t renderer, const PcBallLight *light)
{
    uint32_t d[3];
    memcpy(d,light->direction,sizeof d);
    if ((word(renderer+0xac) & 0x7fffffff) || !ball_position(d,renderer+0x110) ||
        !d[1] || d[1] >= 0x7f800000) return 0;
    for (unsigned i=0; i<16; ++i) {
        const uint32_t x=word(renderer+0xd0+4*i);
        const uint32_t want=i == 0 || i == 10 || i == 15 ? d[1] :
                            i == 4 || i == 6 ? (d[i-4] ^ 0x80000000u) : 0;
        if (x != want && ((x | want) & 0x7fffffff)) return 0;
    }
    return 1;
}

/* 746B0 already prepared these matrices. 708F0 can still be pending at
 * mesh entry, so its cached upload pointers can refer to the last pass. */
static int ball_matrices(uint32_t model, uint32_t renderer, unsigned group, uint32_t trail,
                         const PcBallLight *light)
{
    const int shadow=group == PC_BALL_SHADOW || light;
    if (!ram(renderer,0x148) || word(renderer+0x6c) != (uint32_t)shadow || !ram(0x30c250,0x140)) return 0;
    const uint32_t clip=shadow ? 0x30c350 : 0x30c2d0, camera=shadow ? 0x30c310 : 0x30c250;
    PcReplayBall pose = {0};
    if (shadow) {
        const uint32_t options=word(0x30c150);
        if (!ram(options,0x65) || *address(options+0x64) == 1) return 0;
        if (light) pose.light = *light;
        if (light && light->count) {
            if (!ball_cast_plane(renderer,light)) return 0;
        } else if (!ball_plane(renderer,&pose.ground)) return 0;
    }
    if (group >= PC_BALL_TRAIL && !ball_path(trail,&pose.path)) return 0;
    if (memcmp(address(0x30c290),address(model+0x170),sizeof pose.world)) return 0;
    memcpy(pose.world,address(0x30c290),sizeof pose.world);
    memcpy(pose.camera,address(camera),sizeof pose.camera);
    memcpy(pose.clip,address(clip),sizeof pose.clip);
    if (group == PC_BALL_VISIBLE) ++s.ball_matrices;
    return replay_ball_publish(&replay_balls,&m.tag,group,&pose);
}

static int ball_mesh_call(uint32_t model, uint32_t esp)
{
    if (!ram(esp,0x94) || !ram(0x30c148,12)) return 0;
    const uint32_t pc=word(esp);
    return (pc == 0x6bc4c || pc == 0x6bc74 || pc == 0x6bc97) &&
           word(esp+0x30) == 0x6bcd2 && word(esp+0x3c) == 0x6b9fc &&
           word(esp+0x40) == model+0x170;
}

/* F2430 tail-calls F2210. Only selector zero enters 135030 through
 * 1343A0. Its saved EDI is a depth ordinal and EBX points into the
 * sorted XYZ array. Neither gives the age of the copy. */
static unsigned ball_trail_pass(uint32_t owner, uint32_t body, uint32_t model, uint32_t esp)
{
    const uint32_t p=m.view_stack, trail=word(owner+0x2c);
    if (model == body || !ram(body,0x1b0) || word(body) != 0x222b9c || word(body+0x11c) == 1 ||
        !ram(model,0x1b0) || word(model) != 0x222b9c || word(model+0x11c) != 2 ||
        !ball_mesh_call(model,esp) || word(esp+0x48) != 0x13529a ||
        !ball_owner_call(0xf2430) || !ram(p-0x38,0x38) || esp+0x8c != ((p-0x38) & ~7u) ||
        !ram(trail,0x20) || word(trail+0x1c) != 0 || word(p-0x34) != 0x1343b1 ||
        word(p-0x30) != trail+0x10 || word(p-0x2c) != 0xf2313 ||
        !ball_sample(owner,body)) return PC_TAG_PASS_BALL_TRAIL_HELD;
    const uint32_t copies=word(trail), ordinal=word(esp+0x34);
    if (!ram(copies,0x10) || word(copies) != 0x243074 || word(esp+0x44) != copies ||
        !ram(0x243078,4) || word(0x243078) != 0x135030 || word(copies+4) != model ||
        word(copies+8) != PC_BALL_TRAILS || word(copies+12) != 3 || ordinal >= PC_BALL_TRAILS ||
        !span(0x30d1c8,PC_BALL_TRAILS,12)) return PC_TAG_PASS_BALL_TRAIL_HELD;
    const uint32_t at=0x30d1c8+12*ordinal;
    uint32_t xyz[3];
    memcpy(xyz,address(at),sizeof xyz);
    if (word(esp+0x18) != at || !ball_position(xyz,model+0x130) || !ball_position(xyz,model+0x1a0) ||
        !ball_matrices(model,word(0x30c148),PC_BALL_TRAIL+ordinal,trail,NULL)) return PC_TAG_PASS_BALL_TRAIL_HELD;
    ++s.ball_trail_sent;
    return PC_TAG_PASS_BALL_TRAIL+ordinal;
}

static int ball_vector(float out[3], uint32_t at)
{
    for (unsigned c=0; c<3; ++c)
        if ((word(at+4*c) & 0x7fffffff) >= 0x7f800000) return 0;
    memcpy(out,address(at),12);
    return 1;
}

/* In F2BD0 the nearest player is chosen before visibility and materials.
 * Check the actual loop indices against the selected pair. The copy
 * may still be at the last depth-sorted trail point. */
static unsigned ball_cast_pass(uint32_t owner, uint32_t body, uint32_t model, uint32_t esp, int lit)
{
    const unsigned held=PC_TAG_PASS_BALL_CAST_HELD;
    const uint32_t size=lit ? 0x1a8 : 0x19c;
    if (body == model || !ram(owner,OWNER) || *address(owner+0x31) != 1 ||
        !ram(body,0x1b0) || word(body) != 0x222b9c || word(body+0x11c) == 1 ||
        !ram(model,0x1b0) || word(model) != 0x222b9c || word(model+0x11c) != 2 ||
        !ram(0x222bb0,8) || word(0x222bb0) != 0x6bca0 || word(0x222bb4) != 0x6b9e0 ||
        !ball_mesh_call(model,esp) || !ball_owner_call(0xf2bd0) || !ram(esp,size) ||
        esp+size != ((m.view_stack-4) & ~15u) || !ball_sample(owner,body) || !ball_sample(owner,model))
        return held;
    const uint32_t frame=esp+size-0xe0, renderer=word(0x30c148);
    const unsigned p=word(frame+0x54), t=word(frame+0x50), n=tracks();
    if (word(frame-8) != 0xf2f5f || word(frame-4) != model || word(frame+0x2c) != owner ||
        p >= PLAYERS || t >= n || word(frame+0x28) != p || word(frame+0x20) != t ||
        word(esp+(lit ? 0x68 : 0x5c)) != owner+0x19c) return held;
    const uint32_t entry=owner+MANAGERS+p*GROUP+t*TRACK, manager=word(entry);
    const unsigned slot=p*n+t;
    PcBallLight light={.actor=slot+1,.tracks=n,.count=word(owner+0x1a0)};
    if (word(esp+0x44) != (lit ? renderer+0xd0 : entry) ||
        !ram(manager,0x11c) || !ball_vector(light.player,manager+0x10) ||
        ((m.now.roots & (1u << slot)) && memcmp(m.now.root[slot],light.player,12))) return held;
    unsigned i=0;
    if (lit) {
        const uint32_t list=word(owner+0x1a4), record=word(esp+0x64);
        i=word(esp+0x60);
        if (light.count > PC_BALL_LIGHTS || i >= light.count || !span(list,light.count,28) ||
            word(esp+0x5c) != 28*i || record != list+28*i ||
            !ball_vector(light.source,record) || !ball_vector(light.direction,record+12)) return held;
    } else if (light.count) return held;
    if (!ball_matrices(model,renderer,PC_BALL_CAST+i,0,&light)) return held;
    ++s.ball_cast_sent;
    return PC_TAG_PASS_BALL_CAST+i;
}

/* EA900 draws the visible model after the players. F1E50 can traverse
 * its materials twice. F31C3 uses the body. F2F5F and the trail share
 * the other model. Never infer their roles from the geometry. */
static void ball_mesh(uint32_t mesh, uint32_t esp)
{
    if (!observing() || m.view < 0 || m.view >= VIEWS || m.current >= 0 ||
        m.tag.pass != PC_TAG_PASS_SCENE || !ram(m.app,0x647c)) return;
    const uint32_t owner = word(m.app+0x6408);
    if (!ram(owner,0x34) || word(owner) != 0x236940) return;
    const uint32_t model = word(owner+0x24), copy = word(owner+0x28);
    if (copy && mesh >= 4 && mesh-4 == copy) {
        const uint32_t from=ram(esp,0x4c) ? word(esp+0x48) : 0;
        if (from == 0x146b54 || from == 0x1469b1) {
            ++s.ball_casts;
            m.tag.pass = ball_cast_pass(owner,model,copy,esp,from == 0x146b54);
        } else if (copy != model || from == 0x13529a) {
            ++s.ball_trails;
            m.tag.pass = ball_trail_pass(owner,model,copy,esp);
        }
        if (m.tag.pass != PC_TAG_PASS_SCENE) {
            m.ball_depth = 1;
            mark();
            return;
        }
    }
    if (mesh != model+4 || !ram(model,0x1b0) || word(model) != 0x222b9c) return;
    ++s.ball_model;
    if (!ball_mesh_call(model,esp)) return;
    const uint32_t renderer=word(0x30c148), caller=word(esp+0x48);
    const int shadow=caller == 0xf31c3;
    if (shadow) {
        if (!ball_shadow_call(esp,owner,renderer)) return;
        ++s.ball_shadows;
    } else {
        if (caller != 0xf213d || word(esp+0x44) != owner || word(esp+0x90) != 0xea98e) return;
        ++s.ball_visible;
    }
    /* F14A0 copied the applied position into the model. 662C0 built the
     * world matrix for this view. An uncertain ball must not join the
     * camera search or be averaged as an ordinary slow rigid object. */
    const int known = word(model+0x11c) == 2 && ball_sample(owner,model) &&
        ball_matrices(model,renderer,shadow ? PC_BALL_SHADOW : PC_BALL_VISIBLE,0,NULL);
    m.ball_depth = 1;
    if (shadow) {
        if (known) ++s.ball_shadow_sent;
        m.tag.pass = known ? PC_TAG_PASS_BALL_SHADOW : PC_TAG_PASS_BALL_SHADOW_HELD;
    } else {
        if (known) ++s.ball_sent[m.view];
        m.tag.pass = known ? PC_TAG_PASS_BALL : PC_TAG_PASS_BALL_HELD;
    }
    mark();
}

void topspin_motion_draw(TopspinDrawEvent event, uint32_t a, uint32_t b)
{
    if (!m.drawing && watch_ball && m.phase == PC_TAG_PHASE_REPLAY) {
        if (event == TOPSPIN_DRAW_MESH) {
            if (m.ball_depth) ++m.ball_depth;
            else ball_mesh(a,b);
        } else if (event == TOPSPIN_DRAW_MESH_END && m.ball_depth && !--m.ball_depth) {
            m.tag.pass = PC_TAG_PASS_SCENE;
            mark();
        }
    }
    ViewTrace *v = view();
    if (!m.owner || !v) return;
    switch (event) {
    case TOPSPIN_DRAW_TIER:
        tier_start(v,a);
        break;
    case TOPSPIN_DRAW_TIER_END:
        if (m.choosing && m.current >= 0) v->tier[m.current] = (uint8_t)(a < 14 ? a+1 : 15);
        m.choosing = 0;
        break;
    case TOPSPIN_DRAW_MODEL:
        if (m.current < 0) break;
        if (m.models < MODELS) m.model[m.models] = a;
        ++m.models;
        break;
    case TOPSPIN_DRAW_MODEL_END:
        if (m.current >= 0 && m.models) --m.models;
        break;
    case TOPSPIN_DRAW_MESH:
        if (m.current >= 0 && !m.meshes++) m.emitted = 0;
        break;
    case TOPSPIN_DRAW_MESH_END:
        if (m.current >= 0 && m.meshes && !--m.meshes) mesh_end(v);
        break;
    }
}

void topspin_motion_geometry(int known, uint32_t indices)
{
    ViewTrace *v = view();
    if (!m.owner || !v) return;
    if (m.current >= 0 && m.meshes) {
        if (known) m.emitted += indices != 0;
        else v->known &= (uint16_t)~(1u << m.current);
    } else if (!known || indices) {
        /* Shadows and whatever else the traversal draws between bodies. */
        ++s.other;
        if (v->other < UINT16_MAX) ++v->other;
    }
}

/* The answer of the title's own visibility test. F1ADD decides whether a body
 * is drawn at all, and 79B92 repeats the test inside its drawing. */
void topspin_motion_visible(uint32_t pc, int visible)
{
    ViewTrace *v = view();
    if (!m.owner || !v) return;
    if (pc == 0xf1add && m.subject >= 0) {
        const uint16_t bit = (uint16_t)(1u << m.subject);
        v->asked |= bit;
        if (visible) v->visible |= bit;
    } else if (pc == 0x79b92 && m.route == ROUTE_MAIN && own() && !visible)
        v->refused |= (uint16_t)(1u << m.current);
}

/* The bones that a mesh of a body sends: a 40h matrix for each index, 30h of
 * it uploaded. None of those numbers may be infinite or invalid. The palette,
 * its indices and their count are the arguments above the return address. This
 * reads up to 3 KB for each mesh, so it is done only for the detailed trace. */
void topspin_motion_palette(uint32_t esp)
{
    if (!detailed) return;
    ViewTrace *v = view();
    if (!m.owner || !v || !observing() || m.route != ROUTE_MAIN || !own()) return;
    const uint32_t palette = ram(esp,16) ? word(esp+4) : 0;
    const uint32_t indices = palette ? word(esp+8) : 0;
    const uint32_t count = palette ? word(esp+12) : 0;
    uint32_t digest = v->bones[m.current] ? v->bones[m.current] : 2166136261u;
    int bad = 0;
    if (!count || count > 64 || (indices & 1) || !ram(indices & ~3u,count*2+4)) {
        add(&v->unread_bones[m.current]);
        return;
    }
    for (uint32_t i=0; i<count; ++i) {
        uint16_t bone;
        memcpy(&bone,address(indices+i*2),sizeof bone);
        const uint64_t place = (uint64_t)palette+bone*0x40u;
        const uint32_t at = (uint32_t)place;
        if (place > UINT32_MAX || !ram(at,0x30)) {
            add(&v->unread_bones[m.current]);
            return;
        }
        for (unsigned k=0; k<12; ++k) {
            const uint32_t value = word(at+k*4);
            bad |= (value & 0x7f800000u) == 0x7f800000u;
            digest = (digest^value)*16777619u;
        }
    }
    v->bones[m.current] = digest ? digest : 1;
    if (bad) add(&v->broken[m.current]);
}

/* ---- Judgement of one image ---------------------------------------------
 * Everything here is a lead. A tier change, a cull or a jump can be what the
 * title wants, and an image without any of them can still flicker later on. */

static uint8_t least(uint8_t a, uint8_t b) { return a < b ? a : b; }
static uint8_t most(uint8_t a, uint8_t b) { return a > b ? a : b; }

static uint8_t stopped_at(const ViewTrace *v, unsigned bit)
{
    unsigned causes = 0;
    if (!(v->asked & bit)) causes |= 1u << CAUSE_UNSEEN;
    else if (!(v->visible & bit)) causes |= 1u << CAUSE_CULL;
    if (!(v->enabled & bit)) causes |= 1u << CAUSE_RECORD;
    if (causes) return (uint8_t)causes;
    return (uint8_t)(1u << (!(v->started & bit) ? CAUSE_UNSEEN :
                            v->refused & bit ? CAUSE_REFUSED : CAUSE_EMPTY));
}

static int returned(Flap *f, uint8_t value)
{
    int flap = 0;
    if (f->now && value != f->now) {
        flap = value == f->former && f->age <= BLINK;
        f->former = f->now;
        f->age = 0;
    }
    if (f->age < UINT8_MAX) ++f->age;
    f->now = value;
    return flap;
}

static void restart(Flap *f, uint8_t value)
{
    f->now = value;
    f->former = f->age = 0;
}

static void absent(Presence *p, BodyCounts *c, const ViewTrace *v, unsigned bit)
{
    const uint8_t causes = stopped_at(v,bit);
    for (unsigned i=0; i<CAUSES; ++i) c->gone[i] += causes>>i & 1;
    if (p->run >= 0) {
        /* Absent, drawn for a moment, absent again. */
        if (p->run > 0 && p->run <= BLINK && p->after_absence) {
            ++c->flash;
            ++s.flashes;
            anomaly(ANOMALY_FLASH);
        }
        p->run = 0;
        p->causes = 0;
    }
    p->causes |= causes;
    if (p->run > -1000000) --p->run;
}

static void body(unsigned camera, unsigned slot, const UpdateTrace *u)
{
    const ViewTrace *v = &u->view[camera];
    Presence *p = &s.presence[camera][slot];
    BodyCounts *c = &s.body[camera][slot];
    const unsigned bit = 1u << slot;
    /* What happened between two images can only be told if both were judged. */
    if (p->update+1 != u->update) memset(p,0,sizeof *p);
    if (v->unread || v->traversals != 1 || !(v->known & bit)) {
        ++c->unknown;
        memset(p,0,sizeof *p);
        return;
    }
    p->update = u->update;
    if (v->enabled & bit) ++c->enabled;
    if (v->early & bit) ++c->early;
    c->silent += v->silent[slot];
    c->unread_bones += v->unread_bones[slot];
    if (v->broken[slot]) {
        ++c->broken;
        anomaly(ANOMALY_BONES);
    }
    if (!(v->drawn & bit)) {
        absent(p,c,v,bit);
        return;
    }
    const uint8_t tier = v->tier[slot], meshes = v->own[slot], carried = v->carried[slot];
    if (p->run <= 0) {
        if (p->known && -p->run <= BLINK) {
            s.blinks += p->run < 0;
            if ((uint32_t)-p->run > c->longest) c->longest = (uint32_t)-p->run;
            for (unsigned i=0; i<CAUSES; ++i) if (p->causes>>i & 1) {
                ++c->blink[i];
                anomaly(ANOMALY_BLINK+i);
            }
        }
        p->after_absence = p->run < 0;
        p->run = 0;
        p->bones = 0;
    }
    if (p->run < 1000000) ++p->run;
    p->known = 1;
    c->own_min = c->drawn ? least(c->own_min,meshes) : meshes;
    c->own_max = most(c->own_max,meshes);
    c->carried_min = c->drawn ? least(c->carried_min,carried) : carried;
    c->carried_max = most(c->carried_max,carried);
    ++c->drawn;
    if (tier && tier <= 8) c->tiers |= (uint8_t)(1u << (tier-1));
    /* The cursor moved and not one bone did. */
    if (p->bones && p->bones == v->bones[slot] && u->stepped &&
        !(u->flags & PC_TAG_DISCONTINUITY)) ++c->still;
    p->bones = v->unread_bones[slot] ? 0 : v->bones[slot];
    if (p->tier.now != tier) {
        /* Another tier is another model, with its own number of meshes. */
        if (p->tier.now) ++c->tier;
        restart(&p->own,meshes);
        p->bones = 0;
    } else if (returned(&p->own,meshes)) {
        /* A part of the body went missing and came back. */
        ++c->own_flap;
        anomaly(ANOMALY_MESHES);
    }
    if (returned(&p->carried,carried)) {
        ++c->carried_flap;
        anomaly(ANOMALY_MESHES);
    }
    if (returned(&p->tier,tier)) {
        ++c->tier_flap;
        anomaly(ANOMALY_TIER);
    }
}

static float distance(const float *a, const float *b)
{
    float sum = 0;
    for (unsigned i=0; i<3; ++i) sum += (a[i]-b[i])*(a[i]-b[i]);
    return sum;
}

/* ---- Images shown instead of others --------------------------------------
 * The title hands its camera to the renderer at the start of an update and
 * moves or hides the bodies later in it. At a cut it can draw one or two images
 * of the next shot, or of nobody, from the place of the last one. On the display
 * they are a blink. The bodies of the main view are known here, before the title
 * asks for the swap, so the host can leave the last good image on for that long.
 * The title still draws everything, at its own pace, and knows nothing of it. */

static void report_holds(void)
{
    if ((hold.images || hold.after) && topspin_motion_line())
        fprintf(stderr,"[SCENE-HOLD] %s seq=%u mode=%s images=%u held=%u after=%u after_held=%u"
                " hidden=%u moved=%u both=%u cut=%u back=%u gone=%u capped=%u unclear=%u"
                " left=%u left_sq=%.0f passed=%u passed_sq=%.0f"
                " over=%u first=%u jumped=%u needed=%u wrong=%u wrong_at=%u wrong_sq=%.0f jumps=%u"
                " dropped=%u missed=%u\n",
                hold.phase == PC_TAG_PHASE_REPLAY ? "replay" : "scene",hold.id,
                hold.mode < 0 ? "count" : "on",hold.images,hold.held,hold.after,hold.held_after,
                hold.hidden,hold.moved,hold.both,hold.cut,hold.back,hold.gone,hold.capped,
                hold.unclear,hold.left,hold.left_max,hold.passed,hold.passed_min,hold.over,
                hold.first,hold.jumped,hold.needed,hold.wrong,hold.wrong_at,hold.wrong_max,hold.jumps,
                hold.dropped,hold.missed);
    hold.id = hold.phase = hold.images = hold.after = hold.tail = 0;
    hold.held = hold.held_after = hold.hidden = hold.moved = hold.both = 0;
    hold.cut = hold.back = hold.gone = hold.capped = hold.unclear = 0;
    hold.left = hold.passed = 0;
    hold.left_max = hold.passed_min = 0;
    hold.dropped = hold.over = hold.first = hold.jumped = hold.needed = hold.missed = 0;
    hold.wrong = hold.wrong_at = hold.jumps = 0;
    hold.wrong_max = 0;
    hold.fresh = 0;
}

/* The longest way, squared, between one of these places and where that body is
 * now. */
static float moved(unsigned bodies, float (*from)[3])
{
    float most = 0;
    bodies &= m.now.roots;
    for (unsigned k=0; k<SLOTS; ++k) if (bodies & (1u << k)) {
        const float d = distance(from[k],m.now.root[k]);
        if (d > most && d < 1e18f) most = d;
    }
    return most;
}

/* A sequence may hold its share, and what follows it a few of its first images.
 * Live play is out of reach after that. */
static int room(int after)
{
    return after ? hold.after <= SETTLE && hold.held_after < SETTLE_HOLDS :
                   hold.held < HOLD_LIMIT;
}

static void keep(int after)
{
    ++hold.run;
    ++*(after ? &hold.held_after : &hold.held);
    if (hold.mode > 0) pc_frame_hold(m.serial);
}

/* A rule matched and the image is shown anyway. */
static void let_pass(int after, float way)
{
    if (!hold.wrong++) hold.wrong_at = after ? hold.after : 0;
    if (way > hold.wrong_max) hold.wrong_max = way;
}

/* This image lost these bodies and its camera did not cut. 1 if it is held.
 * Leaving the picture is not enough, because a body can walk out of it or the
 * camera can turn away: the title has to hide one of them or put it somewhere
 * else. Two that vanish in the same step and leave nobody are enough for one
 * image, but not for a second. -1 if it had to be held and could not. */
static int keep_last(const ViewTrace *v, unsigned lost, int after)
{
    const float way = moved(lost & hold.roots,hold.root);
    const int hidden = (lost & v->hidden) != 0, away = way > (float)HOLD_AWAY*HOLD_AWAY;
    const int both = !hold.run && !v->drawn && (lost & (lost-1));
    if (!hidden && !away && !both) {
        if (!hold.run) ++hold.left;
        if (way > hold.left_max) hold.left_max = way;
        return 0;
    }
    /* What was held for the end of a sequence does not count here. */
    if (hold.missing >= HOLD_RUN) return -1;
    if (!room(after)) {
        hold.capped += !after;
        return -1;
    }
    hold.hidden += hidden;
    hold.moved += away;
    hold.both += both;
    ++hold.missing;
    keep(after);
    return 1;
}

/* The recording is no longer playing, although the replay is still open. */
static int playback_stopped(void)
{
    if (m.phase != PC_TAG_PHASE_REPLAY || !s.rendered || !ram(m.app,0x647c)) return 0;
    const uint32_t r = word(m.app+0x6418);
    return ram(r,0xb10) && word(r) == 0x237c1c && word(r+0xaa0) != 2;
}

/* The image being drawn takes the place of the one last shown, unless
 * - it is one of the two that a replay draws after its recording has stopped.
 *   100560 stops it in its last step, and EFF40 drops the cameras of the replay
 *   in that same update. That leaves the camera of the match, with the players
 *   still where the recording had them. The title gets the event of the end in
 *   the next update, which has already put the live match back,
 * - it is the first of live play after a sequence. The title gets the event of
 *   the end after it has handed over its camera. It answers with the camera of
 *   the match for the places the players have, and then moves them,
 * - a body jumped in one of the next few, under a camera that did not cut,
 * - it lost a body that the one shown had, under a camera that did not cut.
 * Nothing else is held in live play, nor the steps of a replay, whose recording
 * may hide a body. */
static void judge(void)
{
    const ViewTrace *v = &m.now.view[0];
    const uint16_t all = (uint16_t)((1u << m.now.tracks*PLAYERS)-1);
    const int after = !s.id;
    const int next = m.serial == hold.update+1;
    const int first = after && hold.fresh, stopped = playback_stopped();
    /* A replay that already ended on the camera of the match lost nothing, and a
     * recording that the player stops keeps its cameras in that image. */
    const int dropped = stopped && hold.drew_views > 1 && m.now.expected == 1;
    const int over = stopped && !dropped && !m.now.stepped;
    ++*(after ? &hold.after : &hold.images);
    if (after) --hold.tail;
    hold.fresh = 0;
    hold.update = m.serial;
    /* Against the image before, held or not: a body moves once, and the camera
     * that follows it comes one image later. */
    float step = -1;
    const float way = next && hold.drew ? moved(hold.drew_roots,hold.drew_root) : 0;
    const int away = way > (float)HOLD_AWAY*HOLD_AWAY;
    const int stale = away && m.applied.known && hold.drew_camera.known &&
                      hold.drew_camera.object == m.applied.object &&
                      !leap(&hold.drew_camera,&m.applied,&step);
    hold.drew = 1;
    hold.drew_roots = m.now.roots;
    memcpy(hold.drew_root,m.now.root,sizeof hold.drew_root);
    hold.drew_camera = m.applied;
    hold.drew_views = m.now.expected;
    uint32_t *ending = first ? &hold.first : dropped && !hold.dropped ? &hold.dropped :
                       over && !hold.over ? &hold.over : NULL;
    const int settling = after && stale;
    if (next && (ending || settling) && room(after)) {
        ++*(ending ? ending : &hold.jumped);
        hold.needed += ending && away;
        keep(after);
        return;
    }
    hold.missed += ending != NULL;
    const int due = settling || ((ending || over) && away);
    if (!m.now.tracks || v->traversals != 1 || v->unread || v->known != all ||
        !(m.now.returned & 1) || !m.applied.known) {
        ++hold.unclear;
        hold.known = hold.run = hold.missing = 0;
        if (due) let_pass(after,way);
        return;
    }
    /* The display may no longer show the image that was judged before a gap. */
    if (hold.known && !next) {
        ++hold.unclear;
        hold.known = hold.run = hold.missing = 0;
    }
    int why = 0;
    const int same = hold.known && hold.tracks == m.now.tracks;
    const int cut = hold.known && (!same || hold.camera.object != m.applied.object ||
                                   (why = leap(&hold.camera,&m.applied,&step)));
    const unsigned lost = same && (m.phase == PC_TAG_PHASE_REACTION || after) ?
                          hold.drawn & v->enabled & ~v->drawn : 0;
    const int kept = lost && !cut ? keep_last(v,lost,after) : 0;
    if (kept > 0) return;
    if (kept < 0 || due) let_pass(after,way);
    else if (stale && m.phase == PC_TAG_PHASE_REACTION) ++hold.jumps;
    if (lost && cut && !hold.run) {
        /* Usual at a real cut. A short step here is a cut that was none. */
        ++hold.passed;
        if ((why & LEAP_FAR) && step > 0 && (hold.passed_min <= 0 || step < hold.passed_min))
            hold.passed_min = step;
    }
    if (hold.run) ++*(cut ? &hold.cut : lost ? &hold.gone : &hold.back);
    hold.run = hold.missing = 0;
    hold.known = 1;
    hold.tracks = m.now.tracks;
    hold.drawn = v->drawn;
    hold.roots = m.now.roots;
    memcpy(hold.root,m.now.root,sizeof hold.root);
    hold.camera = m.applied;
}

static void judge_main(void)
{
    if (!watching()) {
        hold.known = hold.run = hold.missing = hold.drew = 0;
        hold.drew_views = 0;
        /* A sequence that ended while its last image was being drawn leaves it on
         * the display. After a wipe the players have long been in their place. */
        if (m.image) hold.update = m.serial;
        else {
            hold.missed += hold.fresh != 0;
            hold.fresh = 0;
        }
        return;
    }
    if (!hold.mode) {
        const char *choice = getenv("TOPSPIN_SCENE_HOLD");
        hold.mode = choice && !strcmp(choice,"0") ? -1 : 1;
    }
    fenv_t environment;
    const int saved = !fegetenv(&environment);
    judge();
    if (saved) fesetenv(&environment);
    if (!s.id && !hold.tail) report_holds();
}

static void examine(void)
{
    const uint32_t h = s.history;
    UpdateTrace *u = &m.now;
    const unsigned n = u->tracks*PLAYERS;
    ++s.rendered;
    for (unsigned v=0; v<VIEWS; ++v) {
        const ViewTrace *w = &u->view[v];
        Camera *c = &s.camera[v];
        const unsigned bit = 1u << v;
        if (u->returned & bit) {
            ++c->returned;
            memcpy(c->rect,w->rect,sizeof c->rect);
            memcpy(c->inner,w->inner,sizeof c->inner);
            memcpy(c->viewport,w->viewport,sizeof c->viewport);
            if (!w->traversals && !w->unread) {
                ++c->empty;
                anomaly(ANOMALY_VIEW);
            }
        } else if ((u->expected & bit) && !u->unclear) {
            ++c->missed;
            anomaly(ANOMALY_VIEW);
        }
        /* Each camera has its own history of each body. */
        if (w->traversals || w->unread) for (unsigned k=0; k<n; ++k) body(v,k,u);
        /* Something changed the enable bytes between the sample and the draw. */
        if (u->sampled && w->traversals && ((w->enabled^u->applied) & w->known & u->applied_known))
            ++s.altered;
    }
    /* The cameras were counted before they were drawn. Once that has failed
     * the number is withheld for the rest of the sequence. */
    if (u->expected && u->returned != u->expected) {
        ++s.uncounted;
        s.views_unsure = 1;
    }
    s.unclear += u->unclear;
    const UpdateTrace *last = h ? &ring[(h-1)%RING] : NULL;
    const UpdateTrace *before = h > 1 ? &ring[(h-2)%RING] : NULL;
    if (last && before && !((u->flags | last->flags) & PC_TAG_DISCONTINUITY)) {
        /* One update far away from both neighbours, which are close together. */
        const unsigned shared = u->roots & last->roots & before->roots &
                                u->view[0].drawn & last->view[0].drawn & before->view[0].drawn;
        for (unsigned k=0; k<n; ++k) {
            if (!(shared & (1u << k))) continue;
            const float out = distance(last->root[k],before->root[k]);
            const float back = distance(last->root[k],u->root[k]);
            const float across = distance(before->root[k],u->root[k]);
            if (out > 0.01f && back > 0.01f && across*16 < out && across*16 < back) {
                ++s.jumps;
                if (out > s.jump_max) s.jump_max = out;
                anomaly(ANOMALY_JUMP);
            }
        }
    }
    ring[h%RING] = *u;
    ++s.history;
    if (s.reason) {
        if (s.remaining) --s.remaining;
        else dump();
    }
}

static void report(void)
{
    uint32_t lost = 0;
    for (unsigned v=0; v<VIEWS; ++v) lost += s.camera[v].missed+s.camera[v].empty;
    if (topspin_motion_line())
        fprintf(stderr,"[REPLAY-TRACE] end %s seq=%u first=%u last=%u updates=%u images=%u"
            " shots=%u%s doubtful=%u far=%u turned=%u step_sq=%.0f cut_sq=%.0f"
            " uncounted=%u unclear=%u traversals=%u skipped=%u"
            " other_draws=%u excess=%u moved=%u records=%u samples=%u out_of_range=%u"
            " early_end=%u late_start=%u altered=%u jumps=%u jump_sq=%.3f other_threads=%u"
            " blinks=%u flashes=%u views_lost=%u anomalies=%04X detail=%d\n",
            name(),s.id,s.first,s.last,s.updates,s.rendered,s.shots,
            s.shot_unsure ? "?" : "",s.doubtful,s.distant,s.turned,s.step_max,s.cut_min,
            s.uncounted,s.unclear,s.traversals,s.skipped,s.other,
            s.excess,s.moved,s.records,s.samples,s.out_of_range,s.early_end,s.late_start,s.altered,
            s.jumps,s.jump_max > 0 ? s.jump_max : 0.0f,
            (unsigned)atomic_load_explicit(&strangers,memory_order_relaxed),
            s.blinks,s.flashes,lost,s.reasons,detailed);
    if (watch_ball && s.phase == PC_TAG_PHASE_REPLAY && topspin_motion_line())
        fprintf(stderr,"[REPLAY-BALL] sequence=%u applied=%u model=%u visible=%u matrices=%u sent=%u,%u,%u,%u,%u,%u"
                       " projected=%u shadow_sent=%u trail=%u trail_sent=%u cast=%u cast_sent=%u\n",
                s.id,s.ball_samples,s.ball_model,s.ball_visible,s.ball_matrices,s.ball_sent[0],s.ball_sent[1],
                s.ball_sent[2],s.ball_sent[3],s.ball_sent[4],s.ball_sent[5],s.ball_shadows,s.ball_shadow_sent,
                s.ball_trails,s.ball_trail_sent,s.ball_casts,s.ball_cast_sent);
    if (!detailed) return;
    /* A scene is quiet unless something in it was wrong. */
    if (s.phase != PC_TAG_PHASE_REPLAY && !s.reasons) return;
    for (unsigned v=0; v<VIEWS; ++v) {
        const Camera *c = &s.camera[v];
        if (!c->expected && !c->returned) continue;
        if (topspin_motion_line())
            fprintf(stderr,"[REPLAY-TRACE] camera seq=%u view=%u expected=%u returned=%u lost=%u"
                    " no_bodies=%u blinks=%u shots=%u rect=%u,%u,%u,%u inner=%u,%u,%u,%u"
                    " viewport=%u,%u,%u,%u\n",
                    s.id,v,c->expected,c->returned,c->missed,c->empty,c->blinks,c->shots,
                    c->rect[0],c->rect[1],c->rect[2],c->rect[3],
                    c->inner[0],c->inner[1],c->inner[2],c->inner[3],
                    c->viewport[0],c->viewport[1],c->viewport[2],c->viewport[3]);
        for (unsigned k=0; k<SLOTS; ++k) {
            const BodyCounts *b = &s.body[v][k];
            uint32_t seen = b->drawn+b->unknown;
            for (unsigned i=0; i<CAUSES; ++i) seen += b->gone[i];
            /* A body that was asked for and never drawn has its row too. */
            if (!seen || !topspin_motion_line()) continue;
            fprintf(stderr,"[REPLAY-TRACE] body seq=%u view=%u actor=%u enabled=%u drawn=%u extra=%u"
                    " unknown=%u absent=%u/%u/%u/%u/%u blink=%u/%u/%u/%u/%u longest=%u flash=%u"
                    " tiers=%02X tier_changes=%u tier_flap=%u own=%u-%u own_flap=%u carried=%u-%u"
                    " carried_flap=%u silent=%u bones_bad=%u bones_unread=%u bones_still=%u\n",
                    s.id,v,k+1,b->enabled,b->drawn,b->early,b->unknown,
                    b->gone[CAUSE_UNSEEN],b->gone[CAUSE_CULL],b->gone[CAUSE_RECORD],
                    b->gone[CAUSE_REFUSED],b->gone[CAUSE_EMPTY],
                    b->blink[CAUSE_UNSEEN],b->blink[CAUSE_CULL],b->blink[CAUSE_RECORD],
                    b->blink[CAUSE_REFUSED],b->blink[CAUSE_EMPTY],b->longest,b->flash,
                    b->tiers,b->tier,b->tier_flap,b->own_min,b->own_max,b->own_flap,
                    b->carried_min,b->carried_max,b->carried_flap,b->silent,b->broken,
                    b->unread_bones,b->still);
        }
    }
}

/* The sequence ends with its last image. An update that already ran has only
 * claimed itself, and an image still being drawn keeps what it has said. */
void topspin_motion_end(void)
{
    if (!s.id) return;
    const int seen = s.rendered || observing();
    if (seen) pc_frame_sequence_end(s.id,s.last);
    if (s.reason) dump();
    report();
    s.id = 0;
    hold.tail = TAIL;
    hold.fresh = seen;
    m.owner = 0;
    m.cut = 1;
    if (m.rendering || !(m.tag.valid & PC_TAG_HAS_SEQUENCE)) return;
    neutral();
    mark();
}

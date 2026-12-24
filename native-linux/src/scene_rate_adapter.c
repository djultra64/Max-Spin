/* Identity of each guest update and a bounded account of the bodies it draws.
 * Reads guest memory, never writes it. Everything belongs to the guest update
 * thread: a call from another thread finds an empty state. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"

#include <fenv.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;

enum {
    PLAYERS = 2, SLOTS = 4,             /* one or two bodies for each player */
    VIEWS = 6,                          /* the main one, then the director's cameras */
    BEFORE = 16, AFTER = 16, RING = BEFORE + 1 + AFTER,
    DUMPS = 8, LINES = 4000,            /* in one worker, one dump in a sequence */
    MODELS = 8,
    BLINK = 6                           /* updates: a longer absence is a choice */
};

/* Bit and index of a body: player * tracks + track. */
typedef struct {
    uint16_t rect[4], inner[4];         /* what the title asks for, on 640x480 */
    uint16_t viewport[4];               /* what the renderer holds when bodies start */
    uint16_t enabled, known;            /* known: its enable byte could be read */
    /* Each mask is one gate, in the order of the title. */
    uint16_t asked, visible, started, refused, drawn;
    uint16_t early;                     /* drawn by an extra pass, not by its own */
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
    int32_t absent;                     /* updates since it was last expected */
    uint8_t known;
    uint16_t rect[4], inner[4], viewport[4]; /* last ones */
} Camera;

/* Kept between sequences. */
static _Thread_local struct {
    int ready, rendering;
    uint32_t app, serial, drawn, sequences, phase;
    PcFrameTag tag;
    UpdateTrace now;
    uint16_t whole[4];                  /* the rectangle that ends the insets */
    /* traversal of the bodies */
    uint32_t owner, manager[SLOTS];
    unsigned tracks;                    /* of the traversal in progress */
    int view, gathered, subject, current;
    int route, token;                   /* of the body being drawn */
    int choosing;                       /* a call that chooses its tier */
    uint32_t model[MODELS];             /* managers drawing, each inside the last */
    unsigned models, meshes, emitted;
    uint32_t lines, suppressed, dumped;
} m;

/* One sequence. */
static _Thread_local struct {
    uint32_t id, phase, first, last, updates, rendered, shots;
    uint32_t excess, skipped, traversals, moved, other, altered;
    uint32_t records, samples, out_of_range, early_end, late_start, jumps;
    float jump_max;                     /* squared */
    Camera camera[VIEWS];
    Presence presence[VIEWS][SLOTS];
    BodyCounts body[VIEWS][SLOTS];
    uint32_t history, remaining, reason, reasons;
    int dumped;
} s;
static _Thread_local UpdateTrace ring[RING];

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

void topspin_motion_connect(void)
{
    topspin_draw_observer = topspin_motion_draw;
}

/* One budget for every line of a worker. What it drops is counted. */
int topspin_motion_line(void)
{
    if (m.lines < LINES) {
        ++m.lines;
        return 1;
    }
    ++m.suppressed;
    if (!(m.suppressed & (m.suppressed-1)))
        fprintf(stderr,"[REPLAY-TRACE] budget of %d lines spent, suppressed=%u\n",
                LINES,m.suppressed);
    return 0;
}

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

static void identify(uint32_t phase, uint32_t flags)
{
    pc_frame_tag_init(&m.tag);
    m.tag.phase = phase;
    m.tag.update = m.serial;
    m.tag.flags = flags;
    m.tag.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE;
    if (s.id) {
        m.tag.sequence = s.id;
        m.tag.valid |= PC_TAG_HAS_SEQUENCE;
    }
    m.now.flags = flags;
}

/* The current update has not been drawn yet: its image still has to come. */
static int pending(void) { return m.serial && m.serial != m.drawn; }

void topspin_motion_update(uint32_t app, uint32_t phase, uint32_t flags)
{
    if (m.ready && m.phase == PC_TAG_PHASE_PAUSED && phase != PC_TAG_PHASE_PAUSED)
        flags |= PC_TAG_DISCONTINUITY;
    m.ready = 1;
    m.app = app;
    m.phase = phase;
    m.owner = 0;
    m.view = m.subject = m.current = -1;
    ++m.serial;
    memset(&m.now,0,sizeof m.now);
    m.now.update = m.serial;
    if (s.id) {
        if (!s.updates++) flags |= PC_TAG_DISCONTINUITY;
    }
    identify(phase,flags);
    mark();
}

/* Playback did not continue from its last step. */
void topspin_motion_discontinuity(void)
{
    if (!m.ready || !s.id) return;
    memset(s.presence,0,sizeof s.presence);
    m.now.flags |= PC_TAG_DISCONTINUITY;
    m.tag.flags |= PC_TAG_DISCONTINUITY;
    mark();
}

/* A start inside an update takes that update, whose image is the first of the
 * sequence. One that arrives after its image waits for the next update. */
uint32_t topspin_motion_begin(uint32_t phase, uint32_t app)
{
    const int now = pending();
    memset(&s,0,sizeof s);
    s.id = ++m.sequences;
    s.phase = phase;
    s.first = now ? m.serial : m.serial+1;
    s.last = s.first-1;
    m.app = app;
    m.phase = phase;
    PcFrameTag first;
    pc_frame_tag_init(&first);
    first.phase = phase;
    first.sequence = s.id;
    first.update = s.first;
    first.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    pc_frame_sequence_begin(&first);
    if (now) {
        s.updates = 1;
        identify(phase,PC_TAG_WHOLE | PC_TAG_DISCONTINUITY);
        mark();
    }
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
    if (s.reason || s.dumped || m.dumped >= DUMPS) return;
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
    ++m.dumped;
    m.lines += n+1;
    fprintf(stderr,"[REPLAY-TRACE] first %s seq=%u reason=%s updates=%u"
            " (view=viewport:asked/visible/enabled/started/refused/drawn/extra/known"
            ":tiers:own:carried:silent, bodies are player*tracks+track, hexadecimal)\n",name(),s.id,reasons[s.reason],n);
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
                                 v,!(u->returned & bit) ? "-lost" : w->unread ? "-unknown" :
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

/* The bodies seen by a camera say nothing about those of its next shot. */
static void new_shot(unsigned view)
{
    Camera *c = &s.camera[view];
    ++c->shots;
    ++s.shots;
    memset(s.presence[view],0,sizeof s.presence[view]);
    m.now.flags |= PC_TAG_DISCONTINUITY;
    m.tag.flags |= PC_TAG_DISCONTINUITY;
}

/* Which cameras the title will draw, each followed by its place in the list.
 * One that vanishes and returns to the same shot keeps its history: that is a
 * fault to report and not a cut. */
static void observe_cameras(uint32_t app)
{
    const uint32_t d = s.phase == PC_TAG_PHASE_REPLAY ? director(app) : 0;
    uint32_t expected = 1, views = 1;
    if (!s.camera[0].known) {
        s.camera[0].known = 1;
        new_shot(0);
    }
    if (d && *address(d+0xac)) {
        const uint32_t list = word(d+0x30), count = word(d+0x2c);
        if (count <= 64 && span(list,count,0xa0)) for (uint32_t i=0; i<count; ++i) {
            const uint32_t entry = list+i*0xa0;
            if (!*address(entry) || !*address(entry+1)) continue;
            ++views;
            if (i+1 >= VIEWS) {
                ++s.excess;
                continue;
            }
            Camera *c = &s.camera[i+1];
            const uint32_t setup = word(entry+0x88), cut = word(entry+0x8c);
            const uint32_t counter = word(entry+0x98);
            const int same = c->known && c->setup == setup && c->cut == cut && counter >= c->counter;
            if (!same || c->absent > BLINK) new_shot(i+1);
            else if (c->absent) {
                ++c->blinks;
                anomaly(ANOMALY_CAMERA);
            }
            c->known = 1;
            c->setup = setup;
            c->cut = cut;
            c->counter = counter;
            c->absent = 0;
            expected |= 1u << (i+1);
        }
    }
    for (unsigned v=0; v<VIEWS; ++v) {
        Camera *c = &s.camera[v];
        if (expected & (1u << v)) ++c->expected;
        else if (c->known && c->absent < 1000000) ++c->absent;
    }
    m.now.expected = (uint8_t)expected;
    m.now.shot = (uint8_t)s.shots;
    m.tag.shot = s.shots;
    m.tag.view_count = views;
    m.tag.valid |= PC_TAG_HAS_SHOT | PC_TAG_HAS_VIEW_COUNT;
}

enum { PASS_NONE, PASS_SCENE, PASS_OVERLAY };
#define UNKNOWN_VIEW UINT32_MAX

/* view: 0 for the main one, else the place of the camera in the list plus 1. */
static void enter(uint32_t view, uint32_t pass)
{
    /* A wipe draws over the scene inside the same traversal. */
    const uint32_t wipe = word(m.app+0x6400);
    const int known = pass && view != UNKNOWN_VIEW;
    const int plain = known && pass == PASS_SCENE && ram(wipe,0x244) && word(wipe) == 0x244f18 &&
                      !*address(wipe+0x240);
    m.view = view < VIEWS ? (int)view : -1;
    m.current = m.subject = -1;
    m.tag.view = known ? view : 0;
    m.tag.pass = pass;
    m.tag.actor = 0;
    m.tag.valid &= ~(PC_TAG_HAS_VIEW | PC_TAG_HAS_PASS | PC_TAG_HAS_ACTOR);
    if (pass) m.tag.valid |= PC_TAG_HAS_PASS;
    if (known) m.tag.valid |= PC_TAG_HAS_VIEW;
    m.tag.flags = (m.tag.flags & ~PC_TAG_VERIFIED_SCENE) | (plain ? PC_TAG_VERIFIED_SCENE : 0);
    mark();
}

static void examine(void) __attribute__((noinline));

void topspin_motion_render(uint32_t app, int begin)
{
    if (!m.ready || app != m.app || !ram(app,0x647c) || word(app) != 0x2366fc) return;
    if (begin) {
        m.rendering = 1;
        if (s.id) observe_cameras(app);
        enter(0,PASS_SCENE);
        memcpy(m.now.view[0].rect,m.whole,sizeof m.whole);
        return;
    }
    if (!m.rendering) return;
    /* What follows belongs to no view until the next image. */
    enter(0,PASS_NONE);
    m.rendering = 0;
    m.view = -1;
    m.drawn = m.serial;
    if (!s.id || m.serial < s.first) return;
    s.last = m.serial;
    /* The comparisons below must not leave floating point flags behind. */
    fenv_t environment;
    const int saved = !fegetenv(&environment);
    examine();
    if (saved) fesetenv(&environment);
}

static uint32_t current_view(void)
{
    return m.tag.valid & PC_TAG_HAS_VIEW ? m.tag.view : UNKNOWN_VIEW;
}

void topspin_motion_overlay(void)
{
    if (m.rendering && m.tag.pass == PASS_SCENE) enter(current_view(),PASS_OVERLAY);
}

/* The traversal of a view has reached its end. */
void topspin_motion_leave(uint32_t pc)
{
    if (!m.rendering || (pc != 0xeb664 && pc != 0xf071e)) return;
    if (m.view >= 0 && (m.view == 0) == (pc == 0xeb664)) m.now.returned |= (uint8_t)(1u << m.view);
    /* Borders come next, and after the main view only the end of the image. */
    enter(current_view(),pc == 0xeb664 ? PASS_NONE : PASS_OVERLAY);
}

/* F0527 clears the place of a camera, F0716 sets the part it draws and F07A2
 * goes back to the whole image. */
void topspin_motion_view(uint32_t esp, uint32_t entry)
{
    uint32_t rect[4];
    if (!m.rendering || !ram(esp,0x14)) return;
    const uint32_t pc = word(esp);
    memcpy(rect,address(esp+4),sizeof rect);
    if (pc == 0xf0527) {
        const uint32_t d = director(m.app), list = d ? word(d+0x30) : 0;
        const uint32_t offset = entry-list;
        enter(list && entry >= list && !(offset%0xa0) ? offset/0xa0+1 : UNKNOWN_VIEW,PASS_SCENE);
    } else if (pc == 0xf07a2) enter(0,PASS_OVERLAY);
    else if (pc != 0xf0716) return;
    if (m.view < 0) return;
    ViewTrace *v = &m.now.view[m.view];
    uint16_t *out = pc == 0xf0716 ? v->inner : v->rect;
    for (unsigned i=0; i<4; ++i) out[i] = (uint16_t)rect[i];
    if (pc == 0xf07a2) memcpy(m.whole,out,sizeof m.whole);
}

/* ---- Bodies -------------------------------------------------------------- */

static ViewTrace *view(void) { return m.view >= 0 ? &m.now.view[m.view] : NULL; }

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
        /* Every view of an image must find a body in the same place. */
        if (!(m.now.roots & (1u << slot))) {
            memcpy(m.now.root[slot],address(manager+0x10),sizeof m.now.root[slot]);
            m.now.roots |= (uint16_t)(1u << slot);
        } else s.moved += memcmp(m.now.root[slot],address(manager+0x10),sizeof m.now.root[slot]) != 0;
    }
}

enum { ROUTE_NONE, ROUTE_MAIN, ROUTE_EXTRA };

void topspin_motion_actors(uint32_t owner, int begin)
{
    ViewTrace *v = view();
    if (!begin && m.owner && v) gather(v);
    m.owner = 0;
    m.subject = m.current = -1;
    m.route = ROUTE_NONE;
    m.models = m.meshes = 0;
    m.choosing = 0;
    if (!s.id || !m.rendering || !begin) return;
    const unsigned n = tracks();
    if (!v || !n || (m.now.tracks && m.now.tracks != n) || !ram(owner,OWNER) ||
        word(owner) != 0x236940) {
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

/* The drawing of one body, with everything it carries, until its token ends.
 * A call that starts inside another one belongs to the first. */
static int start_body(uint32_t manager, int route)
{
    ViewTrace *v = view();
    if (!v || !m.owner || m.current >= 0) return 0;
    gather(v);
    if (!m.owner) return 0;
    const int slot = slot_of(manager);
    if (slot < 0) return 0;
    m.current = slot;
    m.route = route;
    m.models = m.meshes = 0;
    if (route == ROUTE_MAIN) v->started |= (uint16_t)(1u << slot);
    m.tag.actor = (uint32_t)slot+1;
    m.tag.valid |= PC_TAG_HAS_ACTOR;
    mark();
    if (++m.token <= 0) m.token = 1;
    return m.token;
}

/* F1D8B is the routine that draws a body in every traversal. F1BD8 is a pass
 * before it that only some scenes have. */
int topspin_motion_body(uint32_t object, uint32_t esp)
{
    if (!m.owner || !ram(esp,4)) return 0;
    const uint32_t pc = word(esp);
    if ((pc != 0xf1d8b && pc != 0xf1bd8) || !ram(object,0x20)) return 0;
    return start_body(word(object+0x1c),pc == 0xf1d8b ? ROUTE_MAIN : ROUTE_EXTRA);
}

/* The second half of that pass, which goes straight to the manager. */
int topspin_motion_direct(uint32_t manager, uint32_t esp)
{
    if (!m.owner || !ram(esp,4) || word(esp) != 0xf1c3b) return 0;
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

void topspin_motion_draw(TopspinDrawEvent event, uint32_t a, uint32_t b)
{
    (void)b;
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
 * its indices and their count are the arguments above the return address. */
void topspin_motion_palette(uint32_t esp)
{
    ViewTrace *v = view();
    if (!m.owner || !v || m.route != ROUTE_MAIN || !own()) return;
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
        } else if (u->expected & bit) {
            ++c->missed;
            anomaly(ANOMALY_VIEW);
        }
        /* Each camera has its own history of each body. */
        if (w->traversals || w->unread) for (unsigned k=0; k<n; ++k) body(v,k,u);
        /* Something changed the enable bytes between the sample and the draw. */
        if (u->sampled && w->traversals && ((w->enabled^u->applied) & w->known & u->applied_known))
            ++s.altered;
    }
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
    if (!topspin_motion_line()) return;
    fprintf(stderr,"[REPLAY-TRACE] end %s seq=%u first=%u last=%u updates=%u rendered=%u shots=%u"
            " traversals=%u skipped=%u other_draws=%u excess=%u moved=%u records=%u samples=%u"
            " out_of_range=%u early_end=%u late_start=%u altered=%u jumps=%u jump_sq=%.3f"
            " anomalies=%04X\n",
            name(),s.id,s.first,s.last,s.updates,s.rendered,s.shots,s.traversals,s.skipped,s.other,
            s.excess,s.moved,s.records,s.samples,s.out_of_range,s.early_end,s.late_start,s.altered,
            s.jumps,s.jump_max > 0 ? s.jump_max : 0.0f,s.reasons);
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

/* The last image of the sequence is the last one drawn. An update that is
 * still waiting for its image already shows what comes next. */
void topspin_motion_end(void)
{
    if (!s.id) return;
    pc_frame_sequence_end(s.id,s.last);
    if (s.reason) dump();
    report();
    s.id = 0;
    m.owner = 0;
    if (!pending()) return;
    m.phase = PC_TAG_PHASE_LIVE;
    identify(PC_TAG_PHASE_LIVE,PC_TAG_DISCONTINUITY);
    mark();
}

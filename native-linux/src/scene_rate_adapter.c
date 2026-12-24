/* Identity of each guest update and a bounded account of the bodies it draws.
 * Reads guest memory, never writes it. Everything belongs to the guest update
 * thread: a call from another thread finds an empty state. Own work: djultra64. */
#include "scene_rate_hooks.h"
#include "pc_frame_queue.h"
#include "kernel/pc_frame_tag.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;

enum {
    PLAYERS = 2, SLOTS = 10, VIEWS = 4,
    BEFORE = 16, AFTER = 16, RING = BEFORE + 1 + AFTER,
    DUMPS = 4,                          /* complete rings in one worker */
    BLINK = 6                           /* updates: a longer absence is a choice */
};

/* Bit and index of a body: player * tracks + track. */
typedef struct {
    uint16_t rect[4];
    uint16_t enabled, reached, drawn, reused;
    uint8_t tier[SLOTS], parts[SLOTS];  /* tier + 1, 0 if none was chosen */
    uint8_t used, passes;
} ViewTrace;

typedef struct {
    uint32_t update, flags;
    float cursor;
    uint32_t index;
    uint16_t first, second, applied;    /* recorded endpoints and result */
    uint8_t sampled, step2, spacing, shot, views;
    float root[SLOTS][3];
    ViewTrace view[VIEWS];
} UpdateTrace;

typedef struct {
    int32_t run;                        /* updates drawn, negative while absent */
    uint8_t known, tier, former_tier, tier_age, cause;
} Presence;

enum { CAUSE_RECORD, CAUSE_CULL, CAUSE_LATE, CAUSES };

typedef struct {
    uint32_t drawn, gone[CAUSES], blink[CAUSES], flash, tier, tier_flap, reused;
    uint32_t longest;                   /* updates of the longest blink */
    uint8_t tiers;                      /* bit = tier drawn */
} BodyCounts;

static _Thread_local struct {
    int ready;
    uint32_t serial, sequences, app;
    PcFrameTag tag;
    /* sequence */
    uint32_t sequence, phase, first_update, updates, shots, rendered;
    uint32_t views_max, views_lost, traversals, unviewed, other;
    uint32_t records, samples, out_of_range, early_end, late_start, jumps;
    float jump_max;
    uint32_t signature[VIEWS*3+1], counter[VIEWS];
    Presence presence[2][SLOTS];
    BodyCounts body[2][SLOTS];
    uint32_t view_frames[VIEWS];
    /* update */
    UpdateTrace now;
    uint32_t view, owner, manager[SLOTS];
    int current, gathered;
    /* anomalies */
    uint32_t history, dumped, remaining, reason, reasons;
} m;
static _Thread_local UpdateTrace ring[RING];

static int ram(uint32_t p, uint32_t n)
{
    uint64_t end = (uint64_t)p + n;
    return p >= 0x10000 && !(p & 3) && end <= g_xbox_total_ram && end <= xbox_GetMappedSize();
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
    m.tag.update = ++m.serial;
    m.tag.flags = flags;
    m.tag.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_UPDATE;
    if (m.sequence) {
        m.tag.sequence = m.sequence;
        m.tag.valid |= PC_TAG_HAS_SEQUENCE;
        ++m.updates;
    }
}

void topspin_motion_update(uint32_t app, uint32_t phase, uint32_t flags)
{
    m.ready = 1;
    m.app = app;
    m.owner = 0;
    m.current = -1;
    identify(phase,flags);
    m.now = (UpdateTrace){.update=m.serial, .flags=flags};
    mark();
}

void topspin_motion_omitted(void)
{
    if (!m.ready) return;
    identify(m.tag.phase,PC_TAG_INTERMEDIATE);
    pc_frame_omitted(&m.tag,PC_FRAME_OMIT_DEADLINE);
}

uint32_t topspin_motion_begin(uint32_t phase, uint32_t app)
{
    if (!m.ready) return 0;
    const uint32_t serial = m.serial, sequences = m.sequences+1, dumped = m.dumped;
    const PcFrameTag tag = m.tag;
    const UpdateTrace now = m.now;
    memset(&m,0,sizeof m);
    m.ready = 1;
    m.app = app;
    m.tag = tag;
    m.now = now;
    m.serial = serial;
    m.dumped = dumped;
    m.sequence = m.sequences = sequences;
    m.phase = phase;
    m.first_update = serial+1;
    m.current = -1;
    PcFrameTag first;
    pc_frame_tag_init(&first);
    first.phase = phase;
    first.sequence = sequences;
    first.update = serial+1;
    first.valid |= PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    pc_frame_sequence_begin(&first);
    return sequences;
}

static const char *name(void)
{
    return m.phase == PC_TAG_PHASE_REPLAY ? "replay" : "scene";
}

/* ---- First anomaly: updates before and after it ----------------------- */

static const char *const reasons[] = {
    "none", "blink-record", "blink-cull", "blink-late", "flash", "tier-flap", "view-lost", "jump"
};
enum { ANOMALY_BLINK = 1, ANOMALY_FLASH = 4, ANOMALY_TIER, ANOMALY_VIEW, ANOMALY_JUMP };

static void anomaly(uint32_t reason)
{
    m.reasons |= 1u << reason;
    if (m.reason || m.dumped >= DUMPS) return;
    m.reason = reason;
    m.remaining = AFTER;
}

static void dump(void)
{
    const uint32_t n = m.history < RING ? m.history : RING;
    fprintf(stderr,"[REPLAY-TRACE] first %s seq=%u reason=%s updates=%u"
            " (bodies are player*tracks+track, masks hexadecimal)\n",
            name(),m.sequence,reasons[m.reason],n);
    for (uint32_t i=m.history-n; i<m.history; ++i) {
        const UpdateTrace *u = &ring[i%RING];
        char views[VIEWS*64];
        size_t used = 0;
        views[0] = 0;
        for (unsigned v=0; v<VIEWS; ++v) {
            const ViewTrace *w = &u->view[v];
            if (!w->used) continue;
            uint64_t tiers = 0;
            for (unsigned s=0; s<SLOTS; ++s) tiers = tiers<<4 | (w->tier[s] & 15u);
            int wrote = snprintf(views+used,sizeof views-used," v%u=%u,%u,%u,%u:%X/%X/%X/%X:%010llX",
                                 v,w->rect[0],w->rect[1],w->rect[2],w->rect[3],
                                 w->enabled,w->reached,w->drawn,w->reused,
                                 (unsigned long long)tiers);
            if (wrote < 0 || (size_t)wrote >= sizeof views-used) break;
            used += (size_t)wrote;
        }
        fprintf(stderr,"[REPLAY-TRACE] at seq=%u update=%u %s cursor=%.3f step=%.1f spacing=%u"
                " index=%u ends=%X/%X applied=%X shot=%u%s\n",m.sequence,u->update,
                u->flags & PC_TAG_INTERMEDIATE ? "half" : u->flags & PC_TAG_WHOLE ? "whole" : "original",
                u->cursor,u->step2*0.5,u->spacing,u->index,u->first,u->second,u->applied,u->shot,views);
    }
    ++m.dumped;
    m.reason = m.remaining = 0;
}

/* ---- Recorded samples -------------------------------------------------- */

static unsigned tracks(void)
{
    uint32_t n = ram(0x41346c,4) ? word(0x41346c) : 0;
    return n <= SLOTS/PLAYERS ? n : 0;
}

/* Enable bytes shared by every view: descriptor+48, player 10h, track 34h. */
static uint16_t enabled_mask(uint32_t descriptor)
{
    const unsigned n = tracks();
    uint16_t mask = 0;
    if (!n || !ram(descriptor,0x4c)) return 0;
    const uint32_t table = word(descriptor+0x48);
    if (!ram(table,PLAYERS*0x10)) return 0;
    for (unsigned p=0; p<PLAYERS; ++p) {
        const uint32_t list = word(table+p*0x10+4);
        if (!ram(list,n*0x34)) continue;
        for (unsigned t=0; t<n; ++t)
            if (*address(list+t*0x34)) mask |= (uint16_t)(1u << (p*n+t));
    }
    return mask;
}

static int record_mask(uint32_t r, uint32_t index, uint16_t *mask)
{
    const uint32_t count = word(r+0xec), base = word(r+0xe8);
    uint32_t slot = word(r+0xf0)-word(r+0xf4)+index;
    if ((int32_t)slot < 0) slot += count;
    if (!count || count > 0x10000 || slot >= count || !ram(base,count*0x54)) return 0;
    memcpy(mask,address(base+slot*0x54+0x12),sizeof *mask);
    return 1;
}

void topspin_motion_sample(uint32_t r, uint32_t first, uint32_t second)
{
    if (!m.sequence || !ram(r,0xb10) || word(r) != 0x237c1c) return;
    UpdateTrace *u = &m.now;
    uint16_t a = 0, b = 0;
    if (first == second) ++m.records;
    else ++m.samples;
    if (!record_mask(r,first,&a) || !record_mask(r,second,&b)) {
        ++m.out_of_range;
        return;
    }
    u->cursor = scalar(r+0xa94);
    u->index = second;
    u->spacing = (uint8_t)(word(r+0xa88)+1);
    const float step = scalar(r+0xa98);
    u->step2 = step == 1.0f ? 2 : step == 0.5f ? 1 : 0;
    u->first = a & 0x7ff;
    u->second = b & 0x7ff;
    u->applied = enabled_mask(word(r+0x10));
    u->sampled = 1;
    /* Interpolation needs both ends, so a body leaves early or enters late. */
    if (first != second) {
        if (a & ~b & 0x3ff) ++m.early_end;
        if (b & ~a & 0x3ff) ++m.late_start;
    }
}

/* ---- Views and shots ---------------------------------------------------- */

static uint32_t director(uint32_t app)
{
    const uint32_t d = word(app+0x499c);
    return ram(d,0xb0) && word(d) == 0x236774 && word(d+4) == app ? d : 0;
}

/* A shot changes with the set of cameras, or when a camera starts again. */
static void observe_shot(uint32_t app)
{
    uint32_t signature[VIEWS*3+1] = {0}, active = 0;
    const uint32_t d = m.phase == PC_TAG_PHASE_REPLAY ? director(app) : 0;
    int cut = 0;
    if (d && *address(d+0xac)) {
        const uint32_t list = word(d+0x30);
        uint32_t count = word(d+0x2c);
        if (count > VIEWS) count = VIEWS;
        if (count && ram(list,count*0xa0)) for (uint32_t i=0; i<count; ++i) {
            const uint32_t entry = list+i*0xa0, frames = word(entry+0x98);
            if (!*address(entry) || !*address(entry+1)) continue;
            ++active;
            signature[i*3] = 1;
            signature[i*3+1] = word(entry+0x88);
            signature[i*3+2] = word(entry+0x8c);
            if (frames < m.counter[i]) cut = 1;
            m.counter[i] = frames;
        }
    }
    signature[VIEWS*3] = active;
    if (!m.shots || cut || memcmp(signature,m.signature,sizeof signature)) {
        memcpy(m.signature,signature,sizeof signature);
        ++m.shots;
        memset(m.presence,0,sizeof m.presence);
        m.tag.flags |= PC_TAG_DISCONTINUITY;
        m.now.flags |= PC_TAG_DISCONTINUITY;
    }
    m.now.shot = (uint8_t)m.shots;
    m.now.views = (uint8_t)(active+1);
    m.tag.shot = m.shots;
    m.tag.view_count = active+1;
    m.tag.valid |= PC_TAG_HAS_SHOT | PC_TAG_HAS_VIEW_COUNT;
}

enum { PASS_SCENE = 1, PASS_OVERLAY };

static void enter(uint32_t view, uint32_t pass)
{
    /* A wipe draws over the scene inside the same traversal. */
    const uint32_t wipe = word(m.app+0x6400);
    const int plain = pass == PASS_SCENE && ram(wipe,0x244) && word(wipe) == 0x244f18 &&
                      !*address(wipe+0x240);
    m.view = view < VIEWS ? view : VIEWS-1;
    m.tag.view = view;
    m.tag.pass = pass;
    m.tag.actor = 0;
    m.tag.valid = (m.tag.valid | PC_TAG_HAS_VIEW | PC_TAG_HAS_PASS) & ~PC_TAG_HAS_ACTOR;
    m.tag.flags = (m.tag.flags & ~PC_TAG_VERIFIED_SCENE) | (plain ? PC_TAG_VERIFIED_SCENE : 0);
    mark();
}

static void examine(void);

void topspin_motion_render(uint32_t app, int begin)
{
    if (!m.ready || app != m.app || !ram(app,0x647c) || word(app) != 0x2366fc) return;
    if (begin) {
        if (m.sequence) observe_shot(app);
        m.now.view[0].used = 1;
        m.now.view[0].rect[2] = 640;
        m.now.view[0].rect[3] = 480;
        enter(0,PASS_SCENE);
        return;
    }
    if (m.sequence) examine();
}

void topspin_motion_overlay(void)
{
    if (m.ready && m.tag.pass == PASS_SCENE) enter(m.tag.view,PASS_OVERLAY);
}

void topspin_motion_view(uint32_t pc, const uint32_t rect[4])
{
    if (!m.ready || !m.tag.pass) return;
    if (pc == 0xf0527) {
        const uint32_t view = m.tag.view+1;
        enter(view,PASS_SCENE);
        ViewTrace *v = &m.now.view[m.view];
        v->used = 1;
        for (unsigned i=0; i<4; ++i) v->rect[i] = (uint16_t)rect[i];
    } else if (pc == 0xf07a2) enter(0,PASS_OVERLAY);
}

/* ---- Bodies -------------------------------------------------------------- */

/* The traversal updates its transforms first. Read them at its first request. */
static void gather(void)
{
    const unsigned n = tracks();
    if (m.gathered) return;
    m.gathered = 1;
    m.now.view[m.view].enabled = enabled_mask(word(m.owner+0x10));
    for (unsigned p=0; p<PLAYERS; ++p) for (unsigned t=0; t<n; ++t) {
        const uint32_t manager = word(m.owner+0x50+p*0xb0+t*0x58);
        if (!ram(manager,0x11c)) continue;
        m.manager[p*n+t] = manager;
        for (unsigned i=0; i<3; ++i) m.now.root[p*n+t][i] = scalar(manager+0x10+4*i);
    }
}

void topspin_motion_actors(uint32_t owner, int begin)
{
    if (!begin && m.owner) gather();
    m.owner = 0;
    m.current = -1;
    if (!m.sequence || !m.tag.pass) return;
    if (!begin) {
        /* Later draws of this view belong to nobody in particular. */
        m.tag.actor = 0;
        m.tag.valid &= ~PC_TAG_HAS_ACTOR;
        mark();
        return;
    }
    if (!tracks() || !ram(owner,0x1bc) || word(owner) != 0x236940) return;
    ViewTrace *v = &m.now.view[m.view];
    ++m.traversals;
    if (!v->used) ++m.unviewed;
    ++v->passes;
    memset(m.manager,0,sizeof m.manager);
    m.gathered = 0;
    m.owner = owner;
}

/* 790DB asks for a visibility tier, 79AFB and 79C5D for the one to draw. */
void topspin_motion_tier(uint32_t pc, uint32_t position, uint32_t tier)
{
    if (!m.owner || (pc != 0x790db && pc != 0x79afb && pc != 0x79c5d)) return;
    gather();
    int slot = -1;
    for (unsigned s=0; s<SLOTS; ++s)
        if (m.manager[s] && m.manager[s]+0x10 == position) slot = (int)s;
    if (pc == 0x790db) {
        if (slot < 0 || m.tag.actor == (uint32_t)slot+1) return;
        m.tag.actor = (uint32_t)slot+1;
        m.tag.valid |= PC_TAG_HAS_ACTOR;
        mark();
        return;
    }
    m.current = slot;
    if (slot < 0) {
        ++m.other;
        return;
    }
    ViewTrace *v = &m.now.view[m.view];
    v->reached |= (uint16_t)(1u << slot);
    v->tier[slot] = (uint8_t)(tier < 14 ? tier+1 : 15);
    if (ram(0x30dbc8,4) && word(m.manager[slot]+0x118) == word(0x30dbc8))
        v->reused |= (uint16_t)(1u << slot);
}

void topspin_motion_part(uint32_t pc)
{
    if (!m.owner || m.current < 0 ||
        (pc != 0x79b81 && pc != 0x79c0e && pc != 0x79c2f && pc != 0x85e97)) return;
    ViewTrace *v = &m.now.view[m.view];
    v->drawn |= (uint16_t)(1u << m.current);
    if (v->parts[m.current] < UINT8_MAX) ++v->parts[m.current];
}

/* The main view and the insets are judged apart: their tiers differ by design. */
static void body(unsigned kind, unsigned s, const ViewTrace *v)
{
    Presence *p = &m.presence[kind][s];
    BodyCounts *c = &m.body[kind][s];
    const unsigned bit = 1u << s;
    if (v->drawn & bit) {
        const uint8_t tier = v->tier[s];
        ++c->drawn;
        if (tier && tier <= 8) c->tiers |= (uint8_t)(1u << (tier-1));
        if (v->reused & bit) ++c->reused;
        if (p->run < 0 && p->known && -p->run <= BLINK) {
            ++c->blink[p->cause];
            if ((uint32_t)-p->run > c->longest) c->longest = (uint32_t)-p->run;
            anomaly(ANOMALY_BLINK+p->cause);
        }
        if (p->tier && tier != p->tier) {
            ++c->tier;
            if (tier == p->former_tier && p->tier_age <= BLINK) {
                ++c->tier_flap;
                anomaly(ANOMALY_TIER);
            }
            p->former_tier = p->tier;
            p->tier_age = 0;
        }
        if (p->tier_age < UINT8_MAX) ++p->tier_age;
        p->tier = tier;
        p->run = p->run > 0 ? p->run+1 : 1;
        p->known = 1;
        return;
    }
    const uint8_t cause = !(v->enabled & bit) ? CAUSE_RECORD :
                          !(v->reached & bit) ? CAUSE_CULL : CAUSE_LATE;
    if (p->known) ++c->gone[cause];
    if (p->run > 0) {
        /* Absent, drawn for a moment, absent again. */
        if (p->run <= BLINK && p->known == 2) {
            ++c->flash;
            anomaly(ANOMALY_FLASH);
        }
        p->run = 0;
    }
    if (p->run > -1000000) --p->run;
    if (p->known) p->known = 2;
    p->cause = cause;
}

static float distance(const float *a, const float *b)
{
    float sum = 0;
    for (unsigned i=0; i<3; ++i) sum += (a[i]-b[i])*(a[i]-b[i]);
    return sum;
}

static void examine(void)
{
    const uint32_t h = m.history;
    UpdateTrace *u = &m.now;
    ++m.rendered;
    if (m.view_frames[0] < UINT32_MAX) for (unsigned v=0; v<VIEWS; ++v) m.view_frames[v] += u->view[v].used;
    if (u->views > m.views_max) m.views_max = u->views;
    const unsigned n = tracks()*PLAYERS;
    for (unsigned s=0; s<n; ++s) {
        if (u->view[0].passes) body(0,s,&u->view[0]);
        /* All insets of a shot together: one body can be in any of them. */
        ViewTrace inset = {0};
        for (unsigned v=1; v<VIEWS; ++v) {
            const ViewTrace *w = &u->view[v];
            if (!w->passes) continue;
            inset.passes = 1;
            inset.enabled |= w->enabled;
            inset.reached |= w->reached;
            inset.drawn |= w->drawn;
            inset.reused |= w->reused;
            if (!inset.tier[s]) inset.tier[s] = w->tier[s];
        }
        if (inset.passes) body(1,s,&inset);
    }
    const UpdateTrace *last = h ? &ring[(h-1)%RING] : NULL;
    const UpdateTrace *before = h > 1 ? &ring[(h-2)%RING] : NULL;
    if (last && before && u->shot == before->shot) {
        for (unsigned v=1; v<VIEWS; ++v)
            if (before->view[v].used && !last->view[v].used && u->view[v].used) {
                ++m.views_lost;
                anomaly(ANOMALY_VIEW);
            }
        /* One update far away from both neighbours, which are close together. */
        for (unsigned s=0; s<n; ++s) {
            if (!(u->view[0].enabled & last->view[0].enabled & before->view[0].enabled & (1u<<s)))
                continue;
            const float out = distance(last->root[s],before->root[s]);
            const float back = distance(last->root[s],u->root[s]);
            const float across = distance(before->root[s],u->root[s]);
            if (out > 0.01f && back > 0.01f && across*16 < out && across*16 < back) {
                ++m.jumps;
                if (out > m.jump_max) m.jump_max = out;
                anomaly(ANOMALY_JUMP);
            }
        }
    }
    ring[h%RING] = *u;
    ++m.history;
    if (m.reason) {
        if (m.remaining) --m.remaining;
        else dump();
    }
}

static void report(void)
{
    static const char *const kinds[2] = {"main", "inset"};
    fprintf(stderr,"[REPLAY-TRACE] end %s seq=%u updates=%u rendered=%u shots=%u views=%u"
            " view_updates=%u/%u/%u/%u traversals=%u unviewed=%u attachments=%u views_lost=%u"
            " records=%u samples=%u out_of_range=%u early_end=%u late_start=%u"
            " jumps=%u jump_max=%.3f anomalies=%02X\n",
            name(),m.sequence,m.updates,m.rendered,m.shots,m.views_max,
            m.view_frames[0],m.view_frames[1],m.view_frames[2],m.view_frames[3],
            m.traversals,m.unviewed,m.other,m.views_lost,m.records,m.samples,m.out_of_range,
            m.early_end,m.late_start,m.jumps,m.jump_max > 0 ? m.jump_max : 0.0f,m.reasons);
    for (unsigned kind=0; kind<2; ++kind) for (unsigned s=0; s<SLOTS; ++s) {
        const BodyCounts *c = &m.body[kind][s];
        if (!c->drawn) continue;
        fprintf(stderr,"[REPLAY-TRACE] body seq=%u view=%s actor=%u drawn=%u"
                " absent=%u/%u/%u blink=%u/%u/%u longest=%u flash=%u"
                " tiers=%02X tier_changes=%u tier_flap=%u reused=%u\n",
                m.sequence,kinds[kind],s+1,c->drawn,
                c->gone[CAUSE_RECORD],c->gone[CAUSE_CULL],c->gone[CAUSE_LATE],
                c->blink[CAUSE_RECORD],c->blink[CAUSE_CULL],c->blink[CAUSE_LATE],c->longest,
                c->flash,c->tiers,c->tier,c->tier_flap,c->reused);
    }
}

void topspin_motion_end(void)
{
    if (!m.sequence) return;
    pc_frame_sequence_end(m.sequence,m.serial);
    if (m.reason) dump();
    report();
    m.sequence = 0;
    m.owner = 0;
}

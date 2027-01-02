/* A picture halfway between two steps of the camera pan before a match, of the
 * walk-on after it, of the scenes between points and of replays. Included once
 * by nv2a_pb_exec.c. Own work: djultra64.
 *
 * The title draws them all at 30 pictures a second, each shown for two
 * refreshes, and the executor has a new one ready long before its turn. In
 * that wait the new picture is drawn a second time with every position halfway
 * back to the previous one, and shown at the refresh in between. The title's
 * own pictures keep their content and their time. When the two steps do not
 * fit together nothing is shown in between, as without this.
 *
 * Each step is judged by itself. A cut costs the step across it, and the one
 * after it begins the new shot. The title says where it cuts. The camera
 * search must agree: one movement has to explain most of what stands still.
 *
 * Nor is there a picture without enough time. The host says when the new
 * picture's slot comes. The one in between is only begun if, going by the
 * longest times of recent ones, it will be ready for the refresh before that
 * slot. That is asked before the search for what moves, after it, and by the
 * renderer once the new picture is finished and before the GPU gets any of the
 * second. Its present waits for nothing. A failure costs its own step. If
 * nothing comes of the next ones either the pauses after them grow, and each
 * picture shown makes them shorter again. Delays at the host stop a scene.
 * For a display-only miss, originals already queued when the miss is reported
 * get a single pause to drain. A second independent miss stops the scene.
 *
 * A replay takes too long to draw for that: several views, and the picture is
 * often finished after the refresh in between. Nobody plays then, so there the
 * picture in between takes the turn of the title's, which follows one refresh
 * later (mid.later). All pictures of a replay do, with one in between or not,
 * so the replay as a whole is one refresh behind, and never a part of a shot.
 * They are handed over at even distances and not at the ticks of the clock.
 * Whatever follows it has its own time. See nv2a_between_hold.h.
 *
 * The pictures of scenes and replays go to the GPU in parts, so that it has done
 * most of the work when the last draw is recorded. Of a scene with many draws
 * that can be what makes room. What the pictures of each kind took is kept while
 * the other kind is shown.
 *
 * Only what is known to be of such a passage is touched. Live play is neither
 * recorded nor sent in parts, from its first command on. A small view that
 * the title does not name, or that has just cut, stays as in the new step.
 *
 * TOPSPIN_INTERP=1 turns it on, TOPSPIN_INTERP=pan only for the pan. Off by
 * default. TOPSPIN_INTERP_REPLAY=0 leaves the replays out. The title's code,
 * memory and clocks are not involved.
 *
 * What moves: the matrix of each draw paired with the same draw of the step
 * before is averaged with it, and so are the bones of skinned ones. A draw
 * without a pair keeps its new place and follows the camera. Text, lighting,
 * textures and rewritten vertices are the new step's.
 *
 * TOPSPIN_INTERP_LOG=1 reports the work actually attempted for each step.
 * Two are for tests on another machine than the one in question. With
 * TOPSPIN_INTERP_ROOM_US each scene's picture counts as complete only when so
 * much time is left for the one in between: A-B for four values from A to B, or
 * A for up to 3 ms more. TOPSPIN_INTERP_PHASE_US=N lets replays take the display
 * for one that refreshes N us after each beat of the clock, and N:M hands their
 * pictures over up to M us late as well. */
#include "../d3d/pc_vulkan.h"
#include "pc_between_options.h"
#include "nv2a_interp_geometry.h"
#include "nv2a_ball_trail.h"
#include "nv2a_ball_shadow.h"
#include "nv2a_between_late.h"
#include "nv2a_between_hold.h"
#include <float.h>

enum { BT_DRAWS = 2560, BT_VIEWS = 32, BT_WINDOW = 32, BT_NONE = 0xffff, BT_WORLDS = 12,
       BT_PAUSE = 16,                   /* most steps left out after failed attempts */
       BT_CALM = 6,                     /* steps left out after the title or the clock was late by itself */
       BT_OPENING_CALM = 2,             /* punctual originals after loading, before the first attempt */
       BT_FORGIVEN = 3,                 /* a replay, where nobody plays, ends at this delay and not at the first */
       BT_TIMES = 8,
       BT_POSE_ROWS = 97 + 8,           /* bones, viewport, projection and world in a previous step */
       BT_NEAR = 30, BT_FAR = 150,      /* cm that a draw can move in a step, see between_settle */
       BT_BALL_CM = 300, BT_BALL_PARTS = 16,
       BT_LATE = 4000000,               /* ns from its slot until the title's present must be done */
       BT_SILENT = 30,                  /* other images that end a passage */
       BT_REFRESH = 16666667,           /* ns */
       BT_GRACE = 3000000,              /* ns after the refresh: later is not halfway any more */
       BT_TURN = 2000000,               /* ns after its turn in a replay until which one is still shown */
       BT_PRESENT = 1000000,            /* initial allowance for a hand-over with no measurements */
       BT_RETRY = 200000,               /* ns between two looks when the clock is ahead of the queue at a tick, */
       BT_RETRIES = 5,                  /* and how many */
       BT_MARGIN = 2000000 };           /* ns kept free before the slot */
typedef struct {
    uint64_t key;
    float point[4];                     /* the first vertex, for a skinned one where its bone puts it */
    uint16_t bank, program, pair;       /* pair belongs to the current draw only */
    uint8_t kind, base, dots, actor;    /* actor: of a player, 0 for any other draw */
    uint8_t view;                       /* that the title named, or the last one */
    uint8_t shadow;                     /* the surface is depth alone */
    uint16_t subject;                   /* same player and view in this pair of steps, or 0 */
    uint8_t ball;                       /* group plus one, 0 for an unrelated draw */
    uint8_t projected;                  /* Training color projection plus one, 0 for other draws */
    uint16_t next_rigid;                /* carried draws in this subject, index plus one */
} BetweenDraw;
typedef struct {
    PcReplayBall pose;                 /* copied from this update and view, by columns */
    uint16_t first, count;
    int bad;
} BetweenBall;
typedef struct {
    uint16_t body, light;               /* skinned draw indices plus one, 0 if absent */
    uint16_t projected[PC_TRAINING_PROJECTIONS], rigid;
    uint8_t actor, carried_shadow, turning;
    double relight[4][4];               /* old light space to the new one */
    double object[4][4];                /* halfway rigid world, shared by all confirmed projections */
} BetweenSubject;
typedef struct {
    BetweenDraw draw[BT_DRAWS];
    float bank[BT_DRAWS][NV2A_VSH_CONSTANTS][4];   /* at most one revision per draw */
    uint32_t n, banks, revision, phase, sequence, update, shot;
    int full;
    int pose_only;                      /* a bank omits the tail needed only by the renderer */
    int metadata_only;                  /* no more attempts in this confirmed passage */
    int training_overlay;               /* Training reached the boundary before the wipe and HUD */
    unsigned training_players;          /* identified visible players in a lesson result */
    int cut;                            /* the title marks a cut, a seek or a resume here */
    int placed;                         /* the title named the camera shot */
    uint32_t view_count;                /* views that the title composes, 0 if it does not say */
    uint32_t cut_views;                 /* small ones that begin a shot here */
    uint32_t ball_views;
    BetweenBall ball[BT_VIEWS][PC_BALL_GROUPS];    /* only initialized for a set bit */
} BetweenStep;
/* The last few times of one thing. */
typedef struct { uint64_t ns[BT_TIMES]; uint32_t n; } BetweenTimes;
/* Beside the GPU's work, of the title's picture, and of the second one on the
 * GPU. guess: how often that was only assumed and too long, see between_unknown. */
typedef struct { BetweenTimes cpu, title, second; unsigned guess; } BetweenCosts;
/* The replay's last retained picture gave way to a live original. Follow
 * only this hand-over, through at most the same 30 pictures as the passage. */
typedef struct {
    uint64_t id, display, confirm, worst;
    PcFlipSlot slot;
    uint32_t sequence, update, flip, count;
} BetweenReturn;
/* Only a different output can retire a refusal caused exclusively by
 * measured misses on the old one, and only once during this passage. */
typedef struct {
    uintptr_t refused;
    uint64_t id, flip;
    uint32_t update;
    unsigned n;
    int active, blocked;
} BetweenRecovery;
static struct {
    BetweenStep *step[2];               /* previous, current */
    BetweenSubject subject[BT_DRAWS + 1]; /* only the entries used in a step are initialized */
    double half[BT_VIEWS][4][4];        /* for each view, clip position of the new step to the picture's */
    double ball_clip[BT_VIEWS][PC_BALL_GROUPS][4][4];
    double ball_centre[BT_VIEWS][PC_BALL_GROUPS][3]; /* same centre for projection and lighting */
    uint32_t views, still;              /* views of the new step; those of them without a movement */
    float out[NV2A_VSH_CONSTANTS][4];
    uint16_t last_bank, last_pair_bank, last_subject;
    uint8_t last_how, last_base, last_dots, last_view, last_projection;
    uint8_t last_pair_base, last_pair_dots;
    BetweenCosts costs[2];              /* of a replay in the second */
    BetweenTimes present, estimate;     /* actual hand-overs on this display, and the retry estimate */
    uint32_t empty;
    int idle;                           /* no optional work or replay transition on this present */
    int past_pan;                       /* a match sequence has been presented */
    int recording;                      /* commands needed for this turn, distinct from pose history */
    BetweenPlan plan;
    BetweenRecovery recovery;
    /* For the line of the current passage. */
    uint32_t phase, sequence, steps, attempted, shown, limited, other, overran, redone, again, lone, cast;
    uint32_t own, camera, failed, timed, most_us, present_us, delayed, stiff, after_us, clock, backlog, estimates;
    uint32_t displaced;                 /* originals replaced by their own intermediate */
    uint32_t metadata_steps, ball_pairs, ball_kept, ball_draws, ball_shadows, ball_shadow_kept;
    uint32_t ball_trails, ball_trail_kept;
    int placed, adrift;                 /* the last step named the shot; the camera is not known since then */
    BetweenHold hold;                   /* of a replay's pictures */
    int priming;                        /* no intermediate has filled a turn yet */
    BetweenReturn home;
    uint64_t later;                     /* when the title's picture of a replay is due, or 0 */
    int leaving;                        /* successor known, its interval not known yet */
    int paired;                         /* this step's picture in between had the turn of the title's */
    uint32_t made, held_back, left_out; /* surfaces made ahead; title's pictures kept, and never shown */
    /* Those whose time at the display is still to come. `doubted`: the window
     * got it late. `drawn`: something of this file was at work before it. */
    struct { uint64_t id, slot, by, left; uint32_t phase, sequence, update; unsigned age; int doubted, drawn; } watch[8];
    unsigned watched;                   /* how many so far */
    unsigned draining;                  /* through the last image queued before a display miss was known */
    uint64_t display;                   /* timing generation of this history */
    uintptr_t output, resumed_on;       /* history owner and the only output granted a retry */
    BetweenUsual usual;
    uint64_t submitted;                 /* the picture of a scene or replay went to the GPU, before the search */
    uint64_t slot;                      /* original slot of the title's picture, or 0 */
    uint64_t promised;                  /* its original latest turn, even after a blocked present */
    uint64_t retry_until;               /* one budget for all lookups of this picture */
    PcFlipSlot flip;                    /* the same as the clock told it last, and which request it is */
    uint64_t over;                      /* the attempt was over */
    int held_up;                        /* the title's picture had to wait for that */
    unsigned waits;                     /* pc_vk_between_delayed before it */
    int drawn;                          /* and the second one went to the GPU, after the title's had finished */
    int surfaces;                       /* it only lacked some */
    int list_checked;                   /* the list passed the renderer's full check */
    /* The title's picture that was let go last. */
    struct { BetweenTurn at; uint64_t id, tick, expected, left, display; uint32_t phase, sequence, update; int tried, even; } turn;
    uint64_t queued;                    /* when the window got the last one */
    /* Of the shot of a replay: how long after its tick each one was shown, and
     * how long after its due time those that were kept. */
    struct { uint32_t n, kept, left_out; uint64_t least, most, off; } shot;
    uint64_t cpu_sum, title_sum, second_sum;
    /* Wall times can overlap the original. These are observations, not
     * extra terms to add to the scheduler's estimate. */
    struct {
        uint64_t search_ns, record_ns, short_ns;
        uint32_t searched, recorded, short_count, timeouts;
    } work;
    const char *why, *limit_why;
    const char *camera_status, *list_status;      /* only work done for this step */
    struct { unsigned pairs, fit, measured; double move; float *samples; } camera_of;
} mid;
static int between_use;                 /* the setting: 0 off, 1 pan, 2 all */
static int between_on;                  /* the current picture's draws are recorded */
static int between_closed;              /* it is not one of those concerned */
static int between_two;                 /* the last one was shown for two refreshes */
static int between_log;
static int between_replays;             /* they are included */
static int between_training;            /* explicit loading, wait and result pictures only */
static struct {                         /* ns, see above */
    uint64_t room, room_more;           /* 0: none */
    int phased;
    uint64_t phase, late;
    unsigned handed;
} between_test;
static unsigned between_loose;          /* for the log: draws of it that name no passage */

/* "A" or "A<mark>B" in us: how many there are, 0 also for more than 30 ms. */
static int between_numbers(const char *value, char mark, uint64_t ns[2])
{
    char *end = NULL;
    int n = 0;
    while (value && *value >= '0' && *value <= '9') {
        const unsigned long long us = strtoull(value, &end, 10);
        if (us > 30000) return 0;
        ns[n++] = us * 1000u;
        if (!*end) return n;
        value = n < 2 && *end == mark ? end + 1 : NULL;
    }
    return 0;
}

static void between_tests(const char *room, const char *phase)
{
    uint64_t ns[2] = {0};
    memset(&between_test, 0, sizeof between_test);
    const int rooms = between_numbers(room, '-', ns);
    if (rooms && ns[0]) {
        between_test.room = ns[0];
        between_test.room_more = rooms == 1 ? 3000000u : ns[1] > ns[0] ? ns[1] - ns[0] : 0;
    }
    const int phases = between_numbers(phase, ':', ns);
    if (phases) {
        between_test.phased = 1;
        between_test.phase = ns[0] % HOLD_REFRESH;
        between_test.late = phases == 2 ? ns[1] : 0;
    }
    if (rooms || phases)
        fprintf(stderr, "[BETWEEN] test: room_us=%llu..%llu refresh_us=%lld late_us=%llu\n",
                (unsigned long long)between_test.room / 1000,
                (unsigned long long)(between_test.room + between_test.room_more) / 1000,
                between_test.phased ? (long long)between_test.phase / 1000 : -1,
                (unsigned long long)between_test.late / 1000);
}

static int between_mode(void)
{
    static int mode = -1;
    if (mode < 0) {
        const PcBetweenOptions requested = pc_between_requested();
        const uint32_t route = pc_frame_callbacks()->pan_source;
        between_training = route == PC_FRAME_PAN_TRAINING;
        mode = (between_training || route == PC_FRAME_PAN_MATCH) && pgraph_d3d11_between_available() ?
               requested.mode : 0;
        if (mode) {
            const char *log = getenv("TOPSPIN_INTERP_LOG");
            between_log = log && !strcmp(log, "1");
            pc_vk_between_log(between_log);
            between_replays = !between_training && requested.replays;
            between_tests(getenv("TOPSPIN_INTERP_ROOM_US"), getenv("TOPSPIN_INTERP_PHASE_US"));
            for (unsigned i = 0; i < 2; ++i) {
                mid.step[i] = calloc(1, sizeof *mid.step[i]);
                if (mid.step[i]) continue;
                free(mid.step[0]);
                mid.step[0] = NULL;
                mode = 0;
                break;
            }
            fprintf(stderr, "[BETWEEN] %s\n", !mode ? "no memory" : between_training ? "marked Training pictures" :
                    mode == 1 ? "camera pan before a match" :
                    between_replays ? "camera pan before a match, walk-on, scenes between points and replays" :
                    "camera pan before a match, walk-on and scenes between points");
        }
    }
    between_use = mode;
    return mode;
}

/* The passages concerned: pictures of the intro shown for two refreshes, and
 * the scenes and replays that the match tags. The first scene is the walk-on. */
static int between_wanted(const PcFrameTag *t)
{
    if (between_training) return pc_frame_training_draw(t) &&
        (t->phase != PC_TAG_PHASE_REACTION || between_mode() == 2);
    return (t->phase == PC_TAG_PHASE_INTRO && !mid.past_pan) ||
           (between_mode() == 2 && t->phase == PC_TAG_PHASE_REACTION) ||
           ((between_log || between_replays) && t->phase == PC_TAG_PHASE_REPLAY);
}

/* The title's pictures of these go to the GPU before the search, not after it. */
static int between_early(uint32_t phase)
{
    return between_mode() == 2 && (phase == PC_TAG_PHASE_REACTION || (between_replays && phase == PC_TAG_PHASE_REPLAY));
}

static void between_successor(const PcFrameTag *tag);
static unsigned between_interval(const PcFrameTag *t) { return t->valid & PC_TAG_HAS_INTERVAL ? t->interval : 0; }

static int between_identified(const PcFrameTag *tag)
{
    const uint32_t need = PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    return (tag->valid & need) == need && tag->sequence && tag->update &&
           !(tag->flags & (PC_TAG_MIXED | PC_TAG_INTERMEDIATE));
}

/* Only the completed image can confirm what its first mesh claimed. A
 * repeated original keeps its own turn but cannot anchor the next pair.
 * The opening pan precedes the match tags and is numbered by guest flips. */
static int between_endpoint(const BetweenStep *s, const PcFrameTag *tag)
{
    if (between_interval(tag) != 2) return 0;
    if (between_training && (!s->training_overlay || !pc_frame_training_picture(tag) ||
        (s->phase == PC_TAG_PHASE_REACTION && !s->metadata_only && !s->training_players))) return 0;
    if (s->phase == PC_TAG_PHASE_INTRO && s->sequence == UINT32_MAX)
        return !(tag->flags & (PC_TAG_MIXED | PC_TAG_INTERMEDIATE)) && !(tag->valid & PC_TAG_HAS_SEQUENCE) &&
               (!(tag->valid & PC_TAG_HAS_PHASE) || tag->phase == PC_TAG_PHASE_UNKNOWN);
    return (tag->flags & PC_TAG_WHOLE) && between_identified(tag) && tag->phase == s->phase &&
           tag->sequence == s->sequence && tag->update == s->update;
}

static int between_doubt(void)
{
    for (unsigned i = 0; i < 8; ++i) if (mid.watch[i].id && mid.watch[i].doubted) return 1;
    return 0;
}

/* Polling a kept original during a search, a draw or a wait can change the
 * decision for this very turn. Recheck without spending a step of the pause. */
static int between_suspended(void)
{
    return mid.plan.ended || mid.plan.calm || mid.plan.pause.left;
}

static void between_record(int on)
{
    mid.recording = on;
    pc_vk_keep_draws(on);
}

/* The pose of a skipped original can still anchor the next pair. Its
 * Vulkan commands, screen bounds and replay IDs have no such use. */
static void between_arm(void)
{
    const BetweenStep *previous = mid.step[0];
    between_on = 1;
    between_record(between_two && previous->n && !previous->full && !between_suspended() && !pc_vk_between_off());
}

/* A rejected partial capture can leave without the usual history swap. */
static void between_reset_step(BetweenStep *s)
{
    s->n = s->banks = s->revision = 0;
    s->full = s->pose_only = s->cut = s->placed = s->metadata_only = s->training_overlay = 0;
    s->training_players = 0;
    s->view_count = s->cut_views = s->ball_views = 0;
}

static void between_close_picture(uint32_t phase)
{
    between_closed = 1;
    pc_vk_between_parts(0);
    if (!between_on) return;
    between_on = 0;
    if (between_log) fprintf(stderr, "[BETWEEN-STEP] ended by phase=%u after %u draws\n", phase, mid.step[1]->n);
    between_reset_step(mid.step[1]);
    between_record(0);
}

/* Another tag in the commands. The first draw of a passage turns the recording
 * on. Whatever else the title draws, as live play, turns it off at once and for
 * the rest of the picture. What names no passage decides nothing: the title
 * draws a little before it knows. */
static void between_tag(const PcFrameTag *t)
{
    if (mid.later) between_successor(t);
    if (between_closed || !(t->valid & PC_TAG_HAS_PHASE) || t->phase == PC_TAG_PHASE_UNKNOWN) return;
    if (!between_wanted(t)) {
        between_close_picture(t->phase);
        return;
    }
    if (between_training) {
        BetweenStep *s = mid.step[1];
        /* A missing overlay mark could leave the HUD in the scene.
         * Wait for a completely marked picture before using it as history. */
        if (t->pass == PC_TAG_PASS_OVERLAY && between_on && (s->n || s->metadata_only) &&
            t->phase == s->phase && t->sequence == s->sequence && t->update == s->update) {
            s->training_overlay = 1;
            return;
        }
        if (!pc_frame_training_scene(t) || s->training_overlay ||
            ((s->n || s->metadata_only) &&
             (t->phase != s->phase || t->sequence != s->sequence || t->update != s->update))) {
            between_close_picture(t->phase);
            return;
        }
    }
    if (!between_on) between_arm();
    /* A new shot or a refusal can become known after the previous stall.
     * Recording can also have been armed on a different display. Cancel
     * that list before the first mesh is sent in parts, keeping the pose. */
    if (mid.recording && (t->phase != mid.phase ||
        ((t->valid & PC_TAG_HAS_SEQUENCE) && t->sequence != mid.sequence) ||
        (t->flags & (PC_TAG_MIXED | PC_TAG_INTERMEDIATE | PC_TAG_DISCONTINUITY)) ||
        between_interval(t) == 1 || between_suspended() ||
        (!mid.step[1]->n && mid.display != pc_vk_display_generation()) ||
        (t->phase == PC_TAG_PHASE_REPLAY && (!between_replays || mid.hold.state != HOLD_ON))))
        between_record(0);
    pc_vk_between_parts(mid.recording && t->sequence == mid.sequence && between_early(t->phase));
}

/* The six corners of two triangles, for a draw that can cover its surface. The
 * renderer has to know that to tell whether anything was there before. */
static void between_screen(const float *vertices, uint32_t count, uint32_t used, uint32_t primitive,
                           const uint16_t *index, uint32_t n)
{
    static const uint8_t strip[6] = { 0, 1, 2, 2, 1, 3 }, fan[6] = { 0, 1, 2, 0, 2, 3 };
    const uint32_t stride = 4u * (uint32_t)(used ? __builtin_popcount(used) : 1);
    float corner[6][4];
    if (!(primitive == 5 ? n == 6 : (primitive == 6 || primitive == 7 || primitive == 10) && n == 4)) return;
    for (unsigned i = 0; i < 6; ++i) {
        const uint16_t at = index[primitive == 5 ? i : primitive == 6 ? strip[i] : fan[i]];
        if (at >= count) return;
        const float *v = vertices + (size_t)at * stride;
        float in[16][4];
        NvVshOutput out;
        for (unsigned a = 0; a < 16; ++a)
            if (used & (1u << a)) {
                memcpy(in[a], v, sizeof in[a]);
                v += 4;
            } else {
                in[a][0] = in[a][1] = in[a][2] = 0;
                in[a][3] = 1;
            }
        if (!mesh_vertex_run((const float (*)[4])in, &out)) return;
        memcpy(corner[i], out.pos, sizeof corner[i]);
    }
    pgraph_d3d11_replay_screen(corner);
}

/* The first vertex where one of its bones puts it. w is 0 if that is unknown. */
static void between_bone(const ProbeProgram *p, const float (*bank)[4], const float *v, uint32_t used,
                         float out[4])
{
    const unsigned input = p->input[p->n_index - 1];
    out[3] = 0;
    if (!(used & (1u << input))) return;
    const float a = v[4u * (unsigned)__builtin_popcount(used & ((1u << input) - 1u)) + p->part[p->n_index - 1]];
    const int row = interp_bone_row(a);
    if (row < 0) return;
    for (unsigned r = 0; r < 3; ++r)
        out[r] = bank[row + r][0] * v[0] + bank[row + r][1] * v[1] + bank[row + r][2] * v[2] + bank[row + r][3] * v[3];
    out[3] = 1;
}

/* Player meshes can share a shader, texture and draw size. A different
 * local position, index order or bone address rules out reusing that
 * pose. Leave rewritten vertices in the crowd and effects out of this. */
static uint64_t between_actor_key(uint64_t key, const ProbeProgram *program, const float *vertices,
                                  uint32_t count, uint32_t used, const uint16_t *index, uint32_t indices)
{
    const unsigned stride = used ? 4u * (unsigned)__builtin_popcount(used) : 4u;
    key = probe_mix(key, used);
    for (unsigned sample = 0; sample < 3 && sample < count; ++sample) {
        const uint32_t at = !sample ? 0 : sample == 1 ? count / 2 : count - 1;
        const float *v = vertices + (size_t)at * stride;
        uint64_t xy, zw;
        memcpy(&xy, v, sizeof xy);
        memcpy(&zw, v + 2, sizeof zw);
        key = probe_mix(probe_mix(key, xy), zw);
        if (program->kind == IP_SKINNED) {
            for (unsigned j = 0; j < program->n_index; ++j) {
                const unsigned bit = 1u << program->input[j];
                if (!(used & bit)) continue;
                const unsigned col = 4u * (unsigned)__builtin_popcount(used & (bit - 1u)) + program->part[j];
                key = probe_mix(key, (uint32_t)interp_bone_row(v[col]));
            }
        }
    }
    if (index && indices)
        key = probe_mix(key, (uint64_t)index[0] | (uint64_t)index[indices / 2] << 16 |
                             (uint64_t)index[indices - 1] << 32);
    return key;
}

/* The director can name 64 cameras. An untracked one must never wrap
 * onto the main view, its cut flag or its ball. */
static unsigned between_view(const PcFrameTag *t)
{
    return (t->valid & PC_TAG_HAS_VIEW) && t->view < BT_VIEWS - 1 ? t->view : BT_VIEWS - 1;
}

/* Count even a material whose program we cannot move. One such member
 * rules out shifting any of the others in this view. */
static void between_ball_part(BetweenStep *s, const PcFrameTag *t, const ProbeProgram *p, unsigned group)
{
    const unsigned view = between_view(t);
    if (!(s->ball_views & (1u << view))) {
        s->ball_views |= 1u << view;
        memset(s->ball[view], 0, sizeof s->ball[view]);
    }
    BetweenBall *b = &s->ball[view][group];
    if (!b->count && !b->bad) {
        const PcFrameCallbacks *cb = pc_frame_callbacks();
        b->first = (uint16_t)s->n;
        if (!cb->replay_ball || !cb->replay_ball(t, &b->pose)) b->bad = 1;
    }
    if (pc_ball_held(t->pass) ||
        !p || p->kind != IP_RIGID || view == BT_VIEWS - 1 ||
        (t->valid & PC_TAG_HAS_ACTOR) || view != t->view || !between_identified(t) ||
        !(t->flags & PC_TAG_WHOLE) || t->phase != PC_TAG_PHASE_REPLAY ||
        t->sequence != s->sequence || t->update != s->update ||
        b->count == BT_BALL_PARTS || b->first + b->count != s->n) b->bad = 1;
    if (!b->bad) ++b->count;
}

/* A mesh as the renderer is about to receive it. */
static void between_draw(const float *vertices, uint32_t count, uint32_t used, uint32_t primitive,
                         const uint16_t *index, uint32_t indices)
{
    BetweenStep *s = mid.step[1];
    if (s->metadata_only) return;
    const PcFrameTag *t = probe_tag();
    if (!vertices || !count) return;
    if (mid.recording && index && indices <= 6) between_screen(vertices, count, used, primitive, index, indices);
    if (!between_wanted(t) || (t->flags & PC_TAG_MIXED)) {
        ++between_loose;
        return;
    }
    if (!s->n) {
        s->phase = t->phase;
        s->sequence = t->sequence;
        s->update = t->update;
        s->shot = 0;
    }
    if (t->shot > s->shot) s->shot = t->shot;
    s->cut |= (t->flags & PC_TAG_DISCONTINUITY) != 0;
    /* Not every draw names the shot. When the title's camera jumped in a way
     * that could be a cut or not, none does for the rest of the scene. Such a
     * jump is marked as a cut at its own step. */
    s->placed |= (t->valid & PC_TAG_HAS_SHOT) != 0;
    if (t->valid & PC_TAG_HAS_VIEW_COUNT && t->view_count > s->view_count) s->view_count = t->view_count;
    if (t->valid & PC_TAG_HAS_VIEW && t->flags & PC_TAG_VIEW_CUT) s->cut_views |= 1u << between_view(t);
    /* The renderer still repeats these commands with the original's
     * constants. Never use the HUD to estimate a camera or animate it. */
    if ((t->valid & PC_TAG_HAS_PASS) && t->pass == PC_TAG_PASS_OVERLAY) return;
    /* A temporary pause or an unavailable window can still use this pose
     * next time. Only a final refusal for this same passage makes it dead.
     * Confirm the endpoint at show as usual, including its update number. */
    if (!s->n && !between_log && mid.plan.ended && between_identified(t) &&
        s->phase == mid.phase && s->sequence == mid.sequence) {
        s->metadata_only = 1;
        return;
    }
    if (s->n == BT_DRAWS) {
        s->full = 1;
        return;
    }
    const unsigned program = probe_program();
    const ProbeProgram *p = program == IP_NONE ? NULL : &probe.program[program];
    const unsigned group = t->valid & PC_TAG_HAS_PASS ? pc_ball_group(t->pass) : PC_BALL_GROUPS;
    const unsigned ball = group < PC_BALL_GROUPS ? group + 1u : 0;
    if (ball) between_ball_part(s, t, p, ball - 1);
    if (!p || (p->kind != IP_RIGID && p->kind != IP_SKINNED)) return;
    uint32_t revision, textures = 0;
    const float (*bank)[4] = (const float (*)[4])nv2a_vsh_constants(&revision);
    if (!s->banks || revision != s->revision) {
        if (s->banks == BT_DRAWS) {
            s->full = 1;
            return;
        }
        /* Only the current recorded step supplies a whole shader bank.
         * probe_classify identifies projection rows 96 or 97. The last
         * row used from a previous pose is its world's fourth row. */
        const int pose = !mid.recording && p->base + 8 <= BT_POSE_ROWS;
        s->pose_only |= pose;
        memcpy(s->bank[s->banks++], bank, pose ? BT_POSE_ROWS * sizeof *bank : sizeof s->bank[0]);
        s->revision = revision;
    } else if (s->pose_only && p->base + 8 > BT_POSE_ROWS) {
        /* A different program can use the same revision. */
        memcpy(s->bank[s->banks-1]+BT_POSE_ROWS, bank+BT_POSE_ROWS,
               (NV2A_VSH_CONSTANTS-BT_POSE_ROWS) * sizeof *bank);
    }
    const unsigned view = between_view(t);
    /* A sorted copy can change slot. Its mesh key must be independent of
     * the slot. Light source and trail age are established separately. */
    const unsigned pass = ball && group >= PC_BALL_TRAIL ? PC_TAG_PASS_BALL_TRAIL :
                          ball && group >= PC_BALL_CAST ? PC_TAG_PASS_BALL_SHADOW :
                          t->valid & PC_TAG_HAS_PASS ? t->pass & 7u : 7u;
    BetweenDraw *d = &s->draw[s->n++];
    d->key = probe_mix(probe_mix(probe_signature(view * 8u + pass, t->valid & PC_TAG_HAS_ACTOR ? t->actor & 255u : 0,
                                                 s_gpu.imm_count || s_gpu.inline_count,
                                                 t->phase != PC_TAG_PHASE_REPLAY, ball ? &textures : NULL), count), indices);
    memcpy(d->point, vertices, sizeof d->point);
    /* Relative addressing may select a high row even in a pose-only step. */
    if (p->kind == IP_SKINNED) between_bone(p, bank, vertices, used, d->point);
    d->bank = (uint16_t)(s->banks - 1);
    d->program = (uint16_t)program;
    d->pair = BT_NONE;
    d->kind = p->kind;
    d->base = p->base;
    d->dots = p->dots;
    d->actor = t->valid & PC_TAG_HAS_ACTOR ? (uint8_t)(128u | t->actor) : 0;
    d->ball = (uint8_t)ball;
    if (ball) d->key = probe_mix(d->key, textures);
    if (d->actor || ball) d->key = between_actor_key(d->key, p, vertices, count, used, index, indices);
    d->view = (uint8_t)view;
    d->shadow = (uint8_t)interp_depth_only(s_gpu.format, s_gpu.color_offset);
    d->projected = 0;
    if (between_training && d->actor) {
        /* A racket, its extra material traversal and its shadow can use
         * the same mesh. Preserve the full visit and light identity. */
        d->key = probe_mix(d->key, t->pass);
        if (t->pass >= PC_TAG_PASS_TRAINING_CAST) {
            if (!d->shadow) d->projected = 1 + (t->pass - PC_TAG_PASS_TRAINING_CAST) % PC_TRAINING_PROJECTIONS;
        } else if (!d->shadow) s->training_players |= 1u << t->actor;
    }
    d->subject = 0;
    if (mid.recording) pgraph_d3d11_replay_id(s->n);
}

/* The four rows as a matrix that takes a position to clip space. */
static void between_matrix(const BetweenStep *s, const BetweenDraw *d, double m[4][4])
{
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            m[r][c] = d->dots ? s->bank[d->bank][d->base + r][c] : s->bank[d->bank][d->base + c][r];
}

/* A camera in perspective. Flat text has a constant w. */
static int between_deep(const double m[4][4])
{
    return fabs(m[3][0]) + fabs(m[3][1]) + fabs(m[3][2]) > 1e-9;
}

static int between_finite(const double m[4][4])
{
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            if (!isfinite(m[r][c])) return 0;
    return 1;
}

static int between_invert(const double in[4][4], double out[4][4])
{
    double a[4][8];
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 8; ++c) a[r][c] = c < 4 ? in[r][c] : c - 4 == r;
    for (unsigned c = 0; c < 4; ++c) {
        unsigned best = c;
        for (unsigned r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[best][c])) best = r;
        if (!(fabs(a[best][c]) > 1e-12)) return 0;
        for (unsigned k = 0; k < 8; ++k) {
            const double x = a[c][k];
            a[c][k] = a[best][k];
            a[best][k] = x;
        }
        const double scale = 1.0 / a[c][c];
        for (unsigned k = 0; k < 8; ++k) a[c][k] *= scale;
        for (unsigned r = 0; r < 4; ++r) {
            const double f = a[r][c];
            if (r != c && f != 0) for (unsigned k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
        }
    }
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) out[r][c] = a[r][c + 4];
    return between_finite(out);
}

static void between_multiply(const double a[4][4], const double b[4][4], double out[4][4])
{
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            out[r][c] = 0;
            for (unsigned k = 0; k < 4; ++k) out[r][c] += a[r][k] * b[k][c];
        }
}

/* Whether `whole` takes the new matrix to the old one. Column by column: they
 * can differ in size by the distance to the origin. */
static int between_same(const double whole[4][4], const double now[4][4], const double old[4][4])
{
    double at[4][4];
    between_multiply(whole, now, at);
    for (unsigned c = 0; c < 4; ++c) {
        double most = 0, off = 0;
        for (unsigned r = 0; r < 4; ++r) {
            if (!isfinite(old[r][c]) || !isfinite(at[r][c])) return 0;
            most = fmax(most, fabs(old[r][c]));
            off = fmax(off, fabs(old[r][c] - at[r][c]));
        }
        if (!(off <= 0.002 * most)) return 0;
    }
    return 1;
}

/* A search spends only the time left after reserving the expected GPU
 * tail and the hand-over. Poll the original even in a large group of
 * indistinguishable draws. A stopped search invalidates every view. */
typedef struct {
    uint64_t until, display;
    const char *stop;
} BetweenSearch;

static void between_later(int now);

static int between_search_room(BetweenSearch *search)
{
    if (!search) return 1;
    if (mid.later && nv2a_flip_stalled()) between_later(0);
    if (!nv2a_flip_stalled() || between_suspended() || between_doubt()) search->stop = "slot unavailable";
    else if (search->display != pc_vk_display_generation()) search->stop = "display changed";
    else if (pc_commands_now() >= search->until) search->stop = "no time in the search";
    return !search->stop;
}

/* The same draws in the same order, with a bounded look ahead. */
static int between_pair(const BetweenStep *old, BetweenStep *now, BetweenSearch *search)
{
    uint32_t i = 0, j = 0, visited = 0;
    while (i < old->n && j < now->n) {
        if (!(visited++ & 255u) && !between_search_room(search)) return 0;
        if (old->draw[i].key == now->draw[j].key) {
            now->draw[j++].pair = (uint16_t)i++;
            continue;
        }
        unsigned d = 1;
        for (; d <= BT_WINDOW; ++d) {
            if (j + d < now->n && now->draw[j + d].key == old->draw[i].key) { j += d; break; }
            if (i + d < old->n && old->draw[i + d].key == now->draw[j].key) { i += d; break; }
        }
        if (d > BT_WINDOW) ++i, ++j;
    }
    return 1;
}

static int between_order(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

/* The upper median is within a fifth of half the width exactly when a
 * strict majority is within it. Compare the original floats to a double:
 * the float nearest 0.2 is already beyond the cut. */
static int between_camera_motion(const float *moves, unsigned n)
{
    unsigned within = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (!isfinite(moves[i])) return -1;
        within += (double)moves[i] <= 0.2;
    }
    return within > n / 2;
}

/* Only a diagnostic needs the distance itself. The samples are static
 * and belong to this view until the next search clears camera_of. */
static double between_camera_distance(void)
{
    float *samples = mid.camera_of.samples;
    if (samples) {
        const unsigned n = mid.camera_of.measured;
        qsort(samples, n, sizeof *samples, between_order);
        mid.camera_of.move = samples[n / 2];
        mid.camera_of.samples = NULL;
    }
    return mid.camera_of.move;
}

/* A depth target can exceed the size of the whole screen. Neither its
 * viewport nor a flat overlay says anything about the camera. Read only
 * the three coefficients of w used by between_deep, in either layout. */
static int between_scenery(const BetweenStep *s, const BetweenDraw *d)
{
    if (d->kind != IP_RIGID || d->actor || d->ball || d->shadow || d->projected) return 0;
    const float (*m)[4] = &s->bank[d->bank][d->base];
    const double depth = d->dots ? fabs(m[3][0]) + fabs(m[3][1]) + fabs(m[3][2])
                                 : fabs(m[0][3]) + fabs(m[1][3]) + fabs(m[2][3]);
    return depth > 1e-9 && isfinite(depth);
}

/* The camera's half step in one view. Everything that stands still moves by the
 * same change of clip space, wherever it is and in view or not. So one matrix
 * must take the new matrix of most draws to the old one. Players do not count.
 * Of the others each draw that no earlier candidate explains gives the next. */
static int between_camera_of(const BetweenStep *old, const BetweenStep *now, unsigned view, BetweenSearch *search)
{
    static uint8_t tried[BT_DRAWS];
    static uint16_t list[BT_DRAWS];
    static float samples[2][BT_DRAWS];
    float *moves = samples[0], *accepted = samples[1];
    unsigned pairs = 0, best = 0, measured = 0;
    memset(&mid.camera_of, 0, sizeof mid.camera_of);
    for (uint32_t i = 0; i < now->n; ++i) {
        if (!(i & 255u) && !between_search_room(search)) return 0;
        const BetweenDraw *d = &now->draw[i];
        if (d->view != view || d->pair == BT_NONE || !between_scenery(now,d) ||
            !between_scenery(old,&old->draw[d->pair])) continue;
        tried[pairs] = 0;
        list[pairs++] = (uint16_t)i;
    }
    mid.camera_of.pairs = pairs;
    if (pairs < 24) {
        mid.why = "few pairs";
        return 0;
    }
    for (unsigned w = 0, next = 0; w < BT_WORLDS && best * 2 < pairs; ++w) {
        double a[4][4], b[4][4], back[4][4], whole[4][4];
        unsigned fit = 0, in_front = 0;
        while (next < pairs && tried[next]) ++next;
        if (next == pairs) break;
        const BetweenDraw *d = &now->draw[list[next]];
        tried[next] = 1;
        between_matrix(now, d, b);
        between_matrix(old, &old->draw[d->pair], a);
        if (!between_invert(b, back)) continue;
        between_multiply(a, back, whole);
        for (unsigned i = 0; i < pairs; ++i) {
            if (!(i & 63u) && !between_search_room(search)) return 0;
            const BetweenDraw *e = &now->draw[list[i]];
            double x[4][4], y[4][4], at[4], to[4];
            between_matrix(old, &old->draw[e->pair], x);
            between_matrix(now, e, y);
            if (!between_same(whole, y, x)) continue;
            tried[i] = 1;
            ++fit;
            /* How far the picture moves at its distance, in view or not. */
            for (unsigned r = 0; r < 4; ++r)
                at[r] = y[r][0] * e->point[0] + y[r][1] * e->point[1] + y[r][2] * e->point[2] + y[r][3] * e->point[3];
            if (!isfinite(at[3])) {
                mid.why = "invalid camera point";
                return 0;
            }
            if (!(at[3] > 1e-6)) continue;
            for (unsigned r = 0; r < 2; ++r) at[r] = fmax(-at[3], fmin(at[3], at[r]));
            for (unsigned r = 0; r < 4; ++r)
                to[r] = whole[r][0] * at[0] + whole[r][1] * at[1] + whole[r][2] * at[2] + whole[r][3] * at[3];
            moves[in_front++] = !(to[3] > 1e-6) ? 4.0f :
                (float)hypot(to[0] / to[3] - at[0] / at[3], to[1] / to[3] - at[1] / at[3]);
        }
        if (fit <= best) continue;
        best = fit;
        measured = in_front;
        float *swap = accepted;
        accepted = moves;
        moves = swap;
        for (unsigned r = 0; r < 4; ++r)
            for (unsigned c = 0; c < 4; ++c) mid.half[view][r][c] = 0.5 * (whole[r][c] + (r == c));
    }
    mid.camera_of.fit = best;
    int motion = 0;
    if (measured) {
        if (!between_search_room(search)) return 0;
        motion = between_camera_motion(accepted, measured);
        if (motion < 0) {
            mid.why = "invalid camera motion";
            return 0;
        }
        mid.camera_of.samples = accepted;
        mid.camera_of.measured = measured;
        if (between_log) (void)between_camera_distance();
        if (!between_search_room(search)) return 0;
    }
    if (best < 12 || best * 2 < pairs || measured < 8) {
        mid.why = "camera";
        return 0;
    }
    if (!motion) {
        mid.why = "cut";
        return 0;
    }
    return 1;
}

/* How much of the picture a draw's viewport takes. */
static double between_area(const BetweenStep *s, const BetweenDraw *d)
{
    return fabs((double)s->bank[d->bank][58][0] * s->bank[d->bank][58][1]);
}

/* Either view can borrow the other's shadow. In doubles a local shadow
 * for one player does not account for the other player's shadow. */
static int between_shared_shadow(const BetweenStep *now)
{
    uint32_t players[256] = {0}, shadows[256] = {0};
    for (uint32_t i = 0; i < now->n; ++i) {
        const BetweenDraw *d = &now->draw[i];
        double m[4][4];
        if (!d->actor) continue;
        between_matrix(now, d, m);
        if (!d->shadow && !between_deep(m)) continue;
        uint32_t *views = d->shadow ? shadows : players;
        views[d->actor] |= 1u << d->view;
        views[0] |= 1u << d->view;      /* also keep the whole-view veto */
    }
    if (!shadows[0] || !players[0]) return 0;
    for (unsigned a = 0; a < 256; ++a) {
        const uint32_t borrowed = players[a] & ~shadows[a];
        if (((shadows[a] & ~mid.still) && (borrowed & mid.still)) ||
            ((shadows[a] & mid.still) && (borrowed & ~mid.still))) return 1;
    }
    return 0;
}

/* A replay shows several views in one picture, each with a camera of its own.
 * One that fills the picture has to have moved in a way that is understood.
 * Any other that has not, because it cuts by itself or shows too little, stays
 * at the new step (mid.still), and so does what the title names no view for.
 * Only if it says that there is one view all draws are of it, named or not. Of
 * a replay it has to say so. */
static int between_camera(const BetweenStep *old, BetweenStep *now, BetweenSearch *search)
{
    double area[BT_VIEWS] = {0}, most = 0;
    const char *why = mid.why;
    const uint32_t unnamed = 1u << (BT_VIEWS - 1);
    mid.views = mid.still = 0;
    memset(&mid.camera_of, 0, sizeof mid.camera_of);
    for (uint32_t i = 0; i < now->n; ++i) mid.views |= 1u << now->draw[i].view;
    const uint32_t drawn_views = mid.views;   /* including meshes without a named view */
    mid.views &= ~unnamed;
    if (now->phase == PC_TAG_PHASE_REPLAY && (!now->view_count ||
        (now->view_count == 1 ? (mid.views & ~1u) != 0 : !(mid.views & 1u)))) {
        mid.why = "views not known";
        return 0;
    }
    if (now->cut_views & 1u) {
        mid.why = "cut";
        return 0;
    }
    if (now->view_count <= 1 && !(mid.views & (mid.views - 1)) && (!now->ball_views || mid.views == 1)) {
        if (drawn_views != 1)
            for (uint32_t i = 0; i < now->n; ++i) now->draw[i].view = 0;
        mid.views = 1;
        return between_camera_of(old, now, 0, search);
    }
    mid.still = unnamed;
    for (uint32_t i = 0; i < now->n; ++i) {
        const BetweenDraw *d = &now->draw[i];
        if (d->view == BT_VIEWS - 1) continue;
        const double size = between_area(now, d);
        if (!(size > area[d->view]) || !isfinite(size) || !between_scenery(now,d)) continue;
        area[d->view] = size;
        if (size > most) most = size;
    }
    int found = 0;
    for (unsigned v = 0; v < BT_VIEWS - 1; ++v) {
        if (!(mid.views & (1u << v))) continue;
        /* EB620 draws the full scene in view zero. A large or equally
         * sized inset cannot stand in for it. */
        const int required = v == 0 || area[v] >= most;
        if (now->cut_views & (1u << v)) {
            mid.still |= 1u << v;
            if (!required) continue;
            mid.why = "cut";
            return 0;
        }
        if (!between_camera_of(old, now, v, search)) {
            if (required || (search && search->stop)) return 0;
            mid.still |= 1u << v;
        }
        else found |= required;
    }
    if (!found) {
        if (!mid.views) mid.why = "views not known";
        return 0;
    }
    if ((drawn_views & mid.still) && between_shared_shadow(now)) {
        mid.why = "shadow of another view";
        return 0;
    }
    mid.why = why;                      /* not of a smaller view */
    return 1;
}

/* How far a draw moved by itself, in the title's units, which are centimeters.
 * The camera is taken out, and each axis is divided by its zoom. */
static double between_moved(const BetweenStep *old, const BetweenDraw *a, const BetweenStep *now, const BetweenDraw *d)
{
    double x[4][4], b[4][4], sum = 0;
    double was[4], is[4];
    if (!(a->point[3] != 0) || !(d->point[3] != 0)) return HUGE_VAL;
    between_matrix(old, a, x);
    between_matrix(now, d, b);
    for (unsigned r = 0; r < 4; ++r) {
        was[r] = x[r][0] * a->point[0] + x[r][1] * a->point[1] + x[r][2] * a->point[2] + x[r][3] * a->point[3];
        is[r] = b[r][0] * d->point[0] + b[r][1] * d->point[1] + b[r][2] * d->point[2] + b[r][3] * d->point[3];
    }
    for (unsigned r = 0; r < 4; ++r) {
        double at = 0;
        const double zoom = sqrt(x[r][0] * x[r][0] + x[r][1] * x[r][1] + x[r][2] * x[r][2]);
        if (r == 2 || !(zoom > 0)) continue;    /* depth tells no more than w */
        for (unsigned c = 0; c < 4; ++c) at += (2 * mid.half[d->view][r][c] - (r == c)) * is[c];
        sum += (was[r] - at) * (was[r] - at) / (zoom * zoom);
    }
    return sqrt(sum);
}

/* A skinned mesh supplies a transform from the world to the camera or
 * light. All the parts used as a reference must agree at both ends. */
static int between_equal_matrix(const BetweenStep *step, const BetweenDraw *a, const BetweenDraw *b)
{
    if (a->dots != b->dots) return 0;
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            if (step->bank[a->bank][a->base + r][c] != step->bank[b->bank][b->base + r][c]) return 0;
    return 1;
}

/* Establish the light transform once per player in each view, before
 * moving any part. A flat draw into a color surface is never a light. */
static int between_light(const BetweenStep *old, const BetweenStep *now, BetweenSubject *subject)
{
    if (!subject->light || subject->light == BT_NONE) return 0;
    const BetweenDraw *d = &now->draw[subject->light - 1];
    double a[4][4], b[4][4], inverse[4][4];
    between_matrix(old, &old->draw[d->pair], a);
    between_matrix(now, d, b);
    if (!between_invert(b, inverse) || !between_invert(a, inverse)) return 0;
    between_multiply(b, inverse, subject->relight);
    return between_finite(subject->relight) && between_same(subject->relight, a, b);
}

static int between_world(const float (*bank)[4], unsigned first);

/* Gram matrix of the three axes. A model may have a uniform scale, but
 * the two steps and the result must all have the same one. */
static double between_dot(const double m[4][4], unsigned i, unsigned j)
{
    return m[0][i] * m[0][j] + m[1][i] * m[1][j] + m[2][i] * m[2][j];
}

static int between_orthogonal(const double m[4][4], double scale2)
{
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = i; j < 3; ++j)
            if (!(fabs(between_dot(m, i, j) - (i == j ? scale2 : 0)) <= 0.0001 * scale2)) return 0;
    return 1;
}

/* Averaging two rotations shortens a racket by cos(angle/2). For a
 * rigid turn the squared lengths of the mean M in its principal axes
 * are 1, h*h, h*h after removing scale. Restore the two shortened axes
 * with M * (I + (I - M' M / scale^2) / (h * (1+h))). The rotation axis
 * and the position of the grip are unchanged. Avoid ambiguous half turns. */
static int between_rigid_midpoint(const double a[4][4], const double b[4][4], double out[4][4])
{
    const double scale2 = between_dot(a, 0, 0);
    if (!(scale2 > 0.04 && scale2 < 25) ||
        !between_orthogonal(a, scale2) || !between_orthogonal(b, scale2)) return 0;
    double m[4][4], gram[3][3];
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) m[r][c] = 0.5 * (a[r][c] + b[r][c]);
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 3; ++j) gram[i][j] = between_dot(m, i, j) / scale2;
    const double h2 = 0.5 * (gram[0][0] + gram[1][1] + gram[2][2] - 1);
    if (!(h2 > 0.0625 && h2 < 0.99995)) return 0;
    const double factor = 1 / (sqrt(h2) + h2);
    memcpy(out, m, sizeof m);
    for (unsigned r = 0; r < 3; ++r)
        for (unsigned c = 0; c < 3; ++c)
            for (unsigned k = 0; k < 3; ++k)
                out[r][c] += m[r][k] * ((k == c) - gram[k][c]) * factor;
    return between_orthogonal(out, scale2);  /* also rejects a change of handedness */
}

static uint16_t between_projector(const BetweenSubject *s, const BetweenDraw *d)
{
    return d->shadow ? s->light : d->projected ? s->projected[d->projected - 1] : s->body;
}

/* Only accept a single rigid object reproduced by every material and
 * every shadow of this player in this view. An unconfirmed part keeps
 * the prior linear treatment for the entire object. No light or ground
 * projection needs to be inverted here. Return 0 only on a deadline. */
static int between_rotation(const BetweenStep *old, const BetweenStep *now, BetweenSubject *s, BetweenSearch *search)
{
    if (!s->body || s->body == BT_NONE) return 1;
    unsigned visits = 0;
    const BetweenDraw *model = NULL;
    for (uint16_t n = s->rigid; n; n = now->draw[n - 1].next_rigid) {
        if (!(++visits & 63u) && !between_search_room(search)) return 0;
        const BetweenDraw *d = &now->draw[n - 1];
        if (!d->shadow && !d->projected && !d->dots) {
            model = d;
            break;
        }
    }
    if (!model) return 1;
    const BetweenDraw *before = &old->draw[model->pair];
    const float (*x)[4] = old->bank[before->bank] + before->base + 4;
    const float (*y)[4] = now->bank[model->bank] + model->base + 4;
    if (!between_world(x, 0) || !between_world(y, 0)) return 1;
    double a[4][4], b[4][4], camera[4][4];
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        a[r][c] = x[c][r];
        b[r][c] = y[c][r];
        camera[r][c] = 2 * mid.half[model->view][r][c] - (r == c);
    }
    if (!between_rigid_midpoint(a, b, s->object)) return 1;
    for (uint16_t n = s->rigid; n; n = now->draw[n - 1].next_rigid) {
        if (!(++visits & 31u) && !between_search_room(search)) return 0;
        const BetweenDraw *d = &now->draw[n - 1], *was = &old->draw[d->pair];
        const uint16_t ref = between_projector(s, d);
        if (!ref || ref == BT_NONE) return 1;
        if (!d->shadow && !d->projected && !d->dots && d != model &&
            (memcmp(x, old->bank[was->bank] + was->base + 4, 4 * sizeof *x) ||
             memcmp(y, now->bank[d->bank] + d->base + 4, 4 * sizeof *y))) return 1;
        const BetweenDraw *base = &now->draw[ref - 1];
        double p[4][4], q[4][4], clip[4][4];
        between_matrix(old, &old->draw[base->pair], p);
        between_matrix(now, base, q);
        if (d == model && !between_same(camera, q, p)) return 1;
        between_matrix(old, was, clip);
        if (!between_same(p, a, clip)) return 1;
        between_matrix(now, d, clip);
        if (!between_same(q, b, clip)) return 1;
    }
    s->turning = 1;
    return 1;
}

static int between_subjects(const BetweenStep *old, BetweenStep *now, BetweenSearch *search)
{
    static uint16_t by_view[BT_VIEWS][256];
    uint8_t stiff[256] = {0};
    unsigned count = 0;
    memset(by_view, 0, sizeof by_view);
    for (uint32_t i = 0; i < now->n; ++i) {
        BetweenDraw *d = &now->draw[i];
        if (!(i & 255u) && !between_search_room(search)) return 0;
        d->subject = 0;
        if (!d->actor || (mid.still & (1u << d->view)) || stiff[d->actor]) continue;
        const BetweenDraw *a = d->pair == BT_NONE ? NULL : &old->draw[d->pair];
        if (!a || a->actor != d->actor || a->kind != d->kind || a->shadow != d->shadow || a->projected != d->projected ||
            a->base != d->base || a->dots != d->dots) {
            stiff[d->actor] = 1;
            continue;
        }
        uint16_t *slot = &by_view[d->view][d->actor];
        if (!*slot) {
            *slot = (uint16_t)++count;    /* at most one new subject per draw */
            mid.subject[*slot] = (BetweenSubject){ .actor = d->actor };
        }
        d->subject = *slot;
        BetweenSubject *subject = &mid.subject[*slot];
        if (d->kind == IP_RIGID) {
            d->next_rigid = subject->rigid;
            subject->rigid = (uint16_t)(i + 1);
        }
        if (!d->shadow && !d->projected && d->kind != IP_SKINNED) continue;
        /* Materials of the same mesh often share the same camera or light.
         * A reference has already passed all the checks below. Its two
         * matrices must agree, including orientation, before reusing it. */
        uint16_t *ref = NULL;
        if (d->kind == IP_SKINNED) {
            ref = d->shadow ? &subject->light : d->projected ?
                  &subject->projected[d->projected - 1] : &subject->body;
            if (*ref && *ref != BT_NONE) {
                const BetweenDraw *first = &now->draw[*ref - 1];
                if (between_equal_matrix(now, d, first) && between_equal_matrix(old, a, &old->draw[first->pair]))
                    continue;
            }
        }
        double was[4][4], is[4][4];
        between_matrix(old, a, was);
        between_matrix(now, d, is);
        if (!between_finite(was) || !between_finite(is) ||
            (d->shadow && (between_deep(was) || between_deep(is)))) {
            stiff[d->actor] = 1;
            continue;
        }
        /* A projected color draw has its own perspective matrix. It can
         * follow the verified pose but never defines the body's camera. */
        if (d->projected && (!between_deep(was) || !between_deep(is))) {
            stiff[d->actor] = 1;
            continue;
        }
        if (!ref) {
            if (d->shadow) subject->carried_shadow = 1;
            continue;
        }
        if (!d->shadow && (!between_deep(was) || !between_deep(is))) continue;
        *ref = *ref ? BT_NONE : (uint16_t)(i + 1);
    }
    for (unsigned i = 1; i <= count; ++i) {
        BetweenSubject *s = &mid.subject[i];
        if (!(i & 63u) && !between_search_room(search)) return 0;
        if (!stiff[s->actor] && s->carried_shadow && !between_light(old, now, s)) stiff[s->actor] = 1;
        if (!stiff[s->actor] && s->rigid && !between_rotation(old, now, s, search)) return 0;
    }
    unsigned frozen = 0;
    for (unsigned a = 1; a < 256; ++a) frozen += stiff[a];
    if (frozen) {
        mid.stiff += frozen;
        for (uint32_t i = 0; i < now->n; ++i)
            if (stiff[now->draw[i].actor]) now->draw[i].pair = BT_NONE;
    }
    return 1;
}

/* 82070 and 7FFD0 can both write c[97..100]. Only the former uploads
 * the model's projection. Check every component against the independently
 * observed product and verify the camera and model that produced it. */
static int between_ball_camera(const BetweenStep *step, const BetweenBall *ball, double camera[4][4])
{
    const PcReplayBall *pose = &ball->pose;
    double w[4][4], clip[4][4], scale = 0;
    if (!between_world(pose->world, 0)) return 0;
    between_matrix(step, &step->draw[ball->first], clip);
    if (!between_deep(clip) || !(clip[3][3] > 1e-6)) return 0;
    for (unsigned c = 0; c < 4; ++c) for (unsigned r = 0; r < 4; ++r) {
        if (clip[r][c] != pose->clip[c][r]) return 0;
        w[r][c] = pose->world[c][r];
        camera[r][c] = pose->camera[c][r];
    }
    for (unsigned c = 0; c < 3; ++c) for (unsigned j = 0; j <= c; ++j) {
        double dot = 0;
        for (unsigned r = 0; r < 3; ++r) dot += w[r][c] * w[r][j];
        if (!c) scale = dot;
        if (!(fabs(dot - (j == c ? scale : 0)) <= 0.002 * scale)) return 0;
    }
    /* The ordinary camera consensus tolerates two parts per thousand
     * per column. At long range this can conceal a missing translation.
     * Here all three inputs are available, so allow only roundoff of
     * the four-term products, including terms that cancel. */
    if (!between_finite(camera) || !between_finite(clip)) return 0;
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        double expected = 0, magnitude = 0;
        for (unsigned k = 0; k < 4; ++k) {
            const double term = camera[r][k] * w[k][c];
            expected += term;
            magnitude += fabs(term);
        }
        if (!(fabs(clip[r][c] - expected) <= 8 * FLT_EPSILON * (1 + magnitude))) return 0;
    }
    return 1;
}

/* One model and its projections per view, each in a contiguous group.
 * A different LOD, an omitted traversal or a change in the relation
 * between this camera and the court leaves all its parts at B. */
static int between_ball_project(const BetweenStep *old, const BetweenStep *now, unsigned view,
                                unsigned previous, unsigned group, const double centre[3])
{
    const uint32_t bit = 1u << view;
    const BetweenBall *a = &old->ball[view][previous], *b = &now->ball[view][group];
    if (!(old->ball_views & bit) || ((mid.still | now->cut_views) & bit) ||
        old->phase != PC_TAG_PHASE_REPLAY || now->phase != old->phase || now->cut ||
        now->sequence != old->sequence || now->update - old->update != 1 ||
        a->bad || b->bad || !b->count || a->count != b->count ||
        a->first + a->count > old->n || b->first + b->count > now->n) return 0;
    for (unsigned i = 0; i < b->count; ++i) {
        const BetweenDraw *x = &old->draw[a->first + i], *y = &now->draw[b->first + i];
        if (x->ball != previous + 1 || y->ball != group + 1 ||
            x->view != view || y->view != view || x->key != y->key ||
            x->shadow || y->shadow || x->program != y->program || x->base != y->base || x->dots != y->dots ||
            (i && (!between_equal_matrix(old, x, &old->draw[a->first]) ||
                   !between_equal_matrix(now, y, &now->draw[b->first])))) return 0;
    }
    double travel = 0;
    for (unsigned r = 0; r < 3; ++r) {
        const double d = (double)b->pose.world[3][r] - a->pose.world[3][r];
        travel += d * d;
    }
    if (!(travel <= BT_BALL_CM * BT_BALL_CM)) return 0;
    double ca[4][4], cb[4][4], whole[4][4], w[4][4];
    if (!between_ball_camera(old, a, ca) || !between_ball_camera(now, b, cb)) return 0;
    const int copy = group >= PC_BALL_CAST && group < PC_BALL_TRAIL;
    const PcReplayBall *first = &old->ball[view][PC_BALL_VISIBLE].pose, *last = &now->ball[view][PC_BALL_VISIBLE].pose;
    if (group == PC_BALL_SHADOW || copy) {
        if (a->pose.ground != b->pose.ground ||
            !between_ball_receiver(first, &a->pose, copy) || !between_ball_receiver(last, &b->pose, copy)) return 0;
        if (copy) {
            double distance = 0;
            for (unsigned k=0; k<3; ++k) {
                const double dx = (double)a->pose.light.player[k] - b->pose.light.player[k];
                distance += dx*dx;
            }
            if (!(distance <= BT_FAR*BT_FAR)) return 0;
        }
    } else if (group >= PC_BALL_TRAIL) {
        if (memcmp(a->pose.camera, first->camera, sizeof a->pose.camera) ||
            memcmp(b->pose.camera, last->camera, sizeof b->pose.camera)) return 0;
    } else {
        for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c)
            whole[r][c] = 2 * mid.half[view][r][c] - (r == c);
        if (!between_same(whole, cb, ca)) return 0;
    }
    /* Interpolate the centre, then project it. Averaging two rotations
     * can flatten even a perfectly round ball during fast spin. */
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        ca[r][c] = 0.5 * (ca[r][c] + cb[r][c]);
        w[r][c] = b->pose.world[c][r];
        if (c == 3 && r < 3) {
            w[r][c] = centre ? centre[r] : 0.5 * (w[r][c] + a->pose.world[c][r]);
            mid.ball_centre[view][group][r] = w[r][c];
        }
    }
    if (copy && b->pose.light.count) between_light_midpoint(first,last,&a->pose.light,&b->pose.light,ca);
    double (*clip)[4] = mid.ball_clip[view][group];
    between_multiply(ca, w, clip);
    if (!(clip[3][3] > 1e-6) || !between_finite(clip)) return 0;
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c)
        if (fabs(clip[r][c]) > FLT_MAX) return 0;
    return 1;
}

static int between_trail_project(const BetweenStep *old, const BetweenStep *now, unsigned view,
                                 unsigned previous[PC_BALL_GROUPS])
{
    const PcReplayBall *a[PC_BALL_TRAILS], *b[PC_BALL_TRAILS];
    for (unsigned i = 0; i < PC_BALL_TRAILS; ++i) {
        const BetweenBall *x = &old->ball[view][PC_BALL_TRAIL + i], *y = &now->ball[view][PC_BALL_TRAIL + i];
        if (!x->count || !y->count || x->bad || y->bad) return 0;
        a[i] = &x->pose;
        b[i] = &y->pose;
    }
    BetweenTrail clock;
    unsigned from[PC_BALL_TRAILS], to[PC_BALL_TRAILS];
    if (old->view_count != now->view_count ||
        !between_same_point(a[0]->path.xyz[0], old->ball[view][PC_BALL_VISIBLE].pose.world[3]) ||
        !between_same_point(b[0]->path.xyz[0], now->ball[view][PC_BALL_VISIBLE].pose.world[3]) ||
        !between_trail_clock(&a[0]->path, &b[0]->path, now->view_count, BT_BALL_CM, &clock) ||
        !between_trail_order(a, &clock, from) || !between_trail_order(b, &clock, to)) return 0;
    for (unsigned i = 0; i < PC_BALL_TRAILS; ++i) {
        const unsigned group = PC_BALL_TRAIL + to[i];
        previous[group] = PC_BALL_TRAIL + from[i];
        if (!between_ball_project(old, now, view, previous[group], group, clock.centre[i])) return 0;
    }
    return 1;
}

/* 146C00 orders the lights separately for each player. Only actual
 * draws count, since the projector may stop before the end of the list. */
static int between_ball_lights(const BetweenStep *step, unsigned view, unsigned *mask)
{
    *mask = 0;
    const PcBallLight *player = NULL;
    for (unsigned i=0; i<PC_BALL_LIGHTS; ++i) {
        const BetweenBall *b = &step->ball[view][PC_BALL_CAST+i];
        if (b->bad) return 0;
        if (!b->count) continue;
        const PcBallLight *light = &b->pose.light;
        if (i >= (light->count ? light->count : 1)) return 0;
        if (player && (player->actor != light->actor || player->tracks != light->tracks ||
                       player->count != light->count || !between_same_point(player->player, light->player))) return 0;
        player = light;
        *mask |= 1u << i;
    }
    return 1;
}

static int between_ball_casts(const BetweenStep *old, const BetweenStep *now, unsigned view,
                              unsigned previous[PC_BALL_GROUPS])
{
    unsigned from, to, used = 0;
    if (!between_ball_lights(old,view,&from) || !between_ball_lights(now,view,&to) ||
        !from || !to || old->ball[view][PC_BALL_SHADOW].count || old->ball[view][PC_BALL_SHADOW].bad) return 0;
    for (; to; to &= to-1u) {
        const unsigned group = PC_BALL_CAST + (unsigned)__builtin_ctz(to);
        const PcBallLight *b = &now->ball[view][group].pose.light;
        unsigned match = 0;
        for (unsigned bits=from; bits; bits &= bits-1u) {
            const unsigned i = (unsigned)__builtin_ctz(bits);
            const PcBallLight *a = &old->ball[view][PC_BALL_CAST+i].pose.light;
            if (between_light_source(a,b)) match |= 1u << i;
        }
        if (!match || (match & (match-1u)) || (match & used)) return 0;
        used |= match;
        previous[group] = PC_BALL_CAST + (unsigned)__builtin_ctz(match);
        if (!between_ball_project(old,now,view,previous[group],group,NULL)) return 0;
    }
    return used == from;
}

static int between_ball_pair(const BetweenStep *old, BetweenStep *now, unsigned view)
{
    const BetweenBall *shade = &now->ball[view][PC_BALL_SHADOW];
    const int projected = shade->bad || shade->count;
    unsigned previous[PC_BALL_GROUPS] = { PC_BALL_VISIBLE, PC_BALL_SHADOW };
    int trail = 0, cast = 0;
    for (unsigned i=PC_BALL_CAST; i<PC_BALL_TRAIL; ++i)
        cast |= now->ball[view][i].bad || now->ball[view][i].count;
    for (unsigned i = PC_BALL_TRAIL; i < PC_BALL_GROUPS; ++i)
        trail |= now->ball[view][i].bad || now->ball[view][i].count;
    if (!between_ball_project(old, now, view, PC_BALL_VISIBLE, PC_BALL_VISIBLE, NULL) ||
        (cast && (projected || !between_ball_casts(old,now,view,previous))) ||
        (projected && !between_ball_project(old, now, view, PC_BALL_SHADOW, PC_BALL_SHADOW, NULL)) ||
        (trail && !between_trail_project(old, now, view, previous))) {
        mid.ball_shadow_kept += projected || cast;
        mid.ball_trail_kept += trail;
        return 0;
    }
    /* Commit the visible movement, projected shadow and trail together. */
    mid.ball_shadows += projected || cast;
    mid.ball_trails += trail;
    const unsigned groups = trail ? PC_BALL_GROUPS : PC_BALL_TRAIL;
    for (unsigned group = 0; group < groups; ++group) {
        const BetweenBall *a = &old->ball[view][previous[group]], *b = &now->ball[view][group];
        for (unsigned i = 0; i < b->count; ++i)
            now->draw[b->first + i].pair = (uint16_t)(a->first + i);
    }
    return 1;
}

/* Many draws look the same: spectators share a few bodies. When one leaves the
 * view the others are paired with their neighbors, and would be drawn between
 * two seats. So a pair must also be near each other, and no older draw serves
 * twice. First the pairs in order that are near, then for the rest the nearest
 * equal draw that is left. Only a player can move further. A draw without a
 * pair follows the camera.
 *
 * A player is one body: its parts, what it carries and all of its shadow. If
 * any of these draws has no pair, none of them keeps one, and the player stands
 * where the new step has it. */
static int between_settle(const BetweenStep *old, BetweenStep *now, BetweenSearch *search)
{
    enum { BUCKETS = 256 };
    static struct { uint16_t draw, first; int reachable; } wanted[BT_DRAWS];
    static uint16_t next[BT_DRAWS];
    static uint8_t taken[BT_DRAWS];    /* ownership is local to this search, even if it stops early */
    uint16_t head[BUCKETS];
    unsigned n = 0, visits = 0, again = 0, lone = 0;
    memset(taken, 0, old->n);
    for (uint32_t i = 0; i < now->n; ++i) {
        BetweenDraw *d = &now->draw[i];
        double m[4][4];
        if (!(i & 127u) && !between_search_room(search)) return 0;
        if (d->pair == BT_NONE) continue;
        if (d->ball || old->draw[d->pair].ball || (mid.still & (1u << d->view))) {
            d->pair = BT_NONE;
            continue;
        }
        between_matrix(now, d, m);
        if (between_deep(m)) {
            const double distance_cm = between_moved(old, &old->draw[d->pair], now, d);
            if (!(distance_cm <= BT_NEAR)) {
                wanted[n].draw = (uint16_t)i;
                wanted[n].first = d->pair;
                wanted[n++].reachable = d->actor && distance_cm <= BT_FAR;
                d->pair = BT_NONE;
                continue;
            }
        }
        taken[d->pair] = 1;
    }
    /* Only free draws can be offered again. Insert from the end so that at
     * equal distance the first draw in the original order still wins. */
    if (n) {
        memset(head, 0xff, sizeof head);
        for (uint32_t j = old->n; j-- > 0; ) {
            if (taken[j] || old->draw[j].ball) continue;
            const unsigned bucket = old->draw[j].key % BUCKETS;
            next[j] = head[bucket];
            head[bucket] = (uint16_t)j;
        }
    }
    for (unsigned w = 0; w < n; ++w) {
        const uint16_t i = wanted[w].draw;
        BetweenDraw *d = &now->draw[i];
        double best = BT_NEAR;
        uint16_t *winner = NULL;
        for (uint16_t *link = &head[d->key % BUCKETS]; *link != BT_NONE; link = &next[*link]) {
            if (!(visits++ & 127u) && !between_search_room(search)) return 0;
            const uint16_t j = *link;
            if (j == wanted[w].first || old->draw[j].key != d->key) continue;
            const double distance_cm = between_moved(old, &old->draw[j], now, d);
            if (distance_cm < best) {
                best = distance_cm;
                winner = link;
                if (best == 0) break;
            }
        }
        if (!winner) continue;
        d->pair = *winner;
        *winner = next[d->pair];
        taken[d->pair] = 1;
        ++again;
    }
    for (unsigned w = 0; w < n; ++w) {
        const uint16_t i = wanted[w].draw;
        BetweenDraw *d = &now->draw[i];
        if (d->pair != BT_NONE) continue;
        if (wanted[w].reachable && !taken[wanted[w].first]) {
            d->pair = wanted[w].first;
            taken[d->pair] = 1;
        } else ++lone;
    }
    if (!between_subjects(old, now, search)) return 0;
    for (uint32_t views = now->ball_views; views; views &= views - 1u) {
        if (!between_search_room(search)) return 0;
        if (between_ball_pair(old, now, (unsigned)__builtin_ctz(views))) ++mid.ball_pairs;
        else ++mid.ball_kept;
    }
    mid.again += again;
    mid.lone += lone;
    return 1;
}

/* The palette lies on both sides of the viewport. Write each output
 * row once. The colour pass replaces the projection right afterwards,
 * whereas the shadow pass keeps the new light's projection. */
static inline void between_bone_span(float (*restrict out)[4], const float (*now)[4],
                                     const float (*old)[4], unsigned rows)
{
#if defined(__GNUC__) || defined(__clang__)
    /* One vector per row. Vectorizing across rows would gather each
     * column separately and transpose it again on the way out. */
    typedef float Row __attribute__((vector_size(16)));
    for (unsigned r=0; r<rows; ++r) {
        Row x, y;
        memcpy(&x, now[r], sizeof x);
        memcpy(&y, old[r], sizeof y);
        const Row half = 0.5f * (x + y);
        memcpy(out[r], &half, sizeof half);
    }
#else
    for (unsigned r=0; r<rows; ++r) for (unsigned c=0; c<4; ++c)
        out[r][c] = 0.5f * (now[r][c] + old[r][c]);
#endif
}

static void between_bones(const BetweenDraw *d, const float (*now)[4], const float (*old)[4], int light)
{
    const unsigned base = d->base;    /* 96 or 97 */
    const unsigned tail = light ? base : base + 4;
    between_bone_span(mid.out, now, old, 58);
    memcpy(mid.out+58, now+58, 2*sizeof *now);
    between_bone_span(mid.out+60, now+60, old+60, base-60);
    memcpy(mid.out+tail, now+tail, (NV2A_VSH_CONSTANTS-tail)*sizeof *now);
}

/* What a player carries, as the racket, has a second matrix behind the first:
 * from the mesh to the world, where it meets the light. */
static int between_world(const float (*bank)[4], unsigned first)
{
    for (unsigned r = first; r < first + 3; ++r) {
        const float size = bank[r][0] * bank[r][0] + bank[r][1] * bank[r][1] + bank[r][2] * bank[r][2];
        if (bank[r][3] != 0 || !(size > 0.04f && size < 25.0f)) return 0;
    }
    return bank[first + 3][3] == 1.0f && isfinite(bank[first + 3][0]) &&
           isfinite(bank[first + 3][1]) && isfinite(bank[first + 3][2]);
}

/* A hand moves in the world and is then projected by the halfway camera.
 * Do the same for the racket if the body's camera and the object's world
 * transform reproduce both original projections. Otherwise keep the
 * midpoint of the two composed matrices already in m. */
static void between_carried(const BetweenDraw *d, const BetweenDraw *a, const double b[4][4], double m[4][4])
{
    const BetweenStep *old = mid.step[0], *now = mid.step[1];
    const uint16_t ref = mid.subject[d->subject].body;
    if (!ref || ref == BT_NONE) return;
    const BetweenDraw *body = &now->draw[ref - 1];
    double p[4][4], q[4][4], x[4][4], y[4][4], original[4][4], camera[4][4];
    between_matrix(old, &old->draw[body->pair], p);
    between_matrix(now, body, q);
    between_matrix(old, a, original);
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        x[r][c] = old->bank[a->bank][a->base + 4u + c][r];
        y[r][c] = now->bank[d->bank][d->base + 4u + c][r];
        camera[r][c] = 2 * mid.half[d->view][r][c] - (r == c);
    }
    if (!between_same(camera, q, p) || !between_same(p, x, original) || !between_same(q, y, b)) return;
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        p[r][c] = 0.5 * (p[r][c] + q[r][c]);
        x[r][c] = 0.5 * (x[r][c] + y[r][c]);
    }
    between_multiply(p, x, m);
}

/* All materials use the same halfway object. The skinned body supplies
 * the halfway camera or ground projection. A shadow map uses the new
 * light, as does the court that samples it. */
static void between_turned(const BetweenDraw *d)
{
    const BetweenSubject *s = &mid.subject[d->subject];
    const BetweenDraw *base = &mid.step[1]->draw[between_projector(s, d) - 1];
    double p[4][4], q[4][4], clip[4][4];
    between_matrix(mid.step[1], base, q);
    if (!d->shadow) {
        between_matrix(mid.step[0], &mid.step[0]->draw[base->pair], p);
        for (unsigned r = 0; r < 4; ++r)
            for (unsigned c = 0; c < 4; ++c) q[r][c] = 0.5 * (p[r][c] + q[r][c]);
    }
    between_multiply(q, s->object, clip);
    for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) {
        *(d->dots ? &mid.out[d->base + r][c] : &mid.out[d->base + c][r]) = (float)clip[r][c];
        if (!d->shadow && !d->projected && !d->dots)
            mid.out[d->base + 4 + c][r] = (float)s->object[r][c];
    }
}

/* A draw into a shadow map: the player halfway, under the light of the new
 * step. The draws that sample the map keep that light too. */
static int between_cast(const BetweenDraw *d, const BetweenDraw *a, const double b[4][4], const float **rows)
{
    const BetweenStep *old = mid.step[0], *now = mid.step[1];
    if (!a || !d->actor || !d->subject || !d->shadow || !a->shadow || between_deep(b)) return 0;
    mid.last_how = 0;
    if (d->kind == IP_SKINNED) between_bones(d, now->bank[d->bank], old->bank[a->bank], 1);
    else {
        memcpy(mid.out, now->bank[d->bank], sizeof mid.out);
        if (mid.subject[d->subject].turning) between_turned(d);
        else {
            double x[4][4], half[4][4];
            between_matrix(old, a, x);
            between_multiply(mid.subject[d->subject].relight, x, half);
            for (unsigned r = 0; r < 4; ++r)
                for (unsigned c = 0; c < 4; ++c)
                    *(d->dots ? &mid.out[d->base + r][c] : &mid.out[d->base + c][r]) = (float)(0.5 * (half[r][c] + b[r][c]));
        }
    }
    *rows = mid.out[0];
    ++mid.cast;
    return 1;
}

static int between_bank(uint32_t id, int light, const float **rows)
{
    const BetweenStep *old = mid.step[0], *now = mid.step[1];
    if (!id || id > now->n || now->pose_only) return 0;
    const BetweenDraw *d = &now->draw[id - 1];
    if (d->kind == IP_SKINNED && (d->base < 60 || d->base + 4 > NV2A_VSH_CONSTANTS)) return 0;
    const BetweenDraw *a = d->pair == BT_NONE ? NULL : &old->draw[d->pair];
    /* A rejected group might contain a program without a replay id.
     * Its other materials must also keep the original projection. */
    if (d->ball && !a) return 0;
    double b[4][4], m[4][4];
    between_matrix(now, d, b);
    if (light) return between_cast(d, a, b, rows);
    /* Flat text: equal letters pair with their neighbour when a line changes. */
    if (d->shadow || !between_deep(b) || mid.still & (1u << d->view)) return 0;
    if (d->ball) {
        const unsigned group = d->ball - 1u;
        const PcReplayBall *was = &old->ball[d->view][a->ball - 1u].pose, *is = &now->ball[d->view][group].pose;
        mid.last_how = 0;
        memcpy(mid.out, now->bank[d->bank], sizeof mid.out);
        /* Some programs also use the world for lighting. Change it only
         * where both sets of constants are exactly the observed model. */
        if (!d->dots && !memcmp(mid.out[d->base + 4], is->world, sizeof is->world) &&
            !memcmp(old->bank[a->bank][a->base + 4], was->world, sizeof was->world))
            for (unsigned c = 0; c < 3; ++c)
                mid.out[d->base + 7][c] = (float)mid.ball_centre[d->view][group][c];
        for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c)
            *(d->dots ? &mid.out[d->base + r][c] : &mid.out[d->base + c][r]) = (float)mid.ball_clip[d->view][group][r][c];
        *rows = mid.out[0];
        ++mid.ball_draws;
        ++mid.own;
        return 1;
    }
    /* Even with identical banks a carried object can also move its world matrix. */
    enum { BT_CAMERA = 1, BT_RIGID, BT_CARRIED, BT_SKINNED, BT_TURNED };
    const uint8_t how = !a ? BT_CAMERA : d->kind == IP_SKINNED ? BT_SKINNED :
                        d->subject && mid.subject[d->subject].turning ? BT_TURNED :
                        d->actor && !d->dots && !d->projected ? BT_CARRIED : BT_RIGID;
    ++*(a ? &mid.own : &mid.camera);
    *rows = mid.out[0];
    if (mid.last_how == how && mid.last_bank == d->bank && mid.last_base == d->base && mid.last_dots == d->dots &&
        (how != BT_TURNED || mid.last_projection == d->projected) &&
        ((how != BT_CARRIED && how != BT_TURNED) || mid.last_subject == d->subject) &&
        mid.last_view == d->view && (!a || (mid.last_pair_bank == a->bank && mid.last_pair_base == a->base &&
                                           mid.last_pair_dots == a->dots))) return 2;
    mid.last_how = how;
    mid.last_subject = d->subject;
    mid.last_projection = d->projected;
    mid.last_bank = d->bank;
    mid.last_base = d->base;
    mid.last_dots = d->dots;
    mid.last_view = d->view;
    if (a) {
        mid.last_pair_bank = a->bank;
        mid.last_pair_base = a->base;
        mid.last_pair_dots = a->dots;
        if (how == BT_TURNED) {
            memcpy(mid.out, now->bank[d->bank], sizeof mid.out);
            between_turned(d);
            return 1;
        }
        between_matrix(old, a, m);
        for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) m[r][c] = 0.5 * (m[r][c] + b[r][c]);
    } else between_multiply(mid.half[d->view], b, m);
    if (how == BT_SKINNED) between_bones(d, now->bank[d->bank], old->bank[a->bank], 0);
    else memcpy(mid.out, now->bank[d->bank], sizeof mid.out);
    if (how == BT_CARRIED && between_world(mid.out, d->base + 4u) && between_world(old->bank[a->bank], a->base + 4u)) {
        between_carried(d, a, b, m);
        for (unsigned r = 4; r < 8; ++r)
            for (unsigned c = 0; c < 4; ++c)
                mid.out[d->base + r][c] = (float)(0.5 * ((double)mid.out[d->base + r][c] + old->bank[a->bank][a->base + r][c]));
    }
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            *(d->dots ? &mid.out[d->base + r][c] : &mid.out[d->base + c][r]) = (float)m[r][c];
    return 1;
}

static const char *between_passage(uint32_t phase, uint32_t sequence)
{
    if (phase == PC_TAG_PHASE_LOAD) return "training-load";
    if (phase == PC_TAG_PHASE_INPUT_WAIT) return "training-wait";
    if (between_training && phase == PC_TAG_PHASE_REACTION) return "training-result";
    return phase == PC_TAG_PHASE_INTRO ? "pan" : phase == PC_TAG_PHASE_REPLAY ? "replay" :
           sequence == 1 ? "walk-on" : "scene";
}

static uint32_t between_us(uint64_t sum, uint32_t n) { return n ? (uint32_t)(sum / n / 1000) : 0; }

/* One line for each passage. steps = shown + limit + other. */
static void between_line(void)
{
    if (mid.steps) {
        fprintf(stderr, "[BETWEEN] %s sequence=%u steps=%u attempted=%u shown=%u limit=%u (%s) other=%u (%s) "
                "overran=%u delayed=%u clock=%u own=%u camera=%u (again=%u lone=%u players=%u) redone=%u shadow=%u "
                "mean_us cpu=%u gpu=%u+%u max_us total=%u present=%u after_slot=%u made=%u kept=%u left_out=%u backlog=%u "
                "estimates=%u metadata_only=%u ball_pairs=%u ball_kept=%u ball_draws=%u"
                " ball_shadows=%u ball_shadow_kept=%u ball_trails=%u ball_trail_kept=%u displaced=%u"
                " timed=%u searches=%u search_us=%u recordings=%u record_us=%u"
                " shortfalls=%u short_us=%u fence_timeouts=%u\n",
                between_passage(mid.phase, mid.sequence), mid.sequence, mid.steps, mid.attempted,
                mid.shown, mid.limited, mid.limit_why ? mid.limit_why : "none", mid.other,
                mid.why ? mid.why : "none", mid.overran, mid.delayed, mid.clock, mid.own, mid.camera, mid.again, mid.lone,
                mid.stiff, mid.redone, mid.cast,
                between_us(mid.cpu_sum, mid.timed), between_us(mid.title_sum, mid.timed),
                between_us(mid.second_sum, mid.timed), mid.most_us, mid.present_us, mid.after_us,
                mid.made, mid.held_back, mid.left_out, mid.backlog, mid.estimates, mid.metadata_steps,
                mid.ball_pairs, mid.ball_kept, mid.ball_draws, mid.ball_shadows, mid.ball_shadow_kept,
                mid.ball_trails, mid.ball_trail_kept, mid.displaced, mid.timed,
                mid.work.searched, between_us(mid.work.search_ns, mid.work.searched),
                mid.work.recorded, between_us(mid.work.record_ns, mid.work.recorded),
                mid.work.short_count, between_us(mid.work.short_ns, mid.work.short_count), mid.work.timeouts);
    }
    mid.steps = mid.attempted = mid.shown = mid.limited = mid.other = mid.overran = mid.redone = mid.again = mid.lone = 0;
    mid.own = mid.camera = mid.timed = mid.most_us = mid.present_us = mid.failed = mid.empty = 0;
    mid.cast = mid.delayed = mid.stiff = mid.after_us = mid.clock = mid.backlog = mid.estimates = mid.displaced = 0;
    mid.made = mid.held_back = mid.left_out = mid.metadata_steps = 0;
    mid.ball_pairs = mid.ball_kept = mid.ball_draws = 0;
    mid.ball_shadows = mid.ball_shadow_kept = 0;
    mid.ball_trails = mid.ball_trail_kept = 0;
    mid.cpu_sum = mid.title_sum = mid.second_sum = 0;
    memset(&mid.work, 0, sizeof mid.work);
    mid.why = mid.limit_why = NULL;
}

static void between_time(BetweenTimes *t, uint64_t ns) { t->ns[t->n++ % BT_TIMES] = ns; }

/* The longest of the last ones. */
static uint64_t between_expect(const BetweenTimes *t, uint64_t unknown)
{
    const unsigned n = t->n < BT_TIMES ? t->n : BT_TIMES;
    uint64_t most = 0;
    for (unsigned i = 0; i < n; ++i) if (t->ns[i] > most) most = t->ns[i];
    return n < 2 && most < unknown ? unknown : most;
}

/* An expectation that stops the next picture could never be measured again:
 * each time it does, its longest one is forgotten. */
static void between_forget(BetweenTimes *t, uint64_t floor_ns)
{
    const unsigned n = t->n < BT_TIMES ? t->n : BT_TIMES;
    unsigned most = 0;
    for (unsigned i = 1; i < n; ++i) if (t->ns[i] > t->ns[most]) most = i;
    if (n && t->ns[most] > floor_ns) {
        const uint64_t half = t->ns[most] / 2;
        t->ns[most] = half > floor_ns ? half : floor_ns;
    }
}

static BetweenCosts *between_costs(void) { return &mid.costs[mid.phase == PC_TAG_PHASE_REPLAY]; }

/* What the second picture takes on the GPU while none was measured. As long as
 * the title's, but one that is never tried for that is never measured. */
static uint64_t between_unknown(uint64_t title) { return title >> between_costs()->guess; }

static void between_limit(const char *why)
{
    ++mid.limited;
    mid.limit_why = why;
}

/* An attempt without a picture shown in time. The first one only costs its
 * own step. A machine that keeps failing is asked less and less. */
static void between_failed(const char *why)
{
    between_limit(why);
    between_pause_failed(&mid.plan.pause, BT_PAUSE);
}

/* A host delay, an independent display miss or a change of the clock.
 * between_plan_delayed decides how long to leave the originals alone. */
static void between_late(BetweenCause cause, uint64_t by, uint32_t phase, uint32_t sequence)
{
    static const char *const why[] = { "", "the attempt ended after the slot", "its work was waited for",
                                       "the window got it too late", "", "never shown", "a refresh late on the display" };
    const char *passage = between_passage(phase, sequence);
    const unsigned long long us = (unsigned long long)by / 1000;
    if (cause == BETWEEN_IN_TIME) return;
    if (phase != mid.phase || sequence != mid.sequence) {
        fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu cause=%s, after its end\n", passage, sequence, us,
                cause == BETWEEN_CLOCK ? "clock" : why[cause]);
        return;
    }
    const int ended = mid.plan.ended;
    between_plan_delayed(&mid.plan, cause, phase == PC_TAG_PHASE_REPLAY ? BT_FORGIVEN : 1, BT_CALM);
    if (cause != BETWEEN_MISSED) mid.recovery = (BetweenRecovery){ .blocked = 1 };
    else if (!ended && mid.plan.ended && !mid.recovery.blocked)
        mid.recovery.refused = mid.output; /* the flip's output, even if the host just moved */
    if (cause == BETWEEN_CLOCK) {
        ++mid.clock;
        mid.usual.n = mid.draining = 0; /* that was with the old clock */
        fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu cause=clock (the display clock moved, nothing of the "
                "picture in between was at work): %u steps left out\n", passage, sequence, us, (unsigned)BT_CALM);
        return;
    }
    ++mid.delayed;
    if (cause == BETWEEN_OVERRAN) ++mid.overran;
    if (!mid.plan.ended)
        fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu cause=between (%s): %u steps left out\n", passage,
                sequence, us, why[cause], (unsigned)BT_CALM);
    else if (!ended) fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu cause=between (%s): only the title's "
                             "pictures %s\n", passage, sequence, us, why[cause],
                             mid.recovery.refused ? "on this output" : "until its end");
}

/* Times, pending observations and learned lead belong to one display only.
 * A known host delay still counts when its display evidence goes away. */
static void between_display(void)
{
    const uint64_t display = pc_vk_display_generation();
    if (mid.display == display) return;
    mid.display = display;
    for (unsigned i = 0; i < 8; ++i) {
        if (mid.watch[i].id && mid.watch[i].doubted)
            between_late(BETWEEN_PRESENT, mid.watch[i].by, mid.watch[i].phase, mid.watch[i].sequence);
        mid.watch[i].id = 0;
    }
    mid.usual.n = mid.watched = mid.draining = 0;
    mid.present.n = mid.estimate.n = 0;
    mid.output = pc_vk_display_output();
    if (mid.resumed_on && mid.output != mid.resumed_on) {
        if (!mid.plan.ended)
            fprintf(stderr, "[BETWEEN] %s sequence=%u left the confirmed output, only the title's pictures until its end\n",
                    between_passage(mid.phase, mid.sequence), mid.sequence);
        mid.plan.ended = 1;
        mid.resumed_on = 0;
    }
    mid.recovery.n = 0;
    mid.recovery.active = mid.plan.ended && mid.recovery.refused && mid.output && mid.output != mid.recovery.refused;
    /* mid.later still belongs to the original already retained. Its due time
     * cannot also be the basis for a new extra picture on this display. */
    between_hold_reset_timing(&mid.hold);
}

/* Only whole, consecutive originals with their own slots count. A resize,
 * an expired query or a regular stream one refresh behind is no evidence. */
static void between_recover(uint64_t id, uint32_t update, uint64_t flip, int64_t after)
{
    BetweenRecovery *r = &mid.recovery;
    if (!update || after < 0 || after >= BT_REFRESH || between_doubt() || pc_vk_between_off()) {
        r->n = 0;
        return;
    }
    if (r->n && (id != r->id + 1 || update != r->update + 1 ||
                 flip < r->flip + 2 * BT_REFRESH - BT_MARGIN || flip > r->flip + 2 * BT_REFRESH + BT_MARGIN))
        r->n = 0;
    r->id = id;
    r->update = update;
    r->flip = flip;
    if (++r->n < BT_CALM) return;
    uint64_t next, period;
    if (!pc_vk_next_refresh(flip, &next, &period) || period < BT_REFRESH - 50000 || period > BT_REFRESH + 50000 ||
        mid.display != pc_vk_display_generation()) {
        r->n = 0;
        return;
    }
    /* Keep the previous strikes, backoff and replay hold. The next miss
     * ends the passage even if the window moves again. */
    mid.plan.ended = mid.plan.calm = 0;
    mid.resumed_on = mid.output;
    *r = (BetweenRecovery){ .blocked = 1 };
    fprintf(stderr, "[BETWEEN] %s sequence=%u resumed after %u confirmed originals on another output\n",
            between_passage(mid.phase, mid.sequence), mid.sequence, (unsigned)BT_CALM);
}

/* What the display did with the pictures before. One that the window got late
 * and that was shown at its refresh all the same was not delayed, and one that
 * it got in time can have been. `next`: another picture has come since. */
static void between_watch(int next)
{
    between_display();
    for (unsigned i = mid.watched > 8 ? mid.watched - 8 : 0; i < mid.watched; ++i) {
        uint64_t flip = 0;
        const unsigned at = i % 8;
        if (!mid.watch[at].id) continue;
        const uint64_t by = mid.watch[at].by;
        const int doubted = mid.watch[at].doubted;
        if (mid.watch[at].phase != mid.phase || mid.watch[at].sequence != mid.sequence) {
            mid.watch[at].id = 0;       /* what is usual has begun anew */
            if (doubted) between_late(BETWEEN_PRESENT, by, mid.watch[at].phase, mid.watch[at].sequence);
            continue;
        }
        mid.watch[at].age += next != 0;
        const int known = pc_vk_title_shown(mid.watch[at].id, &flip);
        if (known == PC_VK_TITLE_REPLACED) {
            /* drawn describes the preceding intermediate. The next one
             * displaced this original, which has no flip time to learn. */
            mid.watch[at].id = 0;
            ++mid.displaced;
            mid.recovery = (BetweenRecovery){ .blocked = 1 };
            if (doubted) between_late(BETWEEN_PRESENT, by, mid.phase, mid.sequence);
            else {
                ++mid.delayed;
                if (i < mid.draining) ++mid.backlog;
                else {
                    mid.draining = mid.watched;
                    between_plan_delayed(&mid.plan, BETWEEN_MISSED,
                                         mid.phase == PC_TAG_PHASE_REPLAY ? BT_FORGIVEN : 1, BT_CALM);
                }
            }
            continue;
        }
        const int64_t after = (int64_t)(flip - mid.watch[at].slot);
        const BetweenSeen seen = between_seen(&mid.usual, doubted, mid.watch[at].age, known, after, BT_REFRESH);
        if (seen == WATCH_WAIT) continue;
        if (mid.recovery.active) {
            const int certain = known == 1 && seen == WATCH_FINE && after >= 0 && (uint64_t)after >= by;
            between_recover(mid.watch[at].id, certain ? mid.watch[at].update : 0, flip, after);
        }
        mid.watch[at].id = 0;
        if (seen == WATCH_FINE && known > 0) mid.draining = 0;
        if (seen == WATCH_LATE) between_late(BETWEEN_PRESENT, by, mid.phase, mid.sequence);
        else if (seen == WATCH_MISSED && mid.watch[at].drawn) {
            const uint64_t late = (uint64_t)(after - between_usual(&mid.usual));
            const uint64_t left = mid.watch[at].left;
            /* The display can report a miss after another original has been
             * queued. Count both images, but give the queue its one pause to
             * drain before judging a new attempt. A host delay never joins it. */
            if (i < mid.draining) {
                ++mid.delayed;
                ++mid.backlog;
                fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu cause=backlog (already queued)\n",
                        between_passage(mid.phase, mid.sequence), mid.sequence, (unsigned long long)late / 1000);
            } else if (mid.phase == PC_TAG_PHASE_REPLAY && between_hold_move(&mid.hold, left)) {
                fprintf(stderr, "[BETWEEN] replay sequence=%u uneven: handed over %llu us before the refresh, from now on at least %llu\n",
                        mid.sequence, (unsigned long long)left / 1000, (unsigned long long)mid.hold.before / 1000);
                mid.usual.n = mid.draining = 0;
            } else {
                mid.draining = mid.watched;
                between_late(BETWEEN_MISSED, late, mid.phase, mid.sequence);
            }
        } else if (doubted)
            fprintf(stderr, "[BETWEEN] %s sequence=%u late_us=%llu, but on the display at its refresh: not delayed\n",
                    between_passage(mid.phase, mid.sequence), mid.sequence, (unsigned long long)by / 1000);
    }
}

/* The window has just got the title's picture, at once or as late as it was to. */
static void between_judge(uint64_t queued)
{
    BetweenTurn *t = &mid.turn.at;
    t->presented = queued == PC_VK_NS_UNKNOWN ? pc_commands_now() : queued;
    if (mid.turn.phase == PC_TAG_PHASE_REPLAY && queued != PC_VK_NS_UNKNOWN) {
        const uint64_t back = queued > mid.turn.tick ? queued - mid.turn.tick : 0;
        if (!mid.shot.n++ || back < mid.shot.least) mid.shot.least = back;
        if (back > mid.shot.most) mid.shot.most = back;
        mid.shot.kept += t->due != 0;
        if (t->due && queued > t->due + mid.shot.off) mid.shot.off = queued - t->due;
    }
    if (!t->slot || !mid.turn.phase) return;
    const uint64_t at = t->due ? t->due : t->slot, after = t->presented > at ? t->presented - at : 0;
    /* t->slot is the tick itself, so what the clock did is seen by when it was expected. */
    const uint64_t expected = mid.turn.expected && mid.turn.expected < t->slot ? mid.turn.expected : t->slot;
    const int concerned = mid.turn.tried || t->due;
    BetweenCause cause = concerned ? between_cause(t, BT_LATE, BT_MARGIN) : BETWEEN_IN_TIME;
    if (concerned && cause == BETWEEN_IN_TIME && t->slot > expected + BT_MARGIN) cause = BETWEEN_CLOCK;
    if (t->due && mid.turn.even && cause == BETWEEN_CLOCK) cause = BETWEEN_IN_TIME;     /* it was not handed over at the tick */
    if (mid.turn.tried && after / 1000 > mid.after_us) mid.after_us = (uint32_t)(after / 1000);
    if (cause == BETWEEN_IN_TIME || cause == BETWEEN_PRESENT) {
        between_display();
        if (mid.turn.display != mid.display) {
            if (cause == BETWEEN_PRESENT) between_late(cause, after, mid.turn.phase, mid.turn.sequence);
            return;
        }
        const unsigned i = mid.watched++ % 8;
        if (mid.watch[i].id && mid.watch[i].doubted)
            between_late(BETWEEN_PRESENT, mid.watch[i].by, mid.watch[i].phase, mid.watch[i].sequence);
        mid.watch[i].id = mid.turn.id;
        mid.watch[i].slot = at;
        mid.watch[i].by = after;
        mid.watch[i].left = mid.turn.left;
        mid.watch[i].phase = mid.turn.phase;
        mid.watch[i].sequence = mid.turn.sequence;
        mid.watch[i].age = 0;
        mid.watch[i].doubted = cause == BETWEEN_PRESENT;
        mid.watch[i].drawn = t->drawn;
        mid.watch[i].update = !concerned && queued != PC_VK_NS_UNKNOWN && queued >= at && after <= BT_LATE &&
                              t->released <= at + BT_MARGIN ? mid.turn.update : 0;
        between_watch(0);               /* at once if the display tells nothing */
    } else between_late(cause, cause == BETWEEN_CLOCK ? t->released - expected : after, mid.turn.phase, mid.turn.sequence);
}

/* What became of the picture that was kept. next: the one that it made way for,
 * or NULL. That is as it should be if the replay is over. */
static void between_outcome(const PcFrameTag *next)
{
    PcVkKept kept;
    mid.later = 0;
    mid.leaving = 0;
    if (!pc_vk_kept_outcome(&kept)) return;
    if (kept.result == PC_VK_QUEUED) {
        between_judge(kept.queued_ns);
        return;
    }
    ++mid.left_out;
    ++mid.shot.left_out;
    const int over = next && (between_interval(next) == 1 || !(next->valid & PC_TAG_HAS_PHASE &&
                              next->phase == PC_TAG_PHASE_REPLAY && next->sequence == mid.turn.sequence));
    if (over && between_replays && between_interval(next) == 1 && kept.present_id &&
        mid.turn.phase == PC_TAG_PHASE_REPLAY && mid.turn.id == kept.present_id && !between_suspended())
        mid.home = (BetweenReturn){ .id = kept.present_id, .display = mid.turn.display, .sequence = mid.turn.sequence };
    fprintf(stderr, "[BETWEEN] replay sequence=%u picture %llu left out: %s\n", mid.turn.sequence,
            (unsigned long long)kept.present_id, over ? "what follows the replay had its turn" :
            next ? "the next one had its turn" : "the window refused it");
    if (!over) between_late(BETWEEN_LOST, BT_REFRESH, mid.turn.phase, mid.turn.sequence);
}

/* A known single-refresh successor wins immediately. On a change of phase
 * leave any other decision to the stall, where its actual slot is known. */
static void between_successor(const PcFrameTag *tag)
{
    if (between_interval(tag) == 1) {
        pc_vk_drop_later();
        between_outcome(tag);
    } else if ((tag->valid & PC_TAG_HAS_PHASE) && tag->phase != PC_TAG_PHASE_UNKNOWN &&
               tag->phase != PC_TAG_PHASE_REPLAY) mid.leaving = 1;
}

/* TOPSPIN_INTERP_PHASE_US: this hand-over is late. */
static void between_test_late(void)
{
    if (between_test.late) nv2a_flip_rest(between_test.handed++ * UINT64_C(104729000) % between_test.late);
}

/* The title's picture that is kept, when its time has come. Asked at every
 * draw, between commands, in the waits for them and in all other waits. */
static void between_later(int now)
{
    if (!mid.later) return;
    if (!now && staged.present_id && staged.present_id != mid.turn.id && between_interval(&staged))
        between_successor(&staged);
    if (!mid.later || (!now && mid.leaving)) return;
    if (pc_vk_later_due()) {
        if (!now && pc_commands_now() < mid.later) return;
        between_test_late();
        (void)pc_vk_show_later();
    }
    between_outcome(NULL);
}
void nv2a_pb_between_poll(void) { between_later(0); }

/* Until a time, whether the title is let go or not. The one that is kept can be
 * due before. Its fate must be known before handing over the next image. */
static int between_until(uint64_t at, uint64_t display)
{
    for (;;) {
        between_later(0);
        if (between_suspended() || display != pc_vk_display_generation()) return 0;
        const uint64_t now = pc_commands_now();
        /* Only a confirmed problem cancels an already completed draw. A
         * hand-over can still make its refresh while feedback is pending.
         * Give that original at least half a refresh of its own. */
        if (!mid.later && mid.turn.at.due && between_hold_yields(mid.turn.at.presented, at, 2)) return 0;
        if (now >= at || mid.flip.released) return !mid.later;
        const uint64_t next = mid.later > now && mid.later < at ? mid.later : at;
        if (nv2a_flip_stalled()) (void)nv2a_flip_wait_until(next);
        else nv2a_flip_rest(next - now);
    }
}

static PcFlipSlot between_turn;         /* the slot of the picture that waits, all 0 if that is not known */
static int between_deadline(PcFlipSlot *slot);

/* A poll or a late wake can put the original much closer to the next one
 * than its scheduled turn suggests. Decide with the actual hand-over time. */
static int between_has_room(const PcFrameTag *tag)
{
    const uint64_t now = pc_commands_now();
    if (!nv2a_flip_stalled() || between_turn.released) return 0;
    if (!between_turn.due && now > mid.later + HOLD_REFRESH / 2) return 0;
    return !between_hold_yields(now > mid.later ? now : mid.later, between_turn.due, between_interval(tag));
}

/* This picture is finished and waits for its slot, but the one before it is
 * still to be shown. This one has its own time: if that is not later the one
 * before is left out. */
static void between_later_wait(const PcFrameTag *tag)
{
    if (!between_use || mid.idle) return;
    between_turn = (PcFlipSlot){0};
    const int known = nv2a_flip_stalled() && between_deadline(&between_turn);
    if (!mid.later) return;
    if (pc_vk_later_due()) {
        int stays = between_has_room(tag);
        if (stays && pc_commands_now() < mid.later) {
            const int left = guest_turn_leave();
            stays = nv2a_flip_wait_until(mid.later);
            guest_turn_return(left);
            if (stays && nv2a_flip_stalled()) {
                const int confirmed = between_deadline(&between_turn);
                stays = (confirmed || !known) && between_has_room(tag);
            } else stays = 0;
        }
        if (!stays) {
            pc_vk_drop_later();
            between_outcome(tag);
            return;
        }
    }
    between_later(1);
}

/* How long after their ticks the pictures of a shot were shown. */
static void between_shot_line(void)
{
    if (between_log && mid.shot.n + mid.shot.left_out)
        fprintf(stderr, "[BETWEEN-SHOT] replay sequence=%u pictures=%u kept=%u left_out=%u behind_us=%llu..%llu "
                "late_us=%llu lead_us=%llu before_refresh_us=%llu moved=%u beat_ns=%llu\n",
                mid.hold.sequence, mid.shot.n, mid.shot.kept, mid.shot.left_out,
                (unsigned long long)mid.shot.least / 1000, (unsigned long long)mid.shot.most / 1000,
                (unsigned long long)mid.shot.off / 1000, (unsigned long long)mid.hold.lead / 1000,
                (unsigned long long)mid.hold.left / 1000, mid.hold.moved, (unsigned long long)mid.hold.beat);
    memset(&mid.shot, 0, sizeof mid.shot);
}

/* The picture was let go. waited: it was the tick, and not at once. Now it is
 * certain when it is to be shown. The clock says which tick that was and when
 * the next one is, both at once. It is judged by that tick: one that came late
 * or was left out by the clock is not the doing of a picture in between. */
static void between_released(const PcFrameTag *tag, int waited)
{
    if (mid.idle) return;
    const uint64_t now = pc_commands_now();
    const int replay = tag->phase == PC_TAG_PHASE_REPLAY && between_identified(tag);
    if (replay) between_display();
    PcFlipSlot gone = mid.flip;
    const uint64_t epoch = mid.slot ? mid.flip.epoch : between_turn.epoch;
    int told = mid.slot && epoch && between_deadline(&gone) && gone.released;
    if (!told) {
        /* A full title handler may have serviced the request. Its clock is
         * useful for pacing originals, never for authorizing an extra image. */
        gone = (PcFlipSlot){ .released = 1 };
        told = between_deadline(&gone) && (!epoch || epoch == gone.epoch);
    }
    /* A blocked present may have spanned a whole tick. The latest clock
     * reading then describes another image. Do not extend this one's budget. */
    const int over = mid.promised && mid.over > mid.promised;
    const uint64_t next = !told ? 0 : over && gone.after > mid.promised ? mid.promised : gone.after;
    uint64_t flip = 0, refresh = 0;
    if (replay && next && between_test.phased) {
        flip = next + between_test.phase;
        refresh = HOLD_REFRESH;
    } else if (replay && next && !pc_vk_next_refresh(next, &flip, &refresh)) refresh = 0;
    const BetweenRelease r = { .replay = replay, .cut = (tag->flags & PC_TAG_DISCONTINUITY) != 0,
                               .wanted = between_replays && !mid.plan.ended,
                               .possible = replay && between_interval(tag) == 2 && pc_vk_can_keep(),
                               .sequence = tag->sequence, .next = next,
                               .flip = flip, .refresh = refresh };
    if (!replay || r.cut || tag->sequence != mid.hold.sequence) between_shot_line();
    /* Retain the normal cadence through temporary pauses. Once the plan
     * has stopped and originals have actually been lost, another refresh
     * of buffering can only cost more originals. Reconsider on a new shot. */
    if (replay && !r.cut && mid.hold.sequence == tag->sequence && mid.plan.ended &&
        mid.shot.left_out && mid.hold.state == HOLD_ON) {
        mid.hold.state = HOLD_REFUSED;
        fprintf(stderr, "[BETWEEN] replay sequence=%u releasing originals immediately after %u losses\n",
                tag->sequence, mid.shot.left_out);
    }
    /* A replay normally has a turn reserved for each intermediate. At a
     * transition there is no previous pose to interpolate. Do not spend a
     * third refresh on the old scene while an original is already available.
     * Work out the next target as usual, but start buffering only when an
     * intermediate has actually taken an original's turn. Once paired, keep
     * the same timing across refusals and camera cuts within the sequence. */
    if (mid.hold.state!=HOLD_ON) mid.priming=replay && r.cut;
    const uint64_t target = between_hold(&mid.hold, &r);
    if (!target || mid.paired) mid.priming=0;
    const uint64_t due = mid.priming ? 0 : target;
    pc_vk_between_keep(due);
    memset(&mid.turn, 0, sizeof mid.turn);
    mid.turn.tick = told ? gone.due : now;
    mid.turn.expected = mid.slot ? mid.slot : between_turn.due;
    mid.turn.even = mid.hold.even;
    mid.turn.left = mid.hold.left;
    mid.turn.display = mid.display;
    if (told && (mid.slot || waited || due || mid.retry_until)) mid.turn.at.slot = gone.due;
    if (mid.slot) {
        mid.turn.tried = 1;
        mid.turn.at.ended = mid.over;
        mid.turn.at.again = mid.held_up;
        mid.turn.at.drawn = mid.drawn;
        if (!mid.turn.at.slot) between_limit("release slot unknown");
        if (over) mid.turn.at.slot = mid.slot;
    } else if (mid.retry_until && told && mid.over > gone.due) {
        /* Release interrupted a publication retry, even though it never
         * produced a slot with which to start drawing. */
        mid.turn.tried = 1;
        mid.turn.at.ended = mid.over;
    }
    mid.turn.at.released = now;
    /* Of the passages, and nothing else. */
    if (tag->valid & PC_TAG_HAS_PHASE && tag->phase == mid.phase && tag->sequence == mid.sequence) {
        mid.turn.phase = tag->phase;
        mid.turn.sequence = tag->sequence;
        const BetweenStep *s = mid.step[0];
        if (mid.recovery.active && waited && !(tag->flags & PC_TAG_DISCONTINUITY) &&
            (s->n || s->metadata_only) && !s->cut && between_endpoint(s, tag) && !pc_vk_between_off())
            mid.turn.update = tag->update;
    }
}

/* The title's picture has been given to the renderer, which keeps it if it was
 * asked to. If it could not, the pictures that follow in this shot are not kept
 * either: one step to the front is less than going back and forth. */
static void between_presented(const PcFrameTag *tag)
{
    if (mid.idle) {
        mid.queued = pc_vk_title_queued_ns();    /* baseline for the next passage */
        return;
    }
    const uint64_t due = pc_vk_later_due(), queued = pc_vk_title_queued_ns();
    mid.turn.id = tag->present_id;
    mid.turn.at.waited = mid.slot && pc_vk_between_delayed() != mid.waits;
    mid.slot = 0;
    if (due) {
        ++mid.held_back;
        mid.later = mid.turn.at.due = due;
        mid.turn.at.drawn = 1;          /* that it comes later is this file's doing */
        between_later(0);
        return;
    }
    PcVkResult result;
    if (pc_vk_title_result(tag->present_id, &result)) {
        /* between_show has already promoted this pose. Nothing following
         * a missing original may use it, including a newly armed capture.
         * The pending original, if any, was handled above. */
        if (result == PC_VK_SKIPPED || result == PC_VK_FAILED) {
            between_reset_step(mid.step[0]);
            if (mid.recording) between_record(0);
            if (mid.hold.state == HOLD_ON) mid.hold.state = HOLD_REFUSED;
            mid.queued = PC_VK_NS_UNKNOWN;
            return;
        }
        if (result == PC_VK_QUEUED && !mid.priming && mid.hold.state == HOLD_ON) mid.hold.state = HOLD_REFUSED;
    }
    if (queued == mid.queued) return;   /* the host showed another one */
    mid.queued = queued;
    if (!mid.priming && mid.hold.state == HOLD_ON && queued != PC_VK_NS_UNKNOWN) mid.hold.state = HOLD_REFUSED;
    between_judge(queued);
}

/* Follow revisions by identity, including a release during optional work.
 * A missing snapshot never licenses another draw. */
static int between_deadline(PcFlipSlot *slot)
{
    const PcFrameCallbacks *host = pc_frame_callbacks();
    return host->next_flip && host->next_flip(slot);
}

/* The display must still be showing the originals on their first available
 * refresh. Keep a little room for asynchronous feedback, never for a queue
 * that is already a full refresh behind. */
static int between_return_grid(BetweenReturn *h, uint64_t due)
{
    PcVkResult result;
    const uint64_t queued = pc_vk_title_queued_ns(), gpu = pc_vk_recent_gpu_ns();
    uint64_t previous, next, period, step;
    if (!pc_vk_title_result(h->id, &result) || result != PC_VK_QUEUED ||
        !queued || queued == PC_VK_NS_UNKNOWN || queued < h->slot.due || queued >= due ||
        !gpu || gpu > BT_REFRESH / 2 || !pc_vk_next_refresh(queued, &previous, &period) ||
        period < BT_REFRESH - 50000 || period > BT_REFRESH + 50000 ||
        !pc_vk_next_refresh(due, &next, &step) || step != period || next <= due ||
        next - due > BT_LATE || next - due > gpu + BT_MARGIN ||
        next <= previous || next - previous != period) return 0;
    while (h->confirm <= h->id) {
        uint64_t shown = 0;
        const int known = pc_vk_title_shown(h->confirm, &shown);
        if (!known) return h->id - h->confirm < 3;
        const uint64_t target = previous - (h->id - h->confirm) * period;
        if (known != 1 || (shown < target ? target - shown : shown - target) > BT_PRESENT) return 0;
        ++h->confirm;
    }
    return 1;
}

/* An existing stall can hide some of the cost of returning to the court.
 * Never acquire a window image, make another picture, or move the tick here.
 * The first live original repeats the canvas and must go through unchanged. */
static void between_return(const PcFrameTag *tag, uint32_t color)
{
    BetweenReturn *h = &mid.home;
    if (!h->id) return;
    const uint32_t need = PC_TAG_HAS_PRESENT | PC_TAG_HAS_PHASE | PC_TAG_HAS_INTERVAL |
                          PC_TAG_HAS_FLIP | PC_TAG_HAS_UPDATE;
    const int first = !h->count;
    if (!color || (tag->valid & need) != need || tag->phase != PC_TAG_PHASE_LIVE ||
        tag->present_id != h->id + 1 || tag->interval != 1 || !tag->update ||
        (tag->flags & (PC_TAG_MIXED | PC_TAG_INTERMEDIATE)) ||
        (!first && ((tag->flags & PC_TAG_DISCONTINUITY) || tag->update != h->update + 1 || tag->flip != h->flip + 1)) ||
        !between_replays || mid.later || mid.recording || between_suspended() ||
        pc_frame_callbacks()->pan_source != PC_FRAME_PAN_MATCH || h->display != pc_vk_display_generation() ||
        !nv2a_flip_stalled() || !!pgraph_d3d11_between(0) == first) goto stop;
    PcFlipSlot slot = mid.idle ? (PcFlipSlot){0} : between_turn;
    if ((mid.idle && !between_deadline(&slot)) || !slot.epoch || slot.released || !slot.due) goto stop;
    if (first) {
        h->confirm = tag->present_id;
    } else {
        const uint64_t now = pc_commands_now();
        if (slot.epoch != h->slot.epoch || slot.context != h->slot.context || slot.serial != h->slot.serial + 1 ||
            slot.due <= now + BT_GRACE || slot.due > now + BT_REFRESH ||
            !between_return_grid(h, slot.due) || !nv2a_flip_stalled()) goto stop;
        const int left = guest_turn_leave();
        const int sent = pc_vk_live_part(color, slot.due - BT_MARGIN, h->display);
        guest_turn_return(left);
        if (!sent) goto stop;
        const uint64_t end = pc_commands_now();
        if (end - now > h->worst) h->worst = end - now;
        if (h->worst > BT_PRESENT / 2 || end + BT_MARGIN >= slot.due || !nv2a_flip_stalled() ||
            h->count + 1 == BT_SILENT) {
            ++h->count;
            goto stop;
        }
    }
    h->id = tag->present_id;
    h->update = tag->update;
    h->flip = tag->flip;
    h->slot = slot;
    ++h->count;
    return;
stop:
    if (between_log && h->count > 1)
        fprintf(stderr, "[BETWEEN-RETURN] sequence=%u originals_started=%u max_us=%llu\n",
                h->sequence, h->count - 1, (unsigned long long)h->worst / 1000);
    h->id = 0;
}

/* At a tick the timer can have published it while the matching queue serial is
 * still being serviced. A picture that is complete just then has a slot, but it
 * is not known yet. Give that publication a bounded time, interruptible by
 * release of the title. The guest CPU must have been left: it can be needed for
 * that. A missing slot says nothing about the cost of drawing the next pair. */
static int between_deadline_soon(PcFlipSlot *slot)
{
    for (unsigned i = 0; ; ++i) {
        PcFlipSlot next = *slot;
        if (between_deadline(&next)) {
            if (slot->epoch && (next.epoch != slot->epoch || next.context != slot->context ||
                                next.serial != slot->serial)) return 0;
            *slot = next;
            return 1;
        }
        const uint64_t now = pc_commands_now();
        if (!mid.retry_until) mid.retry_until = now + BT_RETRIES * BT_RETRY;
        if (i == BT_RETRIES || now >= mid.retry_until || !nv2a_flip_stalled()) return 0;
        const uint64_t wake = now + BT_RETRY < mid.retry_until ? now + BT_RETRY : mid.retry_until;
        (void)nv2a_flip_wait_until(wake);
    }
}

/* The slot of this attempt as it is by now. */
static int between_known(void) { return between_deadline_soon(&mid.flip); }

static int between_wait_slot(uint64_t due)
{
    if (!nv2a_flip_wait_until(due) || !between_deadline_soon(&mid.flip)) return 0;
    return !mid.flip.released && nv2a_flip_stalled();
}

/* When it would be ready if it was as slow as the slowest of the last ones. The
 * title's picture can be on the GPU already (mid.submitted). */
static uint64_t between_ready_ns(uint64_t now, uint64_t recent, uint64_t *tail)
{
    const BetweenCosts *c = between_costs();
    /* With parts, the tail of a cold recording is unknown. Learn it from
     * actual attempts, never by waiting for a rejected picture's fence. */
    const int early = between_early(mid.phase);
    const uint64_t title = between_expect(&c->title, early ? between_unknown(recent) : recent);
    const uint64_t second = between_expect(&c->second, between_unknown(early ? recent : title));
    if (tail) *tail = early ? second : title + second;
    if (!early) return now + title + second;
    const uint64_t ended = (mid.submitted ? mid.submitted : now) + title;
    return (ended > now ? ended : now) + second;
}

/* The window gets the picture in between. 1 if it took it. */
static int between_give(uint64_t at, uint64_t display)
{
    if (display != pc_vk_display_generation()) {
        pc_vk_between_forget();
        between_limit("display changed");
        return 0;
    }
    const int shown = pgraph_d3d11_between(1);
    const uint64_t took = pc_commands_now() - at;
    if (took / 1000 > mid.present_us) mid.present_us = (uint32_t)(took / 1000);
    if (shown <= 0) {
        /* The host can decline before entering the renderer. Do not let
         * the next title present pick up that intermediate as a pair. */
        pc_vk_between_forget();
        between_failed(shown < 0 ? "the host is busy" : pc_vk_between_refusal());
        return 0;
    }
    if (took && display == pc_vk_display_generation()) {
        between_time(&mid.present, took);
        between_time(&mid.estimate, took);
    }
    ++mid.shown;
    between_pause_shown(&mid.plan.pause);
    return 1;
}

static int between_delivery_fits(uint64_t at, uint64_t slot, uint64_t cost)
{
    return at < slot && slot - at > BT_MARGIN && cost < slot - at - BT_MARGIN;
}

/* Two steps that fit together. The new one is complete and its display slot is
 * known. Everything here must end before that slot. */
static void between_try(const BetweenStep *old, BetweenStep *now)
{
    static const char *const answer[] = { NULL, "title's image was delayed before", "title's image perhaps late",
                                          "pause after failures", "title's images were late just before" };
    const BetweenAnswer plan = between_plan(&mid.plan, between_doubt());
    const char *not_now = plan == PLAN_PAUSE && mid.plan.pause.estimates ? "pause after estimate" : answer[plan];
    if (not_now) {
        between_limit(not_now);
        return;
    }
    const char *off = pc_vk_between_off();
    if (off) {
        between_limit(off);
        return;
    }
    const uint64_t display = mid.display;
    const int replay = now->phase == PC_TAG_PHASE_REPLAY;
    if (replay && (mid.hold.state != HOLD_ON || !mid.hold.due)) {
        between_limit("shown at its own time");
        return;
    }
    if (!mid.recording || now->pose_only) {
        between_limit("draws not recorded");
        return;
    }
    const uint64_t begun = pc_commands_now();
    const uint64_t recent = pc_vk_recent_gpu_ns(), present = between_expect(&mid.estimate, BT_PRESENT);
    if (!recent) {
        between_limit("gpu time unknown");
        return;
    }
    PcFlipSlot flip = {0};
    int known = between_deadline(&flip);
    if (!known) {
        const int left = guest_turn_leave();
        known = between_deadline_soon(&flip);
        guest_turn_return(left);
    }
    uint64_t slot = known ? flip.due : 0, due = flip.before;
    if (!slot || slot > begun + 3 * BT_REFRESH || flip.released || !nv2a_flip_stalled()) {
        between_limit("slot unknown");
        return;
    }
    const uint64_t turn = replay ? between_turn_of(&mid.hold) : 0;
    if (replay && (!turn || !flip.after || turn + BT_REFRESH * 3ull / 4 < slot || turn > slot + BT_REFRESH / 2)) {
        between_limit("the clock left out a beat");
        return;
    }
    const uint64_t deadline = replay ? turn : slot;
    /* A replay waits until turn to begin the hand-over. If its measured
     * cost and the original's full margin fit after that turn, don't also
     * deduct the hand-over before it. Keep the earlier deadline whenever
     * a previous original is pending or the display timing is unknown. */
    const uint64_t measured = replay && !mid.later && mid.hold.lead && mid.present.n >= 2
                            ? between_expect(&mid.present, BT_PRESENT) : 0;
    const int after_turn = measured && between_delivery_fits(turn, slot, measured);
    const uint64_t reserve = after_turn ? 0 : present + (replay ? 0 : BT_MARGIN);
    const uint64_t end = deadline > reserve ? deadline - reserve : 0;
    const uint64_t latest = replay || end < due + BT_GRACE ? end : due + BT_GRACE;
    BetweenCosts *const costs = between_costs();
    if (display != pc_vk_display_generation()) {
        between_limit("display changed");
        return;
    }
    uint64_t tail;
    uint64_t search_at = pc_commands_now();
    if (between_ready_ns(search_at, recent, &tail) + between_expect(&costs->cpu, 1000000) > latest) {
        between_limit("no room");
        between_forget(&costs->cpu, 0);
        between_forget(&costs->title, 0);
        between_forget(&costs->second, 0);
        if (costs->second.n < 2 && costs->guess < 3) ++costs->guess;
        /* A slow hand-over may stop blocking retries, but missed turns
         * never prove a hand-over faster than our initial allowance. */
        between_forget(&mid.estimate, BT_PRESENT);
        return;
    }
    mid.slot = slot;
    mid.promised = replay ? flip.after : slot;
    mid.flip = flip;
    mid.waits = pc_vk_between_delayed();
    mid.drawn = mid.held_up = 0;
    const int left = guest_turn_leave();
    if (between_early(now->phase)) {
        mid.submitted = pc_commands_now();
        pc_vk_between_submit();
        search_at = pc_commands_now();
        if (!nv2a_flip_stalled() || search_at >= latest) {
            between_limit("no time after submission");
            guest_turn_return(left);
            return;
        }
    }
    mid.last_how = 0;
    BetweenSearch search = { .until = latest - tail, .display = display };
    const int camera = between_pair(old, now, &search) && between_camera(old, now, &search);
    if (!camera && !search.stop) {
        mid.camera_status = mid.why;
        ++mid.other;
        if (!mid.failed++) fprintf(stderr, "[BETWEEN] update=%u %s pairs=%u fit=%u move=%.2f draws=%u\n", now->update,
                                   mid.why, mid.camera_of.pairs, mid.camera_of.fit, between_camera_distance(), now->n);
        guest_turn_return(left);
        return;
    }
    mid.camera_status = camera ? "ok" : "interrupted";
    const int settled = camera && between_settle(old, now, &search);
    const int same = settled && between_search_room(&search) && between_known() && display == pc_vk_display_generation() &&
                     !mid.flip.released && mid.flip.due >= slot && (replay || mid.flip.before >= due);
    const uint64_t matched_at = pc_commands_now();
    if (settled && matched_at >= search_at) {
        ++mid.work.searched;
        mid.work.search_ns += matched_at - search_at;
    }
    if (!same || between_ready_ns(matched_at, recent, NULL) > latest) {
        between_time(&costs->cpu, matched_at - begun);
        between_limit(search.stop ? search.stop : same ? "no time after the search" : "slot unavailable");
        guest_turn_return(left);
        return;
    }
    PcVkBetweenCost cost;
    ++mid.attempted;
    const PcVkBetweenResult result = pc_vk_draw_between(between_bank, latest, &cost);
    mid.list_checked = cost.checked;
    mid.list_status = result == PC_VK_BETWEEN_REFUSED ? pc_vk_between_refusal() : cost.checked ? "ok" : "interrupted";
    const uint64_t finished = pc_commands_now(), spent = finished - begun;
    if (cost.record_ns != PC_VK_NS_UNKNOWN) {
        ++mid.work.recorded;
        mid.work.record_ns += cost.record_ns;
    }
    if (cost.shortfall_ns) {
        ++mid.work.short_count;
        mid.work.short_ns += cost.shortfall_ns;
    }
    if (result != PC_VK_BETWEEN_REFUSED) {
        const uint64_t second = cost.second_ns == PC_VK_NS_UNKNOWN ? 0 : cost.second_ns;
        uint64_t title = mid.submitted ? cost.left_ns : cost.title_ns;
        if (title == PC_VK_NS_UNKNOWN) title = 0;
        const uint64_t cpu = spent > title + second ? spent - title - second : 0;
        if (title) between_time(&costs->title, title);
        if (second) {
            between_time(&costs->second, second);
            ++mid.timed;
            mid.cpu_sum += cpu;
            mid.title_sum += title;
            mid.second_sum += second;
        }
        /* A timeout sampled only the wait so far. It is neither a complete
         * GPU duration nor CPU work. Keep the measured original above. */
        if (result == PC_VK_BETWEEN_LATE && cost.second_ns == PC_VK_NS_UNKNOWN) ++mid.work.timeouts;
        else if (title) between_time(&costs->cpu, cpu);
        mid.redone += pc_vk_between_redone();
        if (spent / 1000 > mid.most_us) mid.most_us = (uint32_t)(spent / 1000);
    }
    mid.drawn = result == PC_VK_BETWEEN_DRAWN || result == PC_VK_BETWEEN_LATE;
    /* Whatever comes of it, the title's own picture is not to wait. */
    known = result == PC_VK_BETWEEN_DRAWN && between_known() && display == pc_vk_display_generation();
    if (known) due = mid.flip.before;
    int held_up = result != PC_VK_BETWEEN_REFUSED && !nv2a_flip_stalled();
    if (result == PC_VK_BETWEEN_REFUSED) {
        ++mid.other;
        mid.why = pc_vk_between_refusal();
        mid.surfaces = cost.surfaces;
    } else if (replay && result == PC_VK_BETWEEN_NO_TIME && !held_up &&
               cost.title_ns != PC_VK_NS_UNKNOWN && cost.left_ns != PC_VK_NS_UNKNOWN &&
               cost.second_ns == PC_VK_NS_UNKNOWN && finished < latest && finished + BT_MARGIN < slot) {
        /* The original finished. Only the renderer's estimate prevented a
         * second submission. Its estimate cannot adapt while we skip steps. */
        ++mid.estimates;
        between_limit(pc_vk_between_refusal());
        between_pause_estimated(&mid.plan.pause);
    } else if (result != PC_VK_BETWEEN_DRAWN) between_failed(pc_vk_between_refusal());
    else if (!known) {
        pc_vk_between_forget();
        between_limit("slot unavailable");
    } else if (replay) {
        /* It takes the turn of the title's, which is kept, see between_released.
         * That can be let go meanwhile: its own turn is a refresh later. */
        const int confirmed = between_until(turn, display) && between_known();
        const uint64_t needed = pc_commands_now() + present + BT_MARGIN;
        if (!confirmed || mid.flip.after <= needed || mid.promised <= needed ||
            (!mid.flip.released && !nv2a_flip_stalled())) {
            pc_vk_between_forget();
            between_limit("slot unavailable");
        } else {
            between_test_late();
            const uint64_t at = pc_commands_now();
            /* Only a draw that used the extra time owes that margin
             * before this beat. flip.after describes the next beat. */
            const uint64_t beat = mid.flip.due < slot ? mid.flip.due : slot;
            if (after_turn && (finished >= turn || turn - finished < present) &&
                (mid.flip.released || !between_delivery_fits(at, beat, measured))) {
                pc_vk_between_forget();
                between_limit("hand-over margin lost");
            } else if (at > turn + BT_TURN) {
                pc_vk_between_forget();
                between_failed("too late for its turn");
            } else mid.paired = between_give(at, display);
        }
    } else if (mid.flip.released || held_up || !between_wait_slot(due)) {
        pc_vk_between_forget();
        between_limit("slot unavailable");
    } else {
        slot = mid.flip.due;
        const uint64_t at = pc_commands_now();
        if (at + present + BT_MARGIN > slot) {
            pc_vk_between_forget();
            between_failed("woke late");
        } else {
            (void)between_give(at, display);
            held_up = !nv2a_flip_stalled();
        }
    }
    mid.held_up = held_up;
    guest_turn_return(left);
}

/* Describe the actual attempt. Neither the camera search nor the proof of
 * the surface list should run just to fill in a line after a missed turn. */
static void between_step_line(const BetweenStep *old, const BetweenStep *now, const PcFrameTag *tag,
                              const char *done, int held, int64_t room)
{
    unsigned paired = 0, skinned = 0;
    for (uint32_t i = 0; i < now->n; ++i) {
        paired += now->draw[i].pair != BT_NONE;
        skinned += now->draw[i].kind == IP_SKINNED;
    }
    fprintf(stderr, "[BETWEEN-STEP] %s sequence=%u update=%u done=\"%s\" interval=%u views=%u still=%x cut_views=%x behind=%s draws=%u skinned=%u "
            "paired=%u banks=%u loose=%u against=%s%s%s%s%s%s%s%s camera=\"%s\" pairs=%u fit=%u move=%.4f "
            "room_us=%lld gpu_us=%llu redone=%u list=\"%s\"",
            between_passage(now->phase, now->sequence), now->sequence, now->update, done,
            tag->valid & PC_TAG_HAS_INTERVAL ? tag->interval : 0, now->view_count,
            mid.still, now->cut_views, mid.hold.state == HOLD_ON ? "yes" : mid.hold.state == HOLD_REFUSED ? "no" : "-",
            now->n, skinned, paired, now->banks, between_loose,
            held ? "held," : "", !old->n ? "first," : "", old->full || now->full ? "full," : "", now->cut ? "cut," : "",
            now->placed && old->placed && now->shot != old->shot ? "shot," : "",
            old->n && (old->sequence != now->sequence || now->update - old->update != 1) ? "gap," : "",
            mid.adrift ? "adrift," : "", tag->flags & PC_TAG_MIXED ? "mixed," : "",
            mid.camera_status ? mid.camera_status : "not searched", mid.camera_of.pairs, mid.camera_of.fit, mid.camera_of.move,
            (long long)room, (unsigned long long)pc_vk_recent_gpu_ns() / 1000,
            mid.list_status ? pc_vk_between_redone() : 0, mid.list_status ? mid.list_status : "not checked");
    fprintf(stderr, " surfaces=%s detail=\"%s\"\n", mid.surfaces ? "missing" : mid.list_checked ? "checked" : "unknown",
            mid.list_status ? pc_vk_between_detail() : "");
}

/* This step got no picture in between, only for want of surfaces. Some of the
 * wait goes into them, for the steps that follow, once all of the title's
 * picture is at the GPU. It answers for that picture whatever comes of it: a
 * call to the driver can take longer than it ever did. */
static void between_prepare(void)
{
    PcFlipSlot flip = mid.flip;
    if (!mid.slot || !nv2a_flip_stalled() || between_suspended() || between_doubt() ||
        mid.display != pc_vk_display_generation()) return;
    const uint64_t slot = between_deadline(&flip) ? flip.due : 0, now = pc_commands_now();
    if (!slot || flip.released || slot > now + 3 * BT_REFRESH || slot < now + BT_LATE) return;
    uint64_t before = slot - BT_LATE < now + PC_VK_PREPARE_NS ? slot - BT_LATE : now + PC_VK_PREPARE_NS;
    if (mid.later && mid.later < before) before = mid.later;
    const int left = guest_turn_leave();
    if (!mid.submitted) pc_vk_between_submit();
    const int made = pc_vk_between_prepare(before);
    guest_turn_return(left);
    mid.drawn = made != 0;
    if (made > 0) mid.made += (uint32_t)made;
}

/* TOPSPIN_INTERP_ROOM_US: as if the title's picture had been complete only now.
 * Its last part is not at the GPU yet. */
static void between_test_room(const BetweenStep *now)
{
    PcFlipSlot flip = {0};
    if (!between_test.room || !nv2a_flip_stalled() || !between_deadline(&flip)) return;
    const uint64_t end = flip.due - between_expect(&mid.estimate, BT_PRESENT) - BT_MARGIN;
    const uint64_t latest = end < flip.before + BT_GRACE ? end : flip.before + BT_GRACE;
    const int left = guest_turn_leave();
    (void)nv2a_flip_wait_until(latest - between_test.room - now->update % 4u * between_test.room_more / 3);
    guest_turn_return(left);
}

/* The new picture is complete and waits for its display slot. */
static void between_show(const PcFrameTag *tag)
{
    BetweenStep *old = mid.step[0], *now = mid.step[1];
    const int two = tag->valid & PC_TAG_HAS_INTERVAL && tag->interval == 2;
    /* In pan-only mode the draw probe can be off for every named sequence.
     * Never infer a second opening pan from an untagged transition later. */
    if ((tag->valid & PC_TAG_HAS_SEQUENCE) && tag->sequence) mid.past_pan = 1;
    /* The next unmarked command after a Training pan can already be a
     * 60 Hz lesson. Its next scene marker will arm that picture if needed. */
    const int follow = !between_training && (between_on || (!between_closed && between_wanted(probe_tag())));
    mid.idle = 0;
    mid.slot = mid.promised = mid.retry_until = 0;
    mid.paired = mid.surfaces = mid.list_checked = 0;
    mid.submitted = 0;
    if (mid.later) {
        /* Decide ownership before polling, even if the kept image is overdue. */
        if (!nv2a_flip_stalled() || !two || tag->phase != PC_TAG_PHASE_REPLAY || !between_identified(tag))
            between_later_wait(tag);
        else between_later(0);
    }
    if (!between_on && !mid.step[0]->n && !follow) {
        /* Live play, menus: nothing to keep. */
        mid.idle = !mid.later && mid.hold.state == HOLD_NONE && !mid.shot.n && !mid.shot.left_out &&
                   !(between_replays && (tag->valid & PC_TAG_HAS_PHASE) && tag->phase == PC_TAG_PHASE_REPLAY);
        if (mid.steps && ++mid.empty >= BT_SILENT) between_line();
        pc_vk_between_rest();
        between_closed = 0;
        between_two = two;
        pc_vk_between_parts(0);
        return;
    }
    if (between_on && (now->n || now->metadata_only) && !between_endpoint(now, tag)) {
        if (between_log) fprintf(stderr, "[BETWEEN-STEP] unconfirmed phase=%u sequence=%u update=%u interval=%u flags=%x\n",
                                 now->phase, now->sequence, now->update, between_interval(tag), tag->flags);
        now->n = now->metadata_only = 0;
    }
    if (between_on && now->n && now->phase != PC_TAG_PHASE_REPLAY) between_test_room(now);
    pc_vk_between_rest();
    if (between_on && now->metadata_only) {
        /* Still judge delayed originals and respect an existing replay hold.
         * No pose can cross the gap, even if the next step starts a new shot. */
        between_watch(1);
        mid.empty = 0;
        ++mid.steps;
        ++mid.metadata_steps;
        if (pgraph_d3d11_between(0)) between_limit("title's image was delayed before");
        else { now->metadata_only = 0; ++mid.other; mid.why = "held"; }
    } else if (between_on && now->n) {
        /* Of the whole picture, also of draws that are not in the step. */
        now->cut |= (tag->flags & PC_TAG_DISCONTINUITY) != 0;
        now->placed |= (tag->valid & PC_TAG_HAS_SHOT) != 0;
        /* The title stops naming the shot at a jump that can be a cut or not,
         * and marks it. If there is no mark the camera is not known, and only
         * the next mark or name tells what follows it (mid.adrift). */
        if (now->phase != mid.phase || now->sequence != mid.sequence) {
            between_line();
            mid.phase = now->phase;
            mid.sequence = now->sequence;
            mid.plan = (BetweenPlan){0};
            mid.recovery = (BetweenRecovery){0};
            mid.resumed_on = 0;
            mid.placed = mid.adrift = 0;
            mid.usual.n = mid.draining = 0;
        }
        between_watch(1);
        if (now->cut || now->placed) mid.adrift = 0;
        else if (mid.placed) mid.adrift = 1;
        mid.placed = now->placed;
        mid.empty = 0;
        ++mid.steps;
        const uint32_t shown = mid.shown, limited = mid.limited;
        mid.camera_status = mid.list_status = NULL;
        if (between_log) {
            mid.still = 0;
            memset(&mid.camera_of, 0, sizeof mid.camera_of);
        }
        PcFlipSlot flip = {0};
        const uint64_t slot = between_log && between_deadline(&flip) ? flip.due : 0, due = flip.before;
        const int64_t room = slot ? (int64_t)(due - pc_commands_now()) / 1000 : -1000000;
        const uint32_t drawn = now->n;
        const char *why = NULL;
        /* The host repeats the image before instead of this one, or shows
         * neither. What nobody sees is not the older half of the next pair. */
        if (!pgraph_d3d11_between(0)) {
            now->n = 0;
            why = "held";
        } else if (now->phase == PC_TAG_PHASE_REPLAY && !between_replays) why = "replay";
        else if (!old->n) why = "first";
        else if (old->full || now->full) why = "too many draws";
        else if (now->cut || old->training_players != now->training_players) why = "cut";
        else if (mid.adrift) why = "camera not known";
        else if (old->phase != now->phase || old->sequence != now->sequence ||
                 (old->placed && now->placed && old->shot != now->shot)) why = "another shot";
        else if (now->update - old->update != 1) why = "step missing";
        if (why) {
            ++mid.other;
            mid.why = why;
        } else if (!nv2a_flip_stalled()) {
            between_limit("title's image late");
            /* The match pan and Training's marked load can both start
             * before loading finishes. between_endpoint confirmed both
             * overlays in Training. The input wait is already another
             * sequence. A late original restarts the wait in either pan. */
            const int opening = now->phase == PC_TAG_PHASE_INTRO && now->sequence == UINT32_MAX &&
                                !mid.past_pan && pc_frame_callbacks()->pan_source == PC_FRAME_PAN_MATCH;
            const int marked = between_training && now->phase == PC_TAG_PHASE_LOAD &&
                               old->training_overlay && now->training_overlay;
            const int loading = (opening || marked) && !mid.attempted && !mid.clock && !mid.delayed && !mid.plan.ended &&
                                mid.plan.calm <= BT_OPENING_CALM;
            mid.plan.calm = loading ? BT_OPENING_CALM : BT_CALM;
        } else between_try(old, now);
        if (mid.surfaces) between_prepare();
        if (between_log) {
            const int held = !now->n;
            now->n = drawn;
            between_step_line(old, now, tag, mid.paired ? "takes its turn" : mid.shown != shown ? "shown" : mid.limited != limited ?
                              mid.limit_why ? mid.limit_why : "limit" : mid.why ? mid.why : "none", held, room);
            if (held) now->n = 0;
        }
    } else {
        if (mid.steps && ++mid.empty >= BT_SILENT) between_line();
        if (between_on || !follow) now->n = 0;
    }
    /* The next search reads this step without touching its previous
     * matches. New draws start unpaired in between_draw. */
    mid.step[0] = now;
    mid.step[1] = old;
    between_reset_step(old);
    /* The next one belongs to the same passage until its first draw with a
     * name says otherwise. */
    between_closed = between_on = 0;
    between_loose = 0;
    between_two = two;
    if (follow) between_arm();
    else between_record(0);
    pc_vk_between_parts(0);             /* until the next one is known to be a replay's too */
    /* All that was done for a picture in between ends here, its log too. */
    if (mid.slot || mid.retry_until) mid.over = pc_commands_now();
}

/* A picture halfway between two steps of the camera pan before a match and of
 * the walk-on after it. Included once by nv2a_pb_exec.c. Own work: djultra64.
 *
 * The title draws both at 30 pictures a second, each shown for two refreshes,
 * and the executor has a new one ready long before its turn. In that wait the
 * new picture is drawn a second time with every position halfway back to the
 * previous one, and shown at the refresh in between. The title's own pictures
 * keep their content and their time. Without enough time, or when the two
 * steps do not fit together, nothing is shown in between, as without this.
 *
 * TOPSPIN_INTERP=1 turns it on, TOPSPIN_INTERP=pan only for the pan. Off by
 * default. The title's code, memory and clocks are not involved.
 *
 * What moves: the matrix of each draw paired with the same draw of the step
 * before is averaged with it, and so are the bones of skinned ones. A draw
 * without a pair follows the camera, whose half step comes from the paired
 * ones. Text, lighting, textures and rewritten vertices are the new step's. */
#include "../d3d/pc_vulkan.h"

enum { BT_DRAWS = 2560, BT_BANKS = 1024, BT_WINDOW = 32, BT_NONE = 0xffff, BT_WORLDS = 3 };
typedef struct {
    uint64_t key;
    float point[4];
    uint16_t bank, program, pair;
    uint8_t kind, base, dots;
} BetweenDraw;
typedef struct {
    BetweenDraw draw[BT_DRAWS];
    float bank[BT_BANKS][NV2A_VSH_CONSTANTS][4];
    uint32_t n, banks, revision, sequence, update, shot;
    int full;
    int cut;                            /* the title marks a cut, a seek or a resume here */
    int placed;                         /* the camera shot is known, or there are none (pan) */
} BetweenStep;
static struct {
    BetweenStep *step[2];               /* previous, current */
    double half[4][4];                  /* clip position of the new step to the picture's */
    float out[NV2A_VSH_CONSTANTS][4];
    uint16_t last_bank, last_pair_bank;
    uint8_t last_how, last_base, last_dots;
    uint64_t cost;                      /* recent time from deciding to ready, ns */
    uint32_t asked, shown, late, dropped, unlike, cut, refused, camera, own, alone, busy_us, most_us;
    const char *why;
} mid;
static int between_on;                  /* the current picture's draws are recorded */

static int between_mode(void)
{
    static int mode = -1;
    if (mode < 0) {
        const char *value = getenv("TOPSPIN_INTERP");
        mode = !value || !pgraph_d3d11_between_available() ? 0 :
               !strcmp(value, "pan") ? 1 : !strcmp(value, "1") ? 2 : 0;
        if (mode) {
            for (unsigned i = 0; i < 2; ++i)
                if (!(mid.step[i] = calloc(1, sizeof *mid.step[i]))) mode = 0;
            fprintf(stderr, "[BETWEEN] %s\n", !mode ? "no memory" : mode == 1 ? "camera pan before a match" :
                    "camera pan before a match and walk-on");
        }
    }
    return mode;
}

/* The two passages concerned: pictures of the intro shown for two refreshes,
 * and the first scene that the match tags, which is the walk-on. */
static int between_wanted(const PcFrameTag *t)
{
    return t->phase == PC_TAG_PHASE_INTRO ||
           (between_mode() == 2 && t->phase == PC_TAG_PHASE_REACTION && t->sequence == 1);
}

/* A mesh as the renderer is about to receive it. */
static void between_draw(const float *vertices, uint32_t count, uint32_t used, uint32_t indices)
{
    BetweenStep *s = mid.step[1];
    const PcFrameTag *t = probe_tag();
    if (!between_wanted(t) || (t->flags & PC_TAG_MIXED)) return;
    if (!s->n) {
        s->sequence = t->sequence;
        s->update = t->update;
        s->shot = 0;
    }
    if (t->shot > s->shot) s->shot = t->shot;
    s->cut |= (t->flags & PC_TAG_DISCONTINUITY) != 0;
    /* Not every draw names the shot. When the title's camera jumped in a way
     * that could be a cut or not, none does for the rest of the scene. */
    s->placed |= t->phase == PC_TAG_PHASE_INTRO || (t->valid & PC_TAG_HAS_SHOT) != 0;
    if (s->n == BT_DRAWS) {
        s->full = 1;
        return;
    }
    const unsigned program = probe_program();
    const ProbeProgram *p = program == IP_NONE ? NULL : &probe.program[program];
    if (!p || (p->kind != IP_RIGID && p->kind != IP_SKINNED)) return;
    uint32_t revision, textures = 0;
    const float *bank = nv2a_vsh_constants(&revision);
    if (!s->banks || revision != s->revision) {
        if (s->banks == BT_BANKS) {
            s->full = 1;
            return;
        }
        memcpy(s->bank[s->banks++], bank, sizeof s->bank[0]);
        s->revision = revision;
    }
    const unsigned view = t->valid & PC_TAG_HAS_VIEW ? t->view & 31u : 31u;
    const unsigned pass = t->valid & PC_TAG_HAS_PASS ? t->pass & 7u : 7u;
    BetweenDraw *d = &s->draw[s->n++];
    d->key = probe_mix(probe_mix(probe_signature(view * 8u + pass, t->valid & PC_TAG_HAS_ACTOR ? t->actor & 255u : 0,
                                                 s_gpu.imm_count || s_gpu.inline_count, &textures), count), indices);
    memcpy(d->point, vertices, sizeof d->point);
    d->bank = (uint16_t)(s->banks - 1);
    d->program = (uint16_t)program;
    d->pair = BT_NONE;
    d->kind = p->kind;
    d->base = p->base;
    d->dots = p->dots;
    (void)used;
    pgraph_d3d11_replay_id(s->n);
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
    return 1;
}

static void between_multiply(const double a[4][4], const double b[4][4], double out[4][4])
{
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            out[r][c] = 0;
            for (unsigned k = 0; k < 4; ++k) out[r][c] += a[r][k] * b[k][c];
        }
}

/* Where a position lands, from -1 to 1. */
static int between_place(const double m[4][4], const float v[4], double out[2])
{
    double clip[4];
    for (unsigned r = 0; r < 4; ++r) clip[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3] * v[3];
    if (!(clip[3] > 1e-6)) return 0;
    out[0] = clip[0] / clip[3];
    out[1] = clip[1] / clip[3];
    return fabs(out[0]) < 4 && fabs(out[1]) < 4;
}

/* The same draws in the same order, with a bounded look ahead. */
static void between_pair(BetweenStep *old, BetweenStep *now)
{
    uint32_t i = 0, j = 0;
    while (i < old->n && j < now->n) {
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
}

/* The camera's half step. Everything that stands still moves by the same
 * change of clip space, so one matrix must explain most pairs. The matrices
 * used most are tried; what they do not explain moves by itself. */
static int between_camera(const BetweenStep *old, const BetweenStep *now)
{
    static uint16_t uses[BT_BANKS];
    unsigned pairs = 0, best = 0, seen_by_best = 0;
    double move = 0;
    memset(uses, 0, sizeof uses);
    for (uint32_t i = 0; i < now->n; ++i) {
        const BetweenDraw *d = &now->draw[i];
        double m[4][4];
        if (d->pair == BT_NONE || d->kind != IP_RIGID) continue;
        between_matrix(now, d, m);
        if (!between_deep(m)) continue;
        ++pairs;
        ++uses[d->bank];
    }
    if (pairs < 24) {
        mid.why = "few pairs";
        return 0;
    }
    for (unsigned w = 0; w < BT_WORLDS; ++w) {
        unsigned most = BT_NONE, seen = 0;
        for (uint32_t i = 0; i < now->n; ++i) {
            const BetweenDraw *d = &now->draw[i];
            if (d->pair == BT_NONE || d->kind != IP_RIGID || uses[d->bank] <= seen) continue;
            double m[4][4];
            between_matrix(now, d, m);
            if (!between_deep(m)) continue;
            most = i;
            seen = uses[d->bank];
        }
        if (most == BT_NONE) break;
        const BetweenDraw *d = &now->draw[most];
        uses[d->bank] = 0;
        double a[4][4], b[4][4], back[4][4], whole[4][4], sum = 0;
        unsigned fit = 0, visible = 0, measured = 0;
        between_matrix(now, d, b);
        between_matrix(old, &old->draw[d->pair], a);
        if (!between_invert(b, back)) continue;
        between_multiply(a, back, whole);
        for (uint32_t i = 0; i < now->n; ++i) {
            const BetweenDraw *e = &now->draw[i];
            double x[4][4], y[4][4], z[4][4], was[2], is[2], at[2];
            if (e->pair == BT_NONE || e->kind != IP_RIGID) continue;
            between_matrix(old, &old->draw[e->pair], x);
            between_matrix(now, e, y);
            if (!between_deep(y)) continue;
            between_multiply(whole, y, z);
            if (!between_place(x, e->point, was)) continue;
            ++visible;
            if (!between_place(z, e->point, at)) continue;
            if (fabs(was[0] - at[0]) > 0.004 || fabs(was[1] - at[1]) > 0.004) continue;
            ++fit;
            if (!between_place(y, e->point, is)) continue;
            sum += hypot(was[0] - is[0], was[1] - is[1]);
            ++measured;
        }
        if (fit <= best) continue;
        best = fit;
        seen_by_best = visible;
        /* What left the view did not stand still. A camera that turned round
         * has almost nothing in common with the step before. */
        move = measured >= 8 && measured * 2 >= fit ? sum / measured : 1;
        for (unsigned r = 0; r < 4; ++r)
            for (unsigned c = 0; c < 4; ++c) mid.half[r][c] = 0.5 * (whole[r][c] + (r == c));
    }
    if (best < 12 || best * 2 < seen_by_best) {
        mid.why = "camera";
        if (!mid.cut) fprintf(stderr, "[BETWEEN] pairs=%u visible=%u fit=%u draws=%u\n", pairs, seen_by_best, best, now->n);
        return 0;
    }
    /* A fifth of half the width in one step is a cut, not a movement. */
    if (move > 0.2) {
        mid.why = "cut";
        return 0;
    }
    return 1;
}

static int between_bank(uint32_t id, const float **rows)
{
    BetweenStep *old = mid.step[0], *now = mid.step[1];
    if (!id || id > now->n) return 0;
    const BetweenDraw *d = &now->draw[id - 1];
    const BetweenDraw *a = d->pair == BT_NONE ? NULL : &old->draw[d->pair];
    double b[4][4], x[4][4], camera[4][4], out[4][4];
    between_matrix(now, d, b);
    const int deep = between_deep(b);
    /* Flat text: equal letters pair with their neighbour when a line changes. */
    if (!deep) return 0;
    between_multiply(mid.half, b, camera);
    if (a) {
        between_matrix(old, a, x);
        for (unsigned r = 0; r < 4; ++r) for (unsigned c = 0; c < 4; ++c) out[r][c] = 0.5 * (x[r][c] + b[r][c]);
        /* The same signature on another object: its place would jump. */
        const float origin[4] = {0, 0, 0, 1};
        const float *v = d->kind == IP_SKINNED ? origin : d->point;
        double p[2], q[2];
        if (between_place(out, v, p) && between_place(camera, v, q) &&
            (fabs(p[0] - q[0]) > 0.05 || fabs(p[1] - q[1]) > 0.05)) a = NULL;
    }
    const uint8_t how = !a ? 1 : d->kind == IP_SKINNED ? 3 : 2;
    ++*(a ? &mid.own : &mid.camera);
    *rows = mid.out[0];
    if (mid.last_how == how && mid.last_bank == d->bank && mid.last_base == d->base && mid.last_dots == d->dots &&
        (!a || mid.last_pair_bank == a->bank)) return 2;
    mid.last_how = how;
    mid.last_bank = d->bank;
    mid.last_base = d->base;
    mid.last_dots = d->dots;
    mid.last_pair_bank = a ? a->bank : BT_NONE;
    memcpy(mid.out, now->bank[d->bank], sizeof mid.out);
    if (how == 3)
        for (unsigned r = 0; r < d->base; ++r) {
            if (r == 58 || r == 59) continue;   /* viewport */
            for (unsigned c = 0; c < 4; ++c) mid.out[r][c] = 0.5f * (mid.out[r][c] + old->bank[a->bank][r][c]);
        }
    const double (*m)[4] = a ? out : camera;
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c)
            *(d->dots ? &mid.out[d->base + r][c] : &mid.out[d->base + c][r]) = (float)m[r][c];
    return 1;
}

static void between_line(void)
{
    if (!mid.asked) return;
    fprintf(stderr, "[BETWEEN] steps=%u shown=%u late=%u dropped=%u unlike=%u cut=%u refused=%u last=%s "
            "own=%u camera=%u cpu_us mean=%u max=%u\n", mid.asked, mid.shown, mid.late, mid.dropped, mid.unlike,
            mid.cut, mid.refused, mid.why ? mid.why : "none", mid.own, mid.camera,
            mid.shown + mid.dropped ? mid.busy_us / (mid.shown + mid.dropped) : 0, mid.most_us);
    mid.asked = mid.shown = mid.late = mid.dropped = mid.unlike = mid.cut = mid.refused = 0;
    mid.own = mid.camera = mid.busy_us = mid.most_us = 0;
    mid.why = NULL;
}

/* The new picture is complete and waits for its display slot. released: when
 * the previous one got its own. */
static void between_show(const PcFrameTag *tag, const LARGE_INTEGER *released)
{
    BetweenStep *old = mid.step[0], *now = mid.step[1];
    const int two = tag->valid & PC_TAG_HAS_INTERVAL && tag->interval == 2;
    /* The host repeats the image before instead of this one, or shows neither.
     * What nobody sees is not the older half of the next pair either. */
    if (between_on && now->n && !pgraph_d3d11_between(0)) {
        now->n = 0;
        ++mid.refused;
        mid.why = "held";
    }
    if (between_on && now->n && two && old->n && !old->full && !now->full && nv2a_flip_stalled()) {
        LARGE_INTEGER count, hz;
        QueryPerformanceCounter(&count);
        QueryPerformanceFrequency(&hz);
        const uint64_t scale = UINT64_C(1000000000), f = (uint64_t)hz.QuadPart;
        const uint64_t start = (uint64_t)count.QuadPart / f * scale + (uint64_t)count.QuadPart % f * scale / f;
        const uint64_t before = (uint64_t)released->QuadPart / f * scale + (uint64_t)released->QuadPart % f * scale / f;
        const uint64_t due = before + scale / 60;
        ++mid.asked;
        if (old->sequence != now->sequence || old->shot != now->shot || now->update - old->update != 1 ||
            now->cut || !old->placed || !now->placed) ++mid.unlike;
        else if (start + mid.cost > due + 1500000) ++mid.late;
        else {
            const int left = guest_turn_leave();
            mid.last_how = 0;
            between_pair(old, now);
            if (!between_camera(old, now)) {
                if (!mid.cut++) fprintf(stderr, "[BETWEEN] update=%u %s\n", now->update, mid.why);
            }
            else if (!pc_vk_draw_between(between_bank)) ++mid.refused, mid.why = pc_vk_between_refusal();
            else {
                const uint64_t spent = pc_commands_now() - start;
                mid.cost = spent > mid.cost ? spent : (mid.cost * 15 + spent) / 16;
                mid.busy_us += (uint32_t)(spent / 1000);
                if (spent / 1000 > mid.most_us) mid.most_us = (uint32_t)(spent / 1000);
                if (nv2a_flip_wait_until(due) && pgraph_d3d11_between(1)) ++mid.shown;
                else ++mid.dropped;
            }
            guest_turn_return(left);
        }
    }
    /* This step is the older one of the next pair. */
    if (!now->n || mid.asked >= 120) between_line();
    mid.step[0] = now;
    mid.step[1] = old;
    old->n = old->banks = old->revision = 0;
    old->full = old->cut = old->placed = 0;
    for (uint32_t i = 0; i < now->n; ++i) now->draw[i].pair = BT_NONE;
    between_on = two;
    pc_vk_keep_draws(two);
}

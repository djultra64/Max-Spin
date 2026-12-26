/* Feasibility probe for an image between two original steps of a replay or of
 * a scene between points. Included once by nv2a_pb_exec.c. Own work: djultra64.
 *
 * TOPSPIN_INTERP_PROBE=1 enables it. It compares the draws of consecutive
 * guest updates and answers four questions: do the draw lists match, which
 * vertex constants moved, did the vertices themselves change, and how much a
 * capture would have to keep. It reads the state each draw used and writes
 * nothing but its own tables: no guest memory, renderer or FP state.
 *
 * Memory is fixed: three steps of IP_DRAWS draws and IP_ROWS constant rows.
 * Vertex streams are sampled (IP_SPREAD vertices, evenly spread), so "same"
 * means the sampled vertices are the same. Only summaries leave the process,
 * after the host present has returned.
 *
 * The executor thread owns everything here. The host may print the summaries
 * at shutdown once cost_owner is sealed, so they only change while it is held. */
#include "nv2a_interp_geometry.h"

enum {
    IP_STEPS = 3, IP_DRAWS = 2560, IP_ROWS = 65536,
    /* The sorted trail has one draw list, regardless of depth order. */
    IP_PROGRAMS = 256, IP_VIEWS = 8, IP_PASSES = PC_TAG_PASS_BALL_TRAIL + 1, IP_LISTS = IP_VIEWS * IP_PASSES,
    IP_SPREAD = 24, IP_POINTS = 4, IP_WINDOW = 32, IP_BINS = 8, IP_TURNS = 5,
    IP_MISSES = 24, IP_NONE = 0xffff
};
/* What a program does with its position. Decided by tracing oPos back through
 * the microcode, never by the register numbers alone. */
enum { IP_EMPTY, IP_FLAT, IP_RIGID, IP_SKINNED, IP_ODD, IP_SCREEN, IP_KINDS };
static const char *const ip_kind_name[IP_KINDS] = {"none", "flat", "rigid", "skinned", "odd", "screen"};

enum { IP_MATRIX, IP_BONE, IP_VIEWPORT, IP_SHADE, IP_ROLES };
static const char *const ip_role_name[IP_ROLES] = {"matrix", "palette", "viewport", "other"};

#define IP_LIST_FIELDS(X) X(pairs) X(exact) X(jumps) X(draws) X(matched) X(recount) X(extra) X(missing) X(reorder)
#define IP_DRAW_FIELDS(X) X(matched) X(flat) X(rigid) X(skinned) X(odd) X(screen) \
    X(pos_changed) X(attr_changed) X(index_changed) X(inlined) X(texture_moved) \
    X(matrix_changed) X(palette_changed) X(palette_set) X(viewport_changed) X(other_changed) \
    X(turn1) X(turn5) X(turn15) X(turn33) X(turn_more) X(zoom) \
    X(bones) X(bones_changed) X(bones_rigid)
#define IP_STEP_FIELDS(X) X(steps) X(skipped) X(within) X(within_exact) X(cut) X(cut_exact) X(draws) \
    X(vertices) X(vertex_bytes) X(index_bytes) X(banks) X(bank_bytes) X(row_bytes) \
    X(screen_draws) X(targets) X(clears) X(loose) X(lost) X(probe_ns)
#define IP_ENUM_L(n) IPL_##n,
#define IP_ENUM_D(n) IPD_##n,
#define IP_ENUM_S(n) IPS_##n,
#define IP_NAME(n) #n,
enum { IP_LIST_FIELDS(IP_ENUM_L) IPL_COUNT };
enum { IP_DRAW_FIELDS(IP_ENUM_D) IPD_COUNT };
enum { IP_STEP_FIELDS(IP_ENUM_S) IPS_COUNT };
static const char *const ip_list_name[IPL_COUNT] = {IP_LIST_FIELDS(IP_NAME)};
static const char *const ip_draw_name[IPD_COUNT] = {IP_DRAW_FIELDS(IP_NAME)};
static const char *const ip_step_name[IPS_COUNT] = {IP_STEP_FIELDS(IP_NAME)};

typedef struct {
    uint32_t hash;
    uint8_t kind, base, dots;           /* base: first of the four matrix rows */
    uint8_t n_index, input[4], part[4]; /* vertex components loaded into a0 */
    uint64_t rows[3], bones[3];         /* read directly, and relative to a0 */
    uint32_t draws, matrix, palette, shade, vertices;
    float turn, error;
} ProbeProgram;

typedef struct {
    uint64_t key, soft, position, rest, order;
    uint64_t rows[3];
    uint32_t first_row, n_rows, vertices, indices, textures;
    uint16_t program, next, match;      /* match: position in the step before */
    uint8_t list, actor, kind, inlined;
    int16_t bone[IP_POINTS];
    float point[IP_POINTS][4];
} ProbeDraw;

typedef struct {
    ProbeDraw draw[IP_DRAWS];
    float row[IP_ROWS][4];
    uint16_t head[IP_LISTS], tail[IP_LISTS];
    uint32_t n, n_rows, update, shot, views, flags, clears, revision, target;
    int cut;
    uint64_t count[IPS_COUNT];
} ProbeStep;

typedef struct {
    uint64_t list[IP_LISTS][2][IPL_COUNT];
    uint64_t draw[IP_LISTS * 2][2][IPD_COUNT];
    uint64_t step[IPS_COUNT];
    uint64_t moved[IP_KINDS + 1][IP_BINS], error[IP_KINDS + 1][IP_BINS];
} ProbeSums;
typedef struct {
    uint64_t step[IPS_COUNT];
    uint64_t moved[IP_KINDS + 1], error[IP_KINDS + 1], turn, views;
} ProbePeaks;
typedef struct {
    uint32_t sequence, phase, count;
    ProbeSums sum;
    ProbePeaks peak;
} ProbeScope;
typedef struct {
    uint32_t sequence, update, hash, before, after;
    uint8_t list, actor, kind, cut;
} ProbeMiss;

static struct {
    ProbeStep step[IP_STEPS];
    ProbeProgram program[IP_PROGRAMS];
    ProbeScope now, ready, total[2];    /* totals: replay, scene */
    struct { uint32_t reads, changed; float most; } reg[IP_ROLES][NV2A_VSH_CONSTANTS];
    ProbeMiss miss[IP_MISSES];
    ProbeDraw *open;
    unsigned at, n_miss, shown_miss, n_program, sampled, ended;
    uint32_t loose, lost;
    int print, closing;
} probe;

static int probe_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *value = getenv("TOPSPIN_INTERP_PROBE");
        on = value && !strcmp(value, "1");
        if (on)
            fprintf(stderr, "[INTERP-PROBE] on draws=%d rows=%d spread=%d points=%d\n",
                    IP_DRAWS, IP_ROWS, IP_SPREAD, IP_POINTS);
    }
    return on;
}

static inline uint64_t probe_mix(uint64_t h, uint64_t word)
{
    h = (h ^ word) * UINT64_C(0x9E3779B97F4A7C15);
    return h ^ (h >> 32);
}

static uint64_t probe_hash(uint64_t h, const void *data, size_t size)
{
    const uint8_t *p = data;
    uint64_t word;
    for (; size >= 8; size -= 8, p += 8) {
        memcpy(&word, p, 8);
        h = probe_mix(h, word);
    }
    if (size) {
        word = 0;
        memcpy(&word, p, size);
        h = probe_mix(h, word);
    }
    return h;
}

/* ---- Vertex programs ---------------------------------------------------- */

static uint32_t probe_bits(const uint32_t *w, unsigned word, unsigned low, unsigned width)
{
    return (w[word] >> low) & ((1u << width) - 1u);
}

typedef struct {
    uint8_t temp[16], out[16];  /* live components, x = 8. R12 reads oPos. */
    int address;
} ProbeLive;

static void probe_operand(ProbeProgram *p, const uint32_t *w, unsigned operand, unsigned lanes,
                          ProbeLive *live, uint64_t rows[3], uint64_t bones[3])
{
    uint32_t mux, reg, swizzle;
    if (!operand) {
        swizzle = probe_bits(w, 1, 0, 8);
        mux = probe_bits(w, 2, 26, 2);
        reg = probe_bits(w, 2, 28, 4);
    } else if (operand == 1) {
        swizzle = probe_bits(w, 2, 17, 8);
        mux = probe_bits(w, 2, 11, 2);
        reg = probe_bits(w, 2, 13, 4);
    } else {
        swizzle = probe_bits(w, 2, 2, 8);
        mux = probe_bits(w, 3, 28, 2);
        reg = (probe_bits(w, 2, 0, 2) << 2) | probe_bits(w, 3, 30, 2);
    }
    if (mux == 1) {
        for (unsigned k = 0; k < 4; ++k)
            if (lanes & (8u >> k)) live->temp[reg] |= (uint8_t)(8u >> ((swizzle >> (6 - 2 * k)) & 3u));
    } else if (mux == 3) {
        uint32_t c = probe_bits(w, 1, 13, 8);
        int relative = (int)probe_bits(w, 3, 1, 1);
        if (c >= NV2A_VSH_CONSTANTS) p->kind = IP_ODD;
        else (relative ? bones : rows)[c >> 6] |= UINT64_C(1) << (c & 63);
        if (relative) live->address = 1;
    }
}

/* The rows that reach the live outputs, following each component backwards.
 * Programs have no branches, so one pass over the instructions is complete. */
static void probe_trace(ProbeProgram *p, const Nv2aVshInstruction *code, uint32_t start, uint32_t last,
                        ProbeLive live, uint64_t rows[3], uint64_t bones[3])
{
    for (uint32_t pc = last + 1; pc-- > start; ) {
        const uint32_t *w = code[pc];
        uint32_t mac = probe_bits(w, 1, 21, 4), ilu = probe_bits(w, 1, 25, 3);
        uint32_t temp = probe_bits(w, 3, 20, 4), other = mac ? 1u : temp;
        uint32_t mask = probe_bits(w, 3, 12, 4), address = probe_bits(w, 3, 3, 8);
        uint32_t need[2] = {0, 0};
        if (mask && !probe_bits(w, 3, 11, 1)) p->kind = IP_ODD;    /* writes constants */
        else if (mask) {
            uint8_t *out = address ? &live.out[address & 15u] : &live.temp[12];
            need[probe_bits(w, 3, 2, 1)] |= *out & mask;
            *out &= (uint8_t)~mask;
        }
        mask = probe_bits(w, 3, 24, 4);
        need[0] |= live.temp[temp] & mask;
        live.temp[temp] &= (uint8_t)~mask;
        mask = probe_bits(w, 3, 16, 4);
        need[1] |= live.temp[other] & mask;
        live.temp[other] &= (uint8_t)~mask;
        if (mac == 13 && live.address) {
            live.address = 0;
            if (probe_bits(w, 2, 26, 2) == 2) {
                uint8_t input = (uint8_t)probe_bits(w, 1, 9, 4), part = (uint8_t)probe_bits(w, 1, 6, 2);
                unsigned i;
                for (i = 0; i < p->n_index; ++i)
                    if (p->input[i] == input && p->part[i] == part) break;
                if (i == 4) p->kind = IP_ODD;
                else if (i == p->n_index) {
                    p->input[i] = input;
                    p->part[i] = part;
                    ++p->n_index;
                }
            } else p->kind = IP_ODD;
        } else if (need[0]) {
            /* DP3, DPH, DP4 and DST read fixed components, the rest read the
             * components they write. */
            unsigned a = need[0], b = need[0];
            if (mac == 5 || mac == 6) a = 14, b = mac == 5 ? 14 : 15;
            else if (mac == 7 || mac == 8) a = b = 15;
            probe_operand(p, w, 0, a, &live, rows, bones);
            if (mac != 1 && mac != 3) probe_operand(p, w, 1, b, &live, rows, bones);
            if (mac == 3 || mac == 4) probe_operand(p, w, 2, need[0], &live, rows, bones);
        }
        if (need[1]) probe_operand(p, w, 2, ilu == 1 ? need[1] : ilu == 7 ? 15u : 8u, &live, rows, bones);
    }
}

static unsigned probe_run(const uint64_t rows[3], unsigned first)
{
    unsigned n = 0;
    while (n < 4 && ((rows[(first + n) >> 6] >> ((first + n) & 63)) & 1u)) ++n;
    return n;
}

static void probe_classify(ProbeProgram *p)
{
    uint32_t revision, start, last;
    const Nv2aVshInstruction *code = nv2a_vsh_program_data(&revision, &start);
    p->kind = IP_EMPTY;
    for (last = start; code && last < NV2A_VSH_SLOTS && !probe_bits(code[last], 3, 0, 1); ++last) { }
    if (!code || last >= NV2A_VSH_SLOTS) {
        p->kind = IP_ODD;
        return;
    }
    uint64_t place[3] = {0}, place_bones[3] = {0};
    ProbeLive live = {.temp = {[12] = 15}};
    probe_trace(p, code, start, last, live, place, place_bones);
    memcpy(p->rows, place, sizeof place);
    memcpy(p->bones, place_bones, sizeof place_bones);
    live = (ProbeLive){.address = 0};
    memset(live.out + 1, 15, 15);
    probe_trace(p, code, start, last, live, p->rows, p->bones);
    if (p->kind == IP_ODD) return;
    /* All four rows of one matrix. A palette program also reads c[96] for
     * its last weight, so the later base is tried first. */
    p->base = probe_run(place, 97) == 4 ? 97 : probe_run(place, 96) == 4 ? 96 : 0;
    if (!p->base) {
        p->kind = IP_FLAT;
        return;
    }
    for (uint32_t pc = start; pc <= last; ++pc)
        if (probe_bits(code[pc], 1, 21, 4) == 7 && probe_bits(code[pc], 1, 13, 8) == p->base &&
            !probe_bits(code[pc], 3, 1, 1)) p->dots = 1;
    p->kind = place_bones[0] | place_bones[1] | place_bones[2] ? IP_SKINNED : IP_RIGID;
    if (p->kind == IP_SKINNED && !p->n_index) p->kind = IP_ODD;
}

static unsigned probe_program(void)
{
    uint32_t hash = nv2a_vsh_program_hash();
    for (unsigned i = hash % IP_PROGRAMS, n = 0; n < IP_PROGRAMS; ++n, i = (i + 1) % IP_PROGRAMS) {
        ProbeProgram *p = &probe.program[i];
        if (p->hash == hash && p->kind) return i;
        if (p->kind) continue;
        if (probe.n_program == IP_PROGRAMS - 1) break;
        ++probe.n_program;
        p->hash = hash;
        probe_classify(p);
        return i;
    }
    return IP_NONE;
}

/* ---- Capture ------------------------------------------------------------ */

/* Evenly spread, the first and the last included. */
static uint32_t probe_pick(uint32_t i, uint32_t n, uint32_t count)
{
    return n < 2 ? 0 : (uint32_t)((uint64_t)i * (count - 1) / (n - 1));
}

static void probe_streams(ProbeDraw *d, const float *vertices, uint32_t count, unsigned pitch)
{
    uint32_t n = count < IP_SPREAD ? count : IP_SPREAD;
    d->position = d->rest = n;
    for (uint32_t i = 0; i < n; ++i) {
        const float *v = vertices + (size_t)probe_pick(i, n, count) * pitch;
        d->position = probe_hash(d->position, v, 16);
        d->rest = probe_hash(d->rest, v + 4, (pitch - 4) * sizeof(float));
    }
    for (uint32_t i = 0; i < IP_POINTS; ++i)
        memcpy(d->point[i], vertices + (size_t)probe_pick(i, IP_POINTS, count) * pitch, 16);
}

/* Packed vertices as the renderer is about to copy them, before the RHW
 * rebase touches them, with the constants of the same draw. */
static void probe_mesh(const float *vertices, uint32_t count, uint32_t used,
                       const uint16_t *indices, uint32_t n_indices)
{
    ProbeDraw *d = probe.open;
    ProbeStep *s = &probe.step[probe.at];
    if (!d || !count) return;
    unsigned pitch = used ? 4u * (unsigned)__builtin_popcount(used) : 4u;
    probe_streams(d, vertices, count, pitch);
    d->order = n_indices;
    for (uint32_t i = 0; i < IP_SPREAD && n_indices; ++i)
        d->order = probe_mix(d->order, indices[probe_pick(i, IP_SPREAD, n_indices)]);
    d->vertices = count;
    d->indices = n_indices;
    d->key = probe_mix(d->key, count);
    d->program = (uint16_t)probe_program();
    d->kind = IP_ODD;
    if (d->program == IP_NONE) return;

    const ProbeProgram *p = &probe.program[d->program];
    uint32_t revision;
    const float (*bank)[4] = (const float (*)[4])nv2a_vsh_constants(&revision);
    d->kind = p->kind;
    if (!s->count[IPS_banks] || revision != s->revision) ++s->count[IPS_banks];
    s->revision = revision;
    memcpy(d->rows, p->rows, sizeof d->rows);
    if (p->kind == IP_SKINNED) {
        uint64_t slot[3] = {0};
        unsigned column[4] = {0};
        for (unsigned i = 0; i < p->n_index; ++i) {
            if (!(used & (1u << p->input[i]))) {
                d->kind = IP_ODD;
                return;
            }
            column[i] = 4u * (unsigned)__builtin_popcount(used & ((1u << p->input[i]) - 1u)) + p->part[i];
        }
        for (uint32_t v = 0; v < count; ++v)
            for (unsigned i = 0; i < p->n_index; ++i) {
                const int a = interp_palette_row(vertices[(size_t)v * pitch + column[i]]);
                if (a >= 0) slot[a >> 6] |= UINT64_C(1) << (a & 63);
            }
        for (unsigned a = 0; a < 192; ++a) {
            if (!((slot[a >> 6] >> (a & 63)) & 1u)) continue;
            for (unsigned k = 0; k < 3; ++k)
                for (uint64_t left = p->bones[k]; left; left &= left - 1) {
                    unsigned row = k * 64u + (unsigned)__builtin_ctzll(left) + a;
                    if (row >= 96 && (row -= 96) < NV2A_VSH_CONSTANTS)
                        d->rows[row >> 6] |= UINT64_C(1) << (row & 63);
                }
        }
        /* One bone per point is enough: a weighted vertex lies between the
         * places its bones give it, so its error cannot be larger. */
        for (unsigned i = 0; i < IP_POINTS; ++i) {
            float a = vertices[(size_t)probe_pick(i, IP_POINTS, count) * pitch + column[p->n_index - 1]];
            d->bone[i] = (int16_t)interp_bone_row(a);
        }
    }
    d->first_row = s->n_rows;
    unsigned need = (unsigned)(__builtin_popcountll(d->rows[0]) + __builtin_popcountll(d->rows[1]) +
                               __builtin_popcountll(d->rows[2]));
    if (s->n_rows + need > IP_ROWS) {
        ++probe.lost;
        d->kind = IP_ODD;
        return;
    }
    for (unsigned k = 0; k < 3; ++k)
        for (uint64_t left = d->rows[k]; left; left &= left - 1)
            memcpy(s->row[s->n_rows++], bank[k * 64u + (unsigned)__builtin_ctzll(left)], 16);
    d->n_rows = need;
}

/* The compatibility path: vertices already in screen space. */
static void probe_screen(const PgraphReadyVertex *vertices, uint32_t count)
{
    ProbeDraw *d = probe.open;
    _Static_assert(sizeof *vertices % 8 == 0 && sizeof *vertices > 16, "sampled as floats");
    if (!d || !count) return;
    probe_streams(d, (const float *)vertices, count, sizeof *vertices / sizeof(float));
    d->order = d->indices = 0;
    d->vertices = count;
    d->key = probe_mix(d->soft, count);
    d->program = IP_NONE;
    d->kind = IP_SCREEN;
}

/* ---- Comparison ---------------------------------------------------------- */

static const float *probe_row(const ProbeStep *s, const ProbeDraw *d, unsigned row)
{
    unsigned at = d->first_row;
    if (row >= NV2A_VSH_CONSTANTS || !((d->rows[row >> 6] >> (row & 63)) & 1u)) return NULL;
    for (unsigned k = 0; k < row >> 6; ++k) at += (unsigned)__builtin_popcountll(d->rows[k]);
    at += (unsigned)__builtin_popcountll(d->rows[row >> 6] & ((UINT64_C(1) << (row & 63)) - 1));
    return s->row[at];
}

static float probe_dot3(const float *a, const float *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }

/* Screen position of one sampled vertex, halfway between two draws. With the
 * same draw twice it is the original position. */
static int probe_place(const ProbeStep *sa, const ProbeDraw *a, const ProbeStep *sb, const ProbeDraw *b,
                       unsigned i, float out[2])
{
    float v[4], clip[4] = {0};
    for (unsigned k = 0; k < 4; ++k) v[k] = 0.5f * (a->point[i][k] + b->point[i][k]);
    if (a->kind == IP_SCREEN) {
        out[0] = v[0];
        out[1] = v[1];
        return out[0] == out[0] && out[1] == out[1];
    }
    const ProbeProgram *p = &probe.program[a->program];
    if (a->kind == IP_SKINNED) {
        float moved[3];
        if (a->bone[i] < 0 || a->bone[i] != b->bone[i]) return 0;
        for (unsigned r = 0; r < 3; ++r) {
            const float *x = probe_row(sa, a, (unsigned)a->bone[i] + r);
            const float *y = probe_row(sb, b, (unsigned)a->bone[i] + r);
            if (!x || !y) return 0;
            moved[r] = 0;
            for (unsigned k = 0; k < 4; ++k) moved[r] += 0.5f * (x[k] + y[k]) * v[k];
        }
        memcpy(v, moved, sizeof moved);
    } else if (a->kind != IP_RIGID) return 0;
    for (unsigned r = 0; r < 4; ++r) {
        const float *x = probe_row(sa, a, p->base + r), *y = probe_row(sb, b, p->base + r);
        if (!x || !y) return 0;
        for (unsigned k = 0; k < 4; ++k) {
            float m = 0.5f * (x[k] + y[k]);
            if (p->dots) clip[r] += m * v[k];
            else clip[k] += m * v[r];
        }
    }
    const float *scale = probe_row(sb, b, 58);
    if (!(clip[3] > 1e-6f)) return 0;
    out[0] = clip[0] / clip[3];
    out[1] = clip[1] / clip[3];
    if (!(fabsf(out[0]) < 1.5f && fabsf(out[1]) < 1.5f)) return 0;
    out[0] *= scale ? fabsf(scale[0]) : 320.0f;
    out[1] *= scale ? fabsf(scale[1]) : 240.0f;
    return 1;
}

static const float ip_bin[IP_BINS - 1] = {.25f, .5f, 1.f, 2.f, 4.f, 8.f, 16.f};
static void probe_bin(uint64_t bins[IP_BINS], uint64_t *peak, float value)
{
    unsigned i = 0;
    while (i < IP_BINS - 1 && value >= ip_bin[i]) ++i;
    ++bins[i];
    uint64_t hundredths = value < 1e6f ? (uint64_t)(value * 100.0f) : UINT64_C(100000000);
    if (hundredths > *peak) *peak = hundredths;
}

static float probe_angle(float cosine)
{
    return cosine >= 1.0f ? 0.0f : cosine <= -1.0f ? 180.0f : acosf(cosine) * 57.29578f;
}

/* How far the composed matrix turned, from its depth and horizontal axes. */
static float probe_turn(const ProbeProgram *p, const float *a[4], const float *b[4], int *zoom)
{
    float cosine = 1.0f, length[2][2];
    for (unsigned axis = 0; axis < 2; ++axis) {
        unsigned c = axis ? 0 : 3;
        float x[3], y[3];
        for (unsigned r = 0; r < 3; ++r) {
            x[r] = p->dots ? a[c][r] : a[r][c];
            y[r] = p->dots ? b[c][r] : b[r][c];
        }
        length[0][axis] = sqrtf(probe_dot3(x, x));
        length[1][axis] = sqrtf(probe_dot3(y, y));
        float d = length[0][axis] * length[1][axis];
        if (!(d > 0.0f)) return 0.0f;
        d = probe_dot3(x, y) / d;
        if (d < cosine) cosine = d;
    }
    float before = length[0][1] / length[0][0], after = length[1][1] / length[1][0];
    *zoom = fabsf(after - before) > 0.002f * before;
    return probe_angle(cosine);
}

static int probe_orthogonal(const float *r[3])
{
    float n = probe_dot3(r[0], r[0]);
    return n > 0.0f && fabsf(probe_dot3(r[1], r[1]) - n) < 0.04f * n &&
           fabsf(probe_dot3(r[2], r[2]) - n) < 0.04f * n && fabsf(probe_dot3(r[0], r[1])) < 0.02f * n &&
           fabsf(probe_dot3(r[0], r[2])) < 0.02f * n && fabsf(probe_dot3(r[1], r[2])) < 0.02f * n;
}

/* a and b are the same draw in consecutive steps. Returns its turn. */
static float probe_pair(const ProbeStep *past, const ProbeStep *before, const ProbeStep *now,
                        const ProbeDraw *a, const ProbeDraw *b)
{
    ProbeSums *sum = &probe.now.sum;
    ProbePeaks *peak = &probe.now.peak;
    uint64_t *n = sum->draw[b->list * 2u + (b->actor != 0)][now->cut];
    float turn = 0.0f;
    int moved = a->position != b->position;
    ++n[IPD_matched];
    n[IPD_pos_changed] += moved;
    n[IPD_attr_changed] += !moved && a->rest != b->rest;
    n[IPD_index_changed] += a->order != b->order;
    n[IPD_inlined] += b->inlined;
    n[IPD_texture_moved] += a->textures != b->textures;
    switch (b->kind) {
    case IP_FLAT: ++n[IPD_flat]; break;
    case IP_RIGID: ++n[IPD_rigid]; break;
    case IP_SKINNED: ++n[IPD_skinned]; break;
    case IP_SCREEN: ++n[IPD_screen]; break;
    default: ++n[IPD_odd]; break;
    }
    if (a->kind != b->kind || a->program != b->program) return 0.0f;
    ProbeProgram *p = b->program == IP_NONE ? NULL : &probe.program[b->program];
    if (p) {
        ++p->draws;
        p->vertices += moved;
    }
    if (p && b->kind != IP_ODD) {
        if (memcmp(a->rows, b->rows, sizeof a->rows)) {
            ++n[IPD_palette_set];
            return 0.0f;
        }
        int changed[IP_ROLES] = {0};
        unsigned at = 0, run = 0;
        const float *ra[3] = {0}, *rb[3] = {0};
        unsigned expected = 0;
        for (unsigned k = 0; k < 3; ++k)
            for (uint64_t left = b->rows[k]; left; left &= left - 1, ++at) {
                unsigned row = k * 64u + (unsigned)__builtin_ctzll(left);
                const float *x = before->row[a->first_row + at], *y = now->row[b->first_row + at];
                unsigned role = row == 58 || row == 59 ? IP_VIEWPORT :
                                p->base && row >= p->base && row < p->base + 4u ? IP_MATRIX :
                                (p->rows[k] >> (row & 63)) & 1u ? IP_SHADE : IP_BONE;
                ++probe.reg[role][row].reads;
                if (memcmp(x, y, 16)) {
                    changed[role] = 1;
                    ++probe.reg[role][row].changed;
                    for (unsigned c = 0; c < 4; ++c) {
                        float d = fabsf(x[c] - y[c]);
                        if (d > probe.reg[role][row].most) probe.reg[role][row].most = d;
                    }
                }
                if (role != IP_BONE) continue;
                /* Bones are three consecutive rows. */
                if (row != expected) run = 0;
                expected = row + 1;
                ra[run] = x;
                rb[run] = y;
                if (++run == 3) {
                    run = 0;
                    ++n[IPD_bones];
                    n[IPD_bones_changed] += memcmp(ra[0], rb[0], 16) || memcmp(ra[1], rb[1], 16) ||
                                            memcmp(ra[2], rb[2], 16);
                    n[IPD_bones_rigid] += probe_orthogonal(ra) && probe_orthogonal(rb);
                }
            }
        n[IPD_matrix_changed] += changed[IP_MATRIX];
        n[IPD_palette_changed] += changed[IP_BONE];
        n[IPD_viewport_changed] += changed[IP_VIEWPORT];
        n[IPD_other_changed] += changed[IP_SHADE];
        p->matrix += changed[IP_MATRIX];
        p->palette += changed[IP_BONE];
        p->shade += changed[IP_SHADE];
        if (changed[IP_MATRIX]) {
            const float *x[4], *y[4];
            int zoom = 0;
            for (unsigned r = 0; r < 4; ++r) {
                x[r] = probe_row(before, a, p->base + r);
                y[r] = probe_row(now, b, p->base + r);
            }
            turn = probe_turn(p, x, y, &zoom);
            n[IPD_zoom] += zoom;
            ++n[turn < 1.f ? IPD_turn1 : turn < 5.f ? IPD_turn5 : turn < 15.f ? IPD_turn15 :
                turn < 33.f ? IPD_turn33 : IPD_turn_more];
            if (!now->cut) {
                uint64_t hundredths = (uint64_t)(turn * 100.0f);
                if (hundredths > peak->turn) peak->turn = hundredths;
                if (turn > p->turn) p->turn = turn;
            }
        }
    }
    if (now->cut) return turn;
    /* Motion of the original steps, and how well the halfway blend of the
     * steps on both sides predicts the middle one. The real blend spans one
     * step instead of two, so smooth motion errs about a quarter of this. */
    const ProbeDraw *old = !before->cut && a->match != IP_NONE ? &past->draw[a->match] : NULL;
    if (old && (old->kind != b->kind || old->program != b->program ||
                memcmp(old->rows, b->rows, sizeof b->rows))) old = NULL;
    float step = -1.0f, error = -1.0f;
    for (unsigned i = 0; i < IP_POINTS; ++i) {
        float x[2], y[2], half[2], d;
        if (!probe_place(before, a, before, a, i, x)) continue;
        if (probe_place(now, b, now, b, i, y)) {
            d = hypotf(x[0] - y[0], x[1] - y[1]);
            if (d > step) step = d;
        }
        if (old && probe_place(past, old, now, b, i, half)) {
            d = hypotf(x[0] - half[0], x[1] - half[1]);
            if (d > error) error = d;
        }
    }
    /* Vertices rewritten by the guest are the last class, whatever the program. */
    unsigned kind = moved && b->kind != IP_SCREEN ? IP_KINDS : b->kind;
    if (step >= 0.0f) probe_bin(sum->moved[kind], &peak->moved[kind], step);
    if (error >= 0.0f) {
        probe_bin(sum->error[kind], &peak->error[kind], error);
        if (p && error > p->error) p->error = error;
    }
    return turn;
}

static void probe_missed(const ProbeStep *now, const ProbeDraw *d, unsigned kind, uint32_t before, uint32_t after)
{
    /* At most three examples from one sequence, and one kind at a time. */
    unsigned here = 0;
    if (probe.n_miss == IP_MISSES) return;
    for (unsigned i = probe.shown_miss; i < probe.n_miss; ++i) {
        const ProbeMiss *m = &probe.miss[i];
        if (m->sequence == probe.now.sequence && (++here == 3 || (m->kind == kind && m->list == d->list))) return;
    }
    probe.miss[probe.n_miss++] = (ProbeMiss){.sequence = probe.now.sequence, .update = now->update,
        .hash = d->program == IP_NONE ? 0 : probe.program[d->program].hash, .before = before, .after = after,
        .list = d->list, .actor = d->actor, .kind = (uint8_t)kind, .cut = (uint8_t)now->cut};
}

/* Align one view and pass of two steps. Greedy with a bounded look ahead: a
 * long insertion is reported as such, never searched to the end. */
static int probe_list(const ProbeStep *past, ProbeStep *before, ProbeStep *now, unsigned list)
{
    static uint16_t ia[IP_DRAWS], ib[IP_DRAWS], lost[IP_DRAWS], chain[IP_DRAWS], bucket[512];
    uint64_t *n = probe.now.sum.list[list][now->cut];
    uint32_t na = 0, nb = 0, i = 0, j = 0, n_lost = 0, recount = 0, matched = 0, fresh = 0, again = 0;
    uint32_t still = 0, turned = 0;
    for (uint16_t k = before->head[list]; k != IP_NONE; k = before->draw[k].next) ia[na++] = k;
    for (uint16_t k = now->head[list]; k != IP_NONE; k = now->draw[k].next) ib[nb++] = k;
    if (!na && !nb) return 1;
    static uint16_t added[IP_DRAWS];
    while (i < na && j < nb) {
        const ProbeDraw *a = &before->draw[ia[i]];
        ProbeDraw *b = &now->draw[ib[j]];
        if (a->key == b->key) {
            b->match = ia[i];
            float turn = probe_pair(past, before, now, a, b);
            if (!b->actor && b->kind == IP_RIGID) {
                ++still;
                turned += turn > 10.0f;
            }
            ++matched, ++i, ++j;
            continue;
        }
        int same = a->soft == b->soft;
        unsigned d = 1;
        if (!same || (i + 1 < na && j + 1 < nb && before->draw[ia[i + 1]].key != now->draw[ib[j + 1]].key)) {
            for (; d <= IP_WINDOW; ++d) {
                if (j + d < nb && now->draw[ib[j + d]].key == a->key) {
                    for (; d; --d) added[fresh++] = ib[j++];
                    break;
                }
                if (i + d < na && before->draw[ia[i + d]].key == b->key) {
                    for (; d; --d) lost[n_lost++] = ia[i++];
                    break;
                }
            }
            if (!d) continue;
        }
        if (same) {
            probe_missed(now, b, 0, a->vertices, b->vertices);
            ++recount;
        } else {
            lost[n_lost++] = ia[i];
            added[fresh++] = ib[j];
        }
        ++i, ++j;
    }
    while (i < na) lost[n_lost++] = ia[i++];
    while (j < nb) added[fresh++] = ib[j++];
    if (n_lost && fresh) {
        memset(bucket, 0xff, sizeof bucket);
        for (uint32_t k = 0; k < n_lost; ++k) {
            uint16_t *slot = &bucket[before->draw[lost[k]].key & 511u];
            chain[k] = *slot;
            *slot = (uint16_t)k;
        }
        for (uint32_t k = 0; k < fresh; ++k)
            for (uint16_t *slot = &bucket[now->draw[added[k]].key & 511u]; *slot != IP_NONE; slot = &chain[*slot])
                if (before->draw[lost[*slot]].key == now->draw[added[k]].key) {
                    lost[*slot] = IP_NONE;
                    *slot = chain[*slot];
                    added[k] = IP_NONE;
                    ++again;
                    break;
                }
    }
    for (uint32_t k = 0; k < fresh; ++k)
        if (added[k] != IP_NONE) {
            probe_missed(now, &now->draw[added[k]], 1, 0, now->draw[added[k]].vertices);
            break;
        }
    for (uint32_t k = 0; fresh == again && k < n_lost; ++k)
        if (lost[k] != IP_NONE) {
            probe_missed(now, &before->draw[lost[k]], 2, before->draw[lost[k]].vertices, 0);
            break;
        }
    int exact = na == nb && matched == nb;
    ++n[IPL_pairs];
    n[IPL_exact] += exact;
    n[IPL_jumps] += still >= 4 && turned * 2 > still;
    n[IPL_draws] += nb;
    n[IPL_matched] += matched;
    n[IPL_recount] += recount;
    n[IPL_extra] += fresh - again;
    n[IPL_missing] += n_lost - again;
    n[IPL_reorder] += again;
    return exact;
}

/* The pan over the stadium comes before the first tagged update of a match.
 * Its images are told apart by the guest flip. Nothing marks its cuts: there
 * each step prints its own line, and a cut shows in the distances. */
static const PcFrameTag *probe_tag(void)
{
    static PcFrameTag pan;
    static int over;
    const PcFrameTag *t = &batch_tag;
    if (t->valid & PC_TAG_HAS_SEQUENCE) over = 1;
    if (over || (t->valid & PC_TAG_HAS_PHASE && t->phase != PC_TAG_PHASE_UNKNOWN) ||
        pc_frame_callbacks()->pan_source != PC_FRAME_PAN_MATCH) return t;
    pan.valid = PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    pan.phase = PC_TAG_PHASE_INTRO;
    pan.sequence = UINT32_MAX;
    pan.update = s_gpu.flips;
    return &pan;
}

static int probe_wanted(const PcFrameTag *t)
{
    if (pc_frame_callbacks()->pan_source == PC_FRAME_PAN_TRAINING) return pc_frame_training_draw(t);
    return t->phase == PC_TAG_PHASE_REPLAY || t->phase == PC_TAG_PHASE_REACTION || t->phase == PC_TAG_PHASE_INTRO;
}

static void probe_step_line(const ProbeStep *now, const ProbeSums *old, const ProbeSums *sum)
{
    uint64_t matched = 0, moved[IP_BINS] = {0}, error[IP_BINS] = {0};
    for (unsigned i = 0; i < IP_LISTS; ++i)
        for (unsigned c = 0; c < 2; ++c) matched += sum->list[i][c][IPL_matched] - old->list[i][c][IPL_matched];
    for (unsigned k = 0; k <= IP_KINDS; ++k)
        for (unsigned i = 0; i < IP_BINS; ++i) {
            moved[i] += sum->moved[k][i] - old->moved[k][i];
            error[i] += sum->error[k][i] - old->error[k][i];
        }
    fprintf(stderr, "[INTERP-PROBE] pan flip=%u draws=%u matched=%llu step_px=", now->update, now->n,
            (unsigned long long)matched);
    for (unsigned i = 0; i < IP_BINS; ++i) fprintf(stderr, "%s%llu", i ? "," : "", (unsigned long long)moved[i]);
    fprintf(stderr, " error_px=");
    for (unsigned i = 0; i < IP_BINS; ++i) fprintf(stderr, "%s%llu", i ? "," : "", (unsigned long long)error[i]);
    fputc('\n', stderr);
}

static int probe_take(void)
{
    int expected = COST_FREE;
    return atomic_compare_exchange_strong(&cost_owner, &expected, COST_ADDING);
}

/* All draws of the current step are in. Compare it and make room. */
static void probe_settle(void)
{
    ProbeStep *now = &probe.step[probe.at];
    ProbeStep *before = &probe.step[(probe.at + IP_STEPS - 1) % IP_STEPS];
    const ProbeStep *past = &probe.step[(probe.at + IP_STEPS - 2) % IP_STEPS];
    if (!now->n || !probe_take()) return;
    uint64_t start = pc_commands_now();
    ProbeSums *sum = &probe.now.sum;
    static ProbeSums old;
    const int pan = probe.now.phase == PC_TAG_PHASE_INTRO || probe.now.phase == PC_TAG_PHASE_LOAD ||
                    probe.now.phase == PC_TAG_PHASE_INPUT_WAIT;
    if (pan) old = *sum;
    uint32_t gap = now->update - before->update;
    /* An update can be consumed without an image of its own. */
    if (before->n && gap - 1 < 2) {
        int exact = 1;
        now->cut = (now->flags & PC_TAG_DISCONTINUITY) || now->shot != before->shot || now->views != before->views;
        for (unsigned i = 0; i < IP_LISTS; ++i) exact &= probe_list(past, before, now, i);
        ++now->count[now->cut ? IPS_cut : IPS_within];
        now->count[now->cut ? IPS_cut_exact : IPS_within_exact] += exact;
    } else {
        now->cut = 1;
        now->count[IPS_skipped] += before->n != 0;
    }
    if (pan) probe_step_line(now, &old, sum);
    now->count[IPS_steps] = 1;
    now->count[IPS_draws] = now->n;
    now->count[IPS_bank_bytes] = now->count[IPS_banks] * NV2A_VSH_CONSTANTS * 16u;
    now->count[IPS_row_bytes] = now->n_rows * 16u;
    now->count[IPS_clears] = s_gpu.clears - now->clears;
    now->count[IPS_loose] = probe.loose;
    now->count[IPS_lost] = probe.lost;
    probe.loose = probe.lost = 0;
    uint64_t end = pc_commands_now();
    if (start != PC_FRAME_NS_UNKNOWN && end != PC_FRAME_NS_UNKNOWN && end > start)
        now->count[IPS_probe_ns] += end - start;
    for (unsigned i = 0; i < IPS_COUNT; ++i) {
        sum->step[i] += now->count[i];
        if (now->count[i] > probe.now.peak.step[i]) probe.now.peak.step[i] = now->count[i];
    }
    if (now->views > probe.now.peak.views) probe.now.peak.views = now->views;
    atomic_store(&cost_owner, COST_FREE);
    probe.at = (probe.at + 1) % IP_STEPS;
    probe.step[probe.at].n = 0;
}

/* Every member of these two is a uint64_t. */
static void probe_merge(ProbeScope *to, const ProbeScope *from)
{
    uint64_t *a = (uint64_t *)&to->sum, *c = (uint64_t *)&to->peak;
    const uint64_t *b = (const uint64_t *)&from->sum, *d = (const uint64_t *)&from->peak;
    for (size_t i = 0; i < sizeof to->sum / sizeof *a; ++i) a[i] += b[i];
    for (size_t i = 0; i < sizeof to->peak / sizeof *c; ++i) if (d[i] > c[i]) c[i] = d[i];
    ++to->count;
    to->phase = from->phase;
}

static void probe_finish(void)
{
    probe_settle();
    probe.closing = 0;
    for (unsigned i = 0; i < IP_STEPS; ++i) probe.step[i].n = 0;
    if (!probe_take()) return;
    if (!probe.now.sum.step[IPS_steps]) {
        probe.now.sequence = 0;
        atomic_store(&cost_owner, COST_FREE);
        return;
    }
    probe_merge(&probe.total[probe.now.phase != PC_TAG_PHASE_REPLAY], &probe.now);
    probe.ready = probe.now;
    probe.print = 1;
    ++probe.ended;
    memset(&probe.now, 0, sizeof probe.now);
    atomic_store(&cost_owner, COST_FREE);
}

/* The signature of the batch about to be drawn. No addresses: dynamic streams
 * and targets rotate. The counts are left out, so the same object with another
 * count is known. sized: with the size of what it can cover, which grows while
 * a window of a replay comes in. Only the diagnostic and the ball
 * need a separate signature of the four texture addresses. */
static uint64_t probe_signature(unsigned list, unsigned actor, unsigned inlined, int sized, uint32_t *textures)
{
    uint32_t word[48], n = 0;
    word[n++] = list | actor << 8 | inlined << 16;
    word[n++] = s_gpu.prim;
    word[n++] = nv2a_vsh_active() ? nv2a_vsh_program_hash() : 0;
    word[n++] = sized ? s_gpu.clip_w | s_gpu.clip_h << 16 : 0;
    word[n++] = s_gpu.format;
    word[n++] = (uint32_t)interp_depth_only(s_gpu.format, s_gpu.color_offset);
    word[n++] = s_gpu.blend_enable | s_gpu.depth_test << 1 | s_gpu.depth_mask << 2 | s_gpu.alpha_test << 3;
    word[n++] = s_gpu.blend_sfactor | s_gpu.blend_dfactor << 16;
    word[n++] = s_gpu.blend_equation;
    word[n++] = s_gpu.depth_func | s_gpu.alpha_func << 16;
    word[n++] = s_gpu.color_mask;
    for (unsigned i = 0; i < 4; ++i) {
        const Texture *x = &s_gpu.texs[i];
        word[n++] = x->valid ? x->width | x->height << 16 : 0;
        word[n++] = x->valid ? x->color : 0;
    }
    if (textures) {
        uint32_t addresses = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const Texture *x = &s_gpu.texs[i];
            addresses = (uint32_t)probe_mix(addresses, x->valid ? x->offset : 0);
        }
        *textures = addresses;
    }
    for (unsigned a = 0; a < NV_VERTEX_ATTRS; ++a)
        word[n++] = s_gpu.attr[a].size ? a << 28 | s_gpu.attr[a].type << 24 | s_gpu.attr[a].size << 16 |
                                         (s_gpu.attr[a].stride & 0xffffu) : 0;
    return probe_hash(n, word, n * sizeof *word);
}

/* Before a draw: open a record for it if its image can be compared. */
static void probe_begin(void)
{
    const PcFrameTag *t;
    const uint32_t need = PC_TAG_HAS_PHASE | PC_TAG_HAS_SEQUENCE | PC_TAG_HAS_UPDATE;
    probe.open = NULL;
    if (!probe_on()) return;
    t = probe_tag();
    if (!probe_wanted(t)) return;
    if ((t->valid & need) != need || (t->flags & PC_TAG_MIXED)) {
        ++probe.loose;
        return;
    }
    if (probe.now.sequence != t->sequence || probe.now.phase != t->phase) {
        probe_finish();
        if (!probe_take()) return;
        probe.now.sequence = t->sequence;
        probe.now.phase = t->phase;
        atomic_store(&cost_owner, COST_FREE);
    }
    ProbeStep *s = &probe.step[probe.at];
    if (s->n && s->update != t->update) {
        probe_settle();
        s = &probe.step[probe.at];
        s->n = 0;   /* also when the summaries are already sealed */
    }
    if (!s->n) {
        s->n_rows = s->shot = s->views = s->flags = s->revision = s->target = 0;
        s->update = t->update;
        s->clears = s_gpu.clears;
        s->cut = 0;
        memset(s->count, 0, sizeof s->count);
        memset(s->head, 0xff, sizeof s->head);
        memset(s->tail, 0xff, sizeof s->tail);
    }
    if (s->n == IP_DRAWS) {
        ++probe.lost;
        return;
    }
    unsigned view = t->valid & PC_TAG_HAS_VIEW && t->view < IP_VIEWS - 1 ? t->view : IP_VIEWS - 1;
    unsigned pass = t->valid & PC_TAG_HAS_PASS ? t->pass < IP_PASSES ? t->pass : IP_PASSES - 1 : 0;
    if (t->pass >= PC_TAG_PASS_TRAINING_MODEL && t->pass < PC_TAG_PASS_TRAINING_END) pass = PC_TAG_PASS_SCENE;
    if (t->pass >= PC_TAG_PASS_BALL_CAST && t->pass <= PC_TAG_PASS_BALL_CAST_HELD)
        pass = t->pass == PC_TAG_PASS_BALL_CAST_HELD ? PC_TAG_PASS_BALL_SHADOW_HELD : PC_TAG_PASS_BALL_SHADOW;
    ProbeDraw *d = &s->draw[s->n];
    memset(d, 0, sizeof *d);
    d->next = d->match = d->program = IP_NONE;
    d->list = (uint8_t)(view * IP_PASSES + pass);
    d->actor = (uint8_t)(t->valid & PC_TAG_HAS_ACTOR ? t->actor : 0);
    d->inlined = s_gpu.imm_count || s_gpu.inline_count;
    if (t->shot > s->shot) s->shot = t->shot;
    if (t->view_count > s->views) s->views = t->view_count;
    s->flags |= t->flags;

    d->soft = probe_signature(d->list, d->actor, d->inlined, 1, &d->textures);
    d->key = probe_mix(d->soft, (uint64_t)s_gpu.idx_count << 32 | (s_gpu.imm_count + s_gpu.inline_count));
    probe.open = d;
}

/* After the draw. One that reached no renderer has nothing to replay. */
static void probe_end(int drawn)
{
    ProbeDraw *d = probe.open;
    ProbeStep *s = &probe.step[probe.at];
    probe.open = NULL;
    if (!d) return;
    if (!drawn || !d->vertices) {
        s->n_rows -= d->n_rows;
        return;
    }
    uint16_t at = (uint16_t)s->n++;
    if (s->tail[d->list] == IP_NONE) s->head[d->list] = at;
    else s->draw[s->tail[d->list]].next = at;
    s->tail[d->list] = at;
    uint32_t target = s_gpu.color_offset ^ s_gpu.zeta_offset * 31u ^ s_gpu.clip_w << 8;
    s->count[IPS_targets] += !at || target != s->target;
    s->target = target;
    s->count[IPS_vertices] += d->vertices;
    s->count[IPS_index_bytes] += d->indices * 2u;
    s->count[IPS_screen_draws] += d->kind == IP_SCREEN;
}

static uint64_t probe_since(uint64_t start)
{
    uint64_t now = pc_commands_now();
    return now != PC_FRAME_NS_UNKNOWN && now > start ? now - start : 0;
}

/* The two hooks around a batch. Their own cost is sampled, one in sixteen. */
static uint64_t probe_clock;
static void probe_enter(void)
{
    uint64_t start = 0;
    probe_clock = 0;
    if (probe_on() && probe_wanted(probe_tag()) && !(++probe.sampled & 15u)) start = pc_commands_now();
    probe_begin();
    /* The first draw of a step also compared the last one, which timed itself. */
    if (start && probe.step[probe.at].n) probe_clock = probe_since(start);
}

static void probe_leave(int drawn)
{
    if (probe.open) probe.step[probe.at].count[IPS_probe_ns] += probe_clock * 16u;
    probe_end(drawn);
    probe_clock = 0;
}

static void probe_take_mesh(const float *vertices, uint32_t count, uint32_t used,
                            const uint16_t *indices, uint32_t n_indices)
{
    uint64_t start = probe_clock ? pc_commands_now() : 0;
    probe_mesh(vertices, count, used, indices, n_indices);
    probe.step[probe.at].count[IPS_vertex_bytes] += (uint64_t)count * 16u *
        (used ? (unsigned)__builtin_popcount(used) : 1u);
    if (start) probe_clock += probe_since(start);
}

/* An image of another phase ends the sequence. Its last step is compared
 * after the present, not before it. */
static void probe_frame(const PcFrameTag *tag)
{
    if (probe.now.sequence && probe.now.phase != PC_TAG_PHASE_INTRO && tag->valid & PC_TAG_HAS_PHASE && tag->phase != PC_TAG_PHASE_WIPE &&
        (tag->phase != probe.now.phase || tag->sequence != probe.now.sequence)) probe.closing = 1;
}

/* ---- Summaries ----------------------------------------------------------- */

static void probe_fields(char *text, size_t size, const char *const *names, const uint64_t *value, unsigned count)
{
    size_t used = 0;
    text[0] = 0;
    for (unsigned i = 0; i < count; ++i) {
        int n = snprintf(text + used, size - used, " %s=%llu", names[i], (unsigned long long)value[i]);
        if (n < 0 || (size_t)n >= size - used) break;
        used += (size_t)n;
    }
}

static void probe_label(char *text, size_t size, const ProbeScope *s, int total)
{
    PcFrameTag worker;
    pc_frame_tag_init(&worker);
    snprintf(text, size, "generation=%u image=%u scope=%s phase=%s %s=%u", worker.generation, worker.image,
             total ? "worker" : "sequence", s->phase == PC_TAG_PHASE_REPLAY ? "replay" :
             s->phase == PC_TAG_PHASE_LOAD ? "training-load" : s->phase == PC_TAG_PHASE_INPUT_WAIT ? "training-wait" :
             s->phase == PC_TAG_PHASE_INTRO ? "pan" :
             pc_frame_callbacks()->pan_source == PC_FRAME_PAN_TRAINING ? "training-result" : "scene",
             total ? "sequences" : "seq", total ? s->count : s->sequence);
}

static void probe_print(const ProbeScope *s, int total)
{
    char who[128], text[1024], most[1024];
    unsigned lines = 0;
    if (!s->sum.step[IPS_steps]) return;
    probe_label(who, sizeof who, s, total);
    probe_fields(text, sizeof text, ip_step_name, s->sum.step, IPS_COUNT);
    fprintf(stderr, "[INTERP-PROBE] steps %s views=%llu%s\n", who, (unsigned long long)s->peak.views, text);
    probe_fields(most, sizeof most, ip_step_name + IPS_draws, s->peak.step + IPS_draws, IPS_COUNT - IPS_draws);
    fprintf(stderr, "[INTERP-PROBE] most %s turn_cdeg=%llu%s\n", who, (unsigned long long)s->peak.turn, most);
    for (unsigned i = 0; i < IP_LISTS; ++i)
        for (unsigned cut = 0; cut < 2; ++cut) {
            const uint64_t *n = s->sum.list[i][cut];
            if (!n[IPL_pairs] || ++lines > 16) continue;
            probe_fields(text, sizeof text, ip_list_name, n, IPL_COUNT);
            fprintf(stderr, "[INTERP-PROBE] list %s view=%u pass=%u at=%s%s\n", who,
                    i / IP_PASSES, i % IP_PASSES, cut ? "cut" : "shot", text);
        }
    lines = 0;
    for (unsigned i = 0; i < IP_LISTS * 2; ++i)
        for (unsigned cut = 0; cut < 2; ++cut) {
            const uint64_t *n = s->sum.draw[i][cut];
            if (!n[IPD_matched] || ++lines > 20) continue;
            probe_fields(text, sizeof text, ip_draw_name, n, IPD_COUNT);
            fprintf(stderr, "[INTERP-PROBE] draw %s view=%u pass=%u actor=%u at=%s%s\n", who,
                    i / 2 / IP_PASSES, i / 2 % IP_PASSES, i & 1, cut ? "cut" : "shot", text);
        }
    for (unsigned k = IP_RIGID; k <= IP_KINDS; ++k) {
        const uint64_t *m = s->sum.moved[k], *e = s->sum.error[k];
        uint64_t any = 0;
        for (unsigned i = 0; i < IP_BINS; ++i) any += m[i] + e[i];
        if (!any) continue;
        fprintf(stderr, "[INTERP-PROBE] blend %s kind=%s"
                " step_px=%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu step_max_cpx=%llu"
                " error_px=%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu error_max_cpx=%llu\n",
                who, k == IP_KINDS ? "rewritten" : ip_kind_name[k],
                (unsigned long long)m[0],(unsigned long long)m[1],(unsigned long long)m[2],(unsigned long long)m[3],
                (unsigned long long)m[4],(unsigned long long)m[5],(unsigned long long)m[6],(unsigned long long)m[7],
                (unsigned long long)s->peak.moved[k],
                (unsigned long long)e[0],(unsigned long long)e[1],(unsigned long long)e[2],(unsigned long long)e[3],
                (unsigned long long)e[4],(unsigned long long)e[5],(unsigned long long)e[6],(unsigned long long)e[7],
                (unsigned long long)s->peak.error[k]);
    }
}

static void probe_misses(void)
{
    static const char *const name[] = {"recount", "extra", "missing"};
    for (; probe.shown_miss < probe.n_miss; ++probe.shown_miss) {
        const ProbeMiss *m = &probe.miss[probe.shown_miss];
        fprintf(stderr, "[INTERP-PROBE] miss seq=%u update=%u at=%s view=%u pass=%u actor=%u kind=%s"
                " program=%08X vertices=%u,%u\n", m->sequence, m->update, m->cut ? "cut" : "shot",
                m->list / IP_PASSES, m->list % IP_PASSES, m->actor, name[m->kind], m->hash, m->before, m->after);
    }
}

/* Totals of the worker so far: constants by role and the busiest programs. */
static void probe_detail(void)
{
    for (unsigned role = 0; role < IP_ROLES; ++role) {
        char text[1400];
        size_t used = 0;
        /* A palette is long and uniform. Everything else is named by row. */
        unsigned width = role == IP_BONE ? 24 : 1;
        text[0] = 0;
        for (unsigned row = 0; row < NV2A_VSH_CONSTANTS; ) {
            uint64_t reads = 0, changed = 0;
            float most = 0.0f;
            unsigned first = row;
            for (; row < first + width; ++row) {
                reads += probe.reg[role][row].reads;
                changed += probe.reg[role][row].changed;
                if (probe.reg[role][row].most > most) most = probe.reg[role][row].most;
            }
            if (!reads) continue;
            int n = snprintf(text + used, sizeof text - used, " %u-%u:%llu/%llu:%.4g", first, row - 1,
                             (unsigned long long)changed, (unsigned long long)reads, (double)most);
            if (n < 0 || (size_t)n >= sizeof text - used) break;
            used += (size_t)n;
        }
        text[used] = 0;
        if (used) fprintf(stderr, "[INTERP-PROBE] rows role=%s%s\n", ip_role_name[role], text);
    }
    uint8_t shown[IP_PROGRAMS] = {0};
    for (unsigned line = 0; line < 20; ++line) {
        unsigned best = IP_PROGRAMS;
        for (unsigned i = 0; i < IP_PROGRAMS; ++i)
            if (!shown[i] && probe.program[i].draws &&
                (best == IP_PROGRAMS || probe.program[i].draws > probe.program[best].draws)) best = i;
        if (best == IP_PROGRAMS) break;
        const ProbeProgram *p = &probe.program[best];
        shown[best] = 1;
        fprintf(stderr, "[INTERP-PROBE] program hash=%08X kind=%s base=%u matched=%u matrix=%u palette=%u"
                " other=%u positions=%u turn_max=%.2f error_max_px=%.2f of=%u\n", p->hash, ip_kind_name[p->kind],
                p->base, p->draws, p->matrix, p->palette, p->shade, p->vertices, (double)p->turn,
                (double)p->error, probe.n_program);
    }
}

/* After the host present has returned. */
static void probe_flush(void)
{
    if (probe.closing) probe_finish();
    if (!probe.print) return;
    probe.print = 0;
    probe_print(&probe.ready, 0);
    probe_misses();
    if (probe.ended == 1 || probe.ended == 4 || probe.ended == 16) probe_detail();
}

/* Shutdown, once the summaries are sealed. */
static void probe_report(void)
{
    if (!probe_on()) return;
    if (!probe.total[0].count && !probe.total[1].count && !probe.now.sum.step[IPS_steps]) {
        fprintf(stderr, "[INTERP-PROBE] none reason=no-replay-or-scene-tags loose=%u\n", probe.loose);
        return;
    }
    probe_print(&probe.now, 0);
    probe_print(&probe.total[0], 1);
    probe_print(&probe.total[1], 1);
    probe_misses();
    probe_detail();
}

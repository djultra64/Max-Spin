/* Whole executor state around one material publication. The reference is the
 * individual method path of this same executor, applied to the same start.
 * Own work: djultra64. */
#include "material_fixture.h"

void fixture_reference_write(uint32_t, uint32_t, uint32_t);

typedef struct {
    __typeof__(s_gpu) gpu;
    uint32_t cmb_c[16], rs[64], tex_reg[64];
    uint16_t cmb_c_known;
    uint8_t tex_set[64];
    PbUnhandled unhandled[PB_EXEC_MAX_UNHANDLED];
    int unhandled_count;
    float point_size;
    PgraphD3D11Stats stats;
} FixtureExecutor;

static FixtureExecutor material_before, material_seen, material_expected;

static void capture_executor(FixtureExecutor *x)
{
    memcpy(&x->gpu, &s_gpu, sizeof s_gpu);
    memcpy(x->cmb_c, s_cmb_c, sizeof s_cmb_c);
    memcpy(x->rs, s_rs, sizeof s_rs);
    memcpy(x->tex_reg, s_tex_reg, sizeof s_tex_reg);
    memcpy(x->tex_set, s_tex_set, sizeof s_tex_set);
    memcpy(x->unhandled, s_unhandled, sizeof s_unhandled);
    x->cmb_c_known = s_cmb_c_known;
    x->unhandled_count = s_unhandled_count;
    x->point_size = s_point_size;
    pgraph_d3d11_get_stats(&x->stats);
}

static void restore_executor(const FixtureExecutor *x)
{
    memcpy(&s_gpu, &x->gpu, sizeof s_gpu);
    memcpy(s_cmb_c, x->cmb_c, sizeof s_cmb_c);
    memcpy(s_rs, x->rs, sizeof s_rs);
    memcpy(s_tex_reg, x->tex_reg, sizeof s_tex_reg);
    memcpy(s_tex_set, x->tex_set, sizeof s_tex_set);
    memcpy(s_unhandled, x->unhandled, sizeof s_unhandled);
    s_cmb_c_known = x->cmb_c_known;
    s_unhandled_count = x->unhandled_count;
    s_point_size = x->point_size;
}

void fixture_material_begin(void)
{
    s_gpu.rc_seen = 0;
    s_cmb_c_known = 0;
    capture_executor(&material_before);
}

int fixture_surface_diagnostics(void)
{
    /* The old dispatcher records both sampling controls a second time
     * as unknown writes. A native surface must report neither. Recreate
     * that bookkeeping from the actual result only for comparison. */
    if (s_gpu.unhandled_total != material_before.gpu.unhandled_total ||
        s_unhandled_count != material_before.unhandled_count ||
        memcmp(s_unhandled,material_before.unhandled,sizeof s_unhandled))
        return 0;
    note_unhandled(0x1e74,s_cmb_c[13]);
    note_unhandled(0x1e78,s_cmb_c[14]);
    return 1;
}

const char *fixture_material_check(const FixtureWrite *writes, unsigned count)
{
    capture_executor(&material_seen);
    restore_executor(&material_before);
    PgraphD3D11Stats start;
    pgraph_d3d11_get_stats(&start);
    for (unsigned i = 0; i < count; ++i) {
        const FixtureWrite *w = &writes[i];
        for (unsigned j = 0; j < w->count; ++j)
            fixture_reference_write(w->subch,
                w->noninc ? w->method : w->method + 4u * j, w->words[j]);
    }
    capture_executor(&material_expected);
    restore_executor(&material_seen);
#define SAME(field) if (memcmp(&material_seen.field, &material_expected.field, \
                               sizeof material_seen.field)) return #field
    SAME(gpu.rc); SAME(gpu.rc_seen); SAME(cmb_c); SAME(cmb_c_known);
    SAME(rs); SAME(tex_reg); SAME(tex_set); SAME(unhandled);
    SAME(unhandled_count); SAME(point_size); SAME(gpu);
#undef SAME
    if (material_seen.stats.methods_handled - material_before.stats.methods_handled !=
        material_expected.stats.methods_handled - start.methods_handled)
        return "methods_handled";
    if (material_seen.stats.methods_ignored - material_before.stats.methods_ignored !=
        material_expected.stats.methods_ignored - start.methods_ignored)
        return "methods_ignored";
    return NULL;
}

int fixture_material_refusals(void)
{
    static const struct { int group; uint32_t first, count; int missing; } bad[] = {
        {-1, 0, 1, 0},
        {PC_MATERIAL_STATE_GROUPS, 0, 1, 0},
        {PC_MATERIAL_STATE_ALPHA_INPUTS, 8, 1, 0},
        {PC_MATERIAL_STATE_ALPHA_INPUTS, 7, 2, 0},
        {PC_MATERIAL_STATE_FINAL_INPUTS, 0, 3, 0},
        {PC_MATERIAL_STATE_STAGES, 0, 33, 0},
        {PC_MATERIAL_STATE_STAGES, 1, UINT32_MAX, 0},
        {PC_MATERIAL_STATE_OUTPUTS, UINT32_MAX, 2, 0},
        {PC_MATERIAL_STATE_PROGRAM, 0, 0, 0},
        {PC_MATERIAL_STATE_PROGRAM, 0, 1, 1},
    };
    static const uint32_t words[64] = {0x5a5a5a5au};
    int ok = 1;
    fixture_material_begin();
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i)
        ok &= !pc_material_state_execute((PcMaterialStateGroup)bad[i].group,
                  bad[i].first, bad[i].missing ? NULL : words, bad[i].count);
    /* A traced frame and an executor without its initial state keep the
     * individual path. */
    const int trace = s_ftrace, ready = method_initialized;
    s_ftrace = 2;
    ok &= !pc_material_state_execute(PC_MATERIAL_STATE_PROGRAM, 0, words, 1);
    s_ftrace = trace;
    method_initialized = 0;
    ok &= !pc_material_state_execute(PC_MATERIAL_STATE_PROGRAM, 0, words, 1);
    method_initialized = ready;
    return ok && !fixture_material_check(NULL, 0);
}

void fixture_material_dump(int on)
{
    s_gpu.flips = on;
    s_dump_requested = on;
}

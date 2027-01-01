/* Include the same executor as the shipping build to inspect a fixture's
 * state without exposing renderer internals in the runtime. djultra64. */
#include "kernel/nv2a_pb_exec.c"

typedef struct {
    Texture stage[4];
    uint32_t control[4], raw[64];
    uint8_t known[64];
} FixtureBindings;

static void capture_bindings(FixtureBindings *dst)
{
    memcpy(dst->stage, s_gpu.texs, sizeof dst->stage);
    memcpy(dst->control, s_gpu.texture_control, sizeof dst->control);
    memcpy(dst->raw, s_tex_reg, sizeof dst->raw);
    memcpy(dst->known, s_tex_set, sizeof dst->known);
}

static void restore_bindings(const FixtureBindings *src)
{
    memcpy(s_gpu.texs, src->stage, sizeof src->stage);
    memcpy(s_gpu.texture_control, src->control, sizeof src->control);
    memcpy(s_tex_reg, src->raw, sizeof src->raw);
    memcpy(s_tex_set, src->known, sizeof src->known);
}

/* Compare after each publication, including one header with no data yet. */
static FixtureBindings baseline;
void fixture_binding_baseline(void) { capture_bindings(&baseline); }
int fixture_binding_result(uint32_t offset, const uint32_t *words, unsigned count, int sequential)
{
    FixtureBindings seen, expected;
    capture_bindings(&seen);
    restore_bindings(&baseline);
    for (unsigned i=0; i<count; ++i)
        tex_stage_method(offset + (sequential ? 4*i : 0), words[i]);
    capture_bindings(&expected);
    restore_bindings(&seen);
    baseline = expected;
    return !memcmp(&seen, &expected, sizeof expected);
}
void fixture_binding_reset(void)
{
    memset(&baseline, 0, sizeof baseline);
    restore_bindings(&baseline);
}

int fixture_scene_texture(unsigned stage,unsigned words,uint32_t offset,uint32_t format)
{
    FixtureBindings seen,expected;
    capture_bindings(&seen);
    restore_bindings(&baseline);
    const unsigned reg=0x1b00+64*stage;
    if (words==1) tex_stage_method(reg+12,0);
    else {
        tex_stage_method(reg,offset);
        tex_stage_method(reg+4,format);
        if (words==6) {
            tex_stage_method(reg+16,128u<<16);
            tex_stage_method(reg+28,(16u<<16)|8);
        }
    }
    capture_bindings(&expected);
    restore_bindings(&seen);
    return !memcmp(&expected,&seen,sizeof seen);
}

#include "material_state.inc"

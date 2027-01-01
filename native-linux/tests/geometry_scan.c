/* Use the actual scanner with a small contiguous window in the synthetic
 * memory of vulkan_pc_commands. No mapped game memory. Own work: djultra64. */
#define XBOX_CONTIG_BASE 0x20000u
#include "kernel/nv2a_pb_scan.c"

VpliBridge *vpli_enabled_bridge;
static VpliBridge observer;
static unsigned observed_headers, observed_words, scalar;
static unsigned scalar_bindings;
static unsigned scalar_materials;
static int count_materials=1;
uint32_t vpli_read_header_impl(uint32_t at,VpliRawRead read_word)
{ ++observed_headers; return read_word(at); }
uint32_t vpli_read_argument_impl(uint32_t at,VpliRawRead read_word)
{ ++observed_words; return read_word(at); }

void __real_nv2a_pb_exec_method(uint32_t,uint32_t,uint32_t);
#include "d3d/pc_vulkan.h"
static void count_word(uint32_t ch,uint32_t method,uint32_t value)
{
    if (ch==0 && (method==0x1800 || method==0x1808 || method==0x1810 || method==0x1818 ||
                  (method>=0xb00 && method<0xc00)))
        ++scalar;
    if (!ch && method>=0x1b00 && method<0x1c00) ++scalar_bindings;
    if (count_materials && !ch && pc_material_state_group(method)<PC_MATERIAL_STATE_GROUPS)
        ++scalar_materials;
    (void)value;
}
void __wrap_nv2a_pb_exec_method(uint32_t ch,uint32_t method,uint32_t value)
{
    if (pc_vk_match_stats(NULL)) abort();
    count_word(ch,method,value);
    __real_nv2a_pb_exec_method(ch,method,value);
}
static void fixture_match_word(uint32_t ch,uint32_t method,uint32_t value)
{
    count_word(ch,method,value);
    pc_match_execute(ch,method,value);
}
void fixture_match_begin(void)
{
    pc_match_fifo_install(fixture_match_word);
}

static void set_env(const char *name,const char *value)
{
#ifdef _WIN32
    _putenv_s(name,value ? value : "");
#else
    if (value) setenv(name,value,1);
    else unsetenv(name);
#endif
}

/* Diagnostics that need every word individually refuse the consumer. */
int fixture_materials_begin(int mode)
{
    static const char *const individual[]={
        "RECOMP_FRAME_TRACE","RECOMP_FRAME_TRACE_METHODS","RECOMP_TRANS_INLINE_DRAW"};
    if (mode==3) vpli_enabled_bridge=&observer;
    int ok=!pc_material_state_install(NULL);
    for (unsigned i=0;i<sizeof individual/sizeof *individual;++i) {
        set_env(individual[i],"1");
        ok&=!pc_material_state_install(pc_material_state_execute);
        set_env(individual[i],NULL);
    }
    ok&=pc_material_state_install(pc_material_state_execute)==(mode!=2);
    ok&=!pc_material_state_install(pc_material_state_execute);
    scalar_materials=observed_words=observed_headers=0;
    printf("%s material consumer installation mode=%d\n",ok ? "PASS" : "FAIL",mode);
    return ok;
}

void fixture_material_counting(int on) { count_materials=on; }
unsigned fixture_material_individual(void) { return scalar_materials; }
void fixture_material_observed(unsigned *headers,unsigned *words)
{ *headers=observed_headers; *words=observed_words; }
unsigned fixture_stream_words(void) { return s_tot_words; }
int fixture_stream_pending(void) { return s_pend.count!=0; }
uint32_t fixture_inventory(uint32_t subch,uint32_t method)
{
    for (int i=0;i<s_seen_count;++i)
        if (s_seen[i].subch==subch && s_seen[i].method==method) return s_seen[i].count;
    return 0;
}

void fixture_bindings_begin(int mode)
{
    if (mode==3) vpli_enabled_bridge=&observer;
    if (pc_textures_install(pc_textures_execute)!=(mode!=2)) abort();
    scalar_bindings=observed_words=observed_headers=0;
}

int fixture_bindings_end(int mode, unsigned headers, unsigned words, unsigned reference)
{
    const unsigned expected = mode==1 ? reference : words;
    int ok = (scalar_bindings==expected && observed_headers==(mode==3 ? headers : 0) &&
              observed_words==(mode==3 ? words : 0));
    printf("%s texture bindings packets=%u words=%u individual=%u expected=%u observed=%u/%u\n",
           ok ? "PASS" : "FAIL", headers, words, scalar_bindings, expected,
           observed_headers, observed_words);
    return ok;
}

void fixture_packets_begin(int mode)
{
    if (mode==3) vpli_enabled_bridge=&observer;
    if (pc_geometry_install(pc_geometry_execute)!=(mode!=2)) abort();
    observed_headers=observed_words=scalar=0;
}
void fixture_counts_reset(void) { observed_headers=observed_words=scalar=0; }

int fixture_packets_end(int mode,unsigned headers,unsigned words)
{
    unsigned expected=mode==1 ? 0 : words;
    if (scalar!=expected || observed_headers!=(mode==3 ? headers : 0) ||
        observed_words!=(mode==3 ? words : 0)) {
        fprintf(stderr,"FAIL geometry words=%u scalar=%u expected=%u observed=%u/%u\n",
                words,scalar,expected,observed_headers,observed_words);
        return 0;
    }
    printf("PASS %u geometry words scalar=%u, observer=%u/%u\n",words,scalar,observed_headers,observed_words);
    return 1;
}

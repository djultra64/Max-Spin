/* CPU-only, no window or game launch. Check private local Game USA
 * programs against the independent reference and compile them to SPIR-V.
 * No executable code, shader data or resources written to disk. djultra64. */
#include <shaderc/shaderc.h>
#include <math.h>
static int check_vertex_library(const char *path)
{
    FILE *input=fopen(path,"rb");
    if (!input) return 2;
    static uint32_t image_words[4*1024*1024];
    size_t size=fread(image_words,1,sizeof image_words,input);
    int ok=feof(input) && !ferror(input) && size>=256 && !memcmp(image_words,"XBEH",4);
    fclose(input);
    if (!ok) return 2;
    /* Invalid or partial indexes must not leave any registered IDs.
     * Compare every entry with a fresh lowering, including partial uploads. */
    static uint32_t catalog[3+1024*(1+4*NV2A_VSH_SLOTS)];
    memcpy(catalog,"MSPROG01",8);
    unsigned cursor=3;
    for (size_t at=0;at<size/4;++at) {
        uint32_t tag=image_words[at],count=tag>>16;
        if ((tag&65535)!=0x2078 || !count || count>NV2A_VSH_SLOTS ||
            at+4*count>=size/4 || !(image_words[at+4*count]&1)) continue;
        unsigned n=0;
        while (n<count && !image_words[at+1+4*n]) ++n;
        if (n!=count) continue;
        if (++catalog[2]>1024) return 2;
        catalog[cursor++]=n;
        memcpy(catalog+cursor,image_words+at+1,16*n);
        cursor+=4*n;
    }
    if (pc_program_import(catalog,cursor*4-4) || pc_program_bind(1,0) ||
        pc_program_import(catalog,cursor*4)!=531) return 2;
    shaderc_compiler_t compiler=shaderc_compiler_initialize();
    shaderc_compile_options_t opts=shaderc_compile_options_initialize();
    if (!compiler || !opts) return 2;
    shaderc_compile_options_set_source_language(opts,shaderc_source_language_hlsl);
    shaderc_compile_options_set_auto_map_locations(opts,1);
    unsigned found=0,skinned=0,compiled=0,projected=0,compared=0,errors=0,groups[5]={0};
    unsigned rebound=0;
    nv2a_vsh_set_start_slot(0);
    nv2a_vsh_set_cxt_write(0);
    for (size_t at=0;at<size/4;++at) {
        const uint32_t tag=image_words[at],count=tag>>16;
        if ((tag&65535)!=0x2078 || !count || count>NV2A_VSH_SLOTS ||
            at+4*count>=size/4 || !(image_words[at+4*count]&1)) continue;
        const uint32_t *code=image_words+at+1;
        unsigned n=0,bones=0;
        for (;n<count && !code[4*n];++n) bones+=((code[4*n+1]>>21)&15)==13;
        if (n!=count) continue;
        ++found;
        if (bones) ++skinned;
        unsigned id=pc_program_find(code,count*4);
        if (!id || !pc_program_bind(id,0)) return 2;
        uint32_t identity,expected=2166136261u,inputs;
        for (unsigned i=0;i<count;++i)
            for (unsigned j=1;j<4;++j) expected=(expected^code[4*i+j])*16777619u;
        uint32_t mask=pc_match_vertex_info(&identity,NULL);
        if (identity!=expected) ++errors;
        nv2a_vsh_set_load_slot(0);
        nv2a_vsh_program_word(0);
        nv2a_vsh_program_word(code[1]^1);
        pc_match_vertex_info(&identity,NULL);
        if (identity==expected || !pc_program_bind(id,0)) ++errors;
        static char hlsl[96*1024];
        int len=pc_match_vertex_shader(hlsl,sizeof hlsl,&inputs);
        if (inputs!=mask) ++errors;
        if (len<=0) { ++errors; continue; }
        /* Rebind at another slot and then return to the original, leaving
         * unrelated words in the tail. A cache hit must reproduce the source. */
        if (count<NV2A_VSH_SLOTS) {
            static char repeat[96*1024];
            for (unsigned start=1;;--start) {
                for (unsigned i=0;i<count;++i) nv2a_vsh_set_instruction(i+start,code+i*4);
                nv2a_vsh_set_start_slot(start);
                int again=pc_match_vertex_shader(repeat,sizeof repeat,NULL);
                if (again!=len || memcmp(hlsl,repeat,len)) ++errors;
                else ++rebound;
                if (!start) break;
            }
        }
        if (strstr(hlsl,"v=projectPosition(")) ++projected;
        if (bones && (bones>4 || !strstr(hlsl,"float4 skin0="))) {
            if (errors<4) fprintf(stderr,"Missing blend at %zx\n",at*4);
            ++errors;
        } else ++groups[bones];
        shaderc_compilation_result_t result=shaderc_compile_into_spv(
            compiler,hlsl,(size_t)len,shaderc_vertex_shader,"native","main",opts);
        if (!result || shaderc_result_get_compilation_status(result)!=shaderc_compilation_status_success) {
            if (errors<4) fprintf(stderr,"Compile %zx %.400s\n",at*4,
                                  result?shaderc_result_get_error_message(result):"no compiler result");
            ++errors;
        } else ++compiled;
        if (result) shaderc_result_release(result);
        for (unsigned sample=0;sample<12;++sample) {
            float in[16][4];
            for (unsigned i=0;i<192;++i) {
                float v[4];
                for (unsigned j=0;j<4;++j)
                    v[j]=((int)((37*i+13*j+7*sample)%107)-48)/41.0f;
                if (i==96) v[0]=1;
                nv2a_vsh_set_constant(i,v);
            }
            for (unsigned i=0;i<16;++i) for (unsigned j=0;j<4;++j)
                in[i][j]=((int)((11*i+21*j+23*sample)%73)-16)/51.0f;
            in[0][3]=1;
            for (unsigned j=0;j<4;++j) {
                in[3][j]=(float)((sample+j*3)%8)/24;
                in[4][j]=(float)(8+3*((sample+7*j)%27));
            }
            Nv2aVshOutput reference,actual;
            if (!nv2a_vsh_run(in,&reference) || !pc_match_vertex_full(in,&actual)) { ++errors; break; }
            float a[32],b[32];
            memcpy(a,&reference,sizeof a); memcpy(b,&actual,sizeof b);
            for (unsigned j=0;j<32;++j) {
                if (a[j]==b[j] || (isnan(a[j]) && isnan(b[j]))) continue;
                if (errors<4) fprintf(stderr,"Mismatch %zx sample=%u channel=%u %g %g\n",
                                      at*4,sample,j,a[j],b[j]);
                ++errors;
                break;
            }
            ++compared;
        }
    }
    shaderc_compile_options_release(opts);
    shaderc_compiler_release(compiler);
    printf("Game USA programs=%u SPIR-V=%u skinned=%u weights=%u/%u/%u projected=%u samples=%u rebinds=%u errors=%u\n",
           found,compiled,skinned,groups[2],groups[3],groups[4],projected,compared,rebound,errors);
    return errors || found!=531 || compiled!=found || skinned!=184 || rebound!=2*found || !projected || compared!=found*12;
}

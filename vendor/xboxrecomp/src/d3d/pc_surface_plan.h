/* Device-independent surface operations for the match renderer. djultra64.
 * A plan contains only decisions that change generated shader code. Color
 * factors, lights and the alpha threshold remain per-draw uniforms. */
#ifndef PC_SURFACE_PLAN_H
#define PC_SURFACE_PLAN_H
#include <stdint.h>
enum { MATCH_NO_TEX, MATCH_UV, MATCH_CUBE, MATCH_VOLUME, MATCH_COORD, MATCH_DOT, MATCH_DEPENDENT };

typedef struct {
    uint8_t reg,alpha_rep,mapping;
} PcSurfaceRead;
typedef struct {
    uint8_t ab_dst,cd_dst,sum_dst,ab_dot,cd_dot,mux_sum,output_map;
    uint8_t ab_blue_to_alpha,cd_blue_to_alpha;
} PcSurfaceWrite;
typedef struct {
    PcSurfaceRead rgb_input[4],alpha_input[4];
    PcSurfaceWrite rgb_output,alpha_output;
} PcSurfaceLayer;
typedef struct {
    uint32_t width,height,key;
    uint8_t kind,project,from,signed_dot,shadow,depth_reference,keyed;
} PcSurfaceSampler;
typedef struct {
    PcSurfaceSampler samples[4];
    PcSurfaceRead final_input[7];
    uint8_t alpha_test,num_stages;
    PcSurfaceLayer stages[8];
} PcSurfacePlan;
#endif

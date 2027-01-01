/* Game USA producer hooks. Own work: djultra64. */
#ifndef TOPSPIN_MATCH_SCENE_H
#define TOPSPIN_MATCH_SCENE_H
#include "kernel/pc_scene.h"
#include "kernel/pc_commands.h"
void topspin_scene_timeline(unsigned op,uint32_t value);
void topspin_scene_start(void);
typedef struct {
    uint32_t state, literals, distances, lmask, dmask;
    uint32_t input, available, output, space, count, bits, match;
} PcAssetBlock;
int topspin_scene_unpack(PcAssetBlock *block);
unsigned topspin_scene_scaled(uint32_t actor,uint32_t tracks,uint32_t world,
                              uint32_t base,unsigned first,unsigned count,int wide);
unsigned topspin_scene_tracks(uint32_t dst,uint32_t src,unsigned count,
                             int blend,uint32_t weight,int wide);
void topspin_scene_delivery(void);
int topspin_scene_can_snapshot(void);
int topspin_game_signal(uint32_t record,uint32_t id);
int topspin_scene_signal_begin(uint32_t record,uint32_t id);
int topspin_scene_signal_change(unsigned phase,uint32_t record,uint32_t id);
void topspin_scene_delivery_report(void);
/* Joint transforms arrive in row-vector order. The exit image preserves
 * the caller-visible vector registers from the final transpose. */
typedef struct { float value[6][4]; } PcPoseExit;
enum { PC_POSE_WORLD, PC_POSE_LOCAL, PC_POSE_IN_PLACE };
int topspin_scene_hierarchy(uint32_t actor,uint32_t tracks,uint32_t matrices,
                            unsigned count,int wide,PcPoseExit *exit_state);
int topspin_scene_remap(uint32_t actor,uint32_t matrices,unsigned count,int direct,
                        PcPoseExit *exit_state);
int topspin_scene_compose(uint32_t caller,uint32_t dst,uint32_t left,uint32_t right,
                          PcPoseExit *exit_state);
int topspin_scene_rotation(uint32_t caller,uint32_t dst,uint32_t quaternion,int wide);
int topspin_scene_pose(uint32_t manager,uint32_t world,unsigned mode,PcPoseExit *exit_state);
int topspin_scene_points(uint32_t model,uint32_t out,uint32_t transforms,
                         uint32_t bindings,uint32_t joints);
uint32_t topspin_scene_palette(uint32_t renderer,uint32_t palette,uint32_t ids,uint32_t count);
uint32_t topspin_scene_streams(uint32_t put,uint32_t declaration,uint32_t order,
                               uint32_t base,uint32_t formats,uint32_t *tail);
uint32_t topspin_scene_program(uint32_t put,uint32_t slot,uint32_t src,uint32_t words,int cached);
int topspin_scene_select(uint32_t put,uint32_t slot);
uint32_t topspin_scene_range(uint32_t put,uint32_t primitive,uint32_t first,uint32_t count);
uint32_t topspin_scene_boundary(void);
uint32_t topspin_scene_surface(uint32_t put,uint32_t source);
uint32_t topspin_scene_layers(uint32_t put,uint32_t source,uint32_t control);
uint32_t topspin_scene_tag(uint32_t kind,uint32_t size,uint32_t original);
uint32_t topspin_scene_sampler(uint32_t header);
uint32_t topspin_scene_padding(uint32_t original);
uint32_t topspin_scene_block(uint32_t word);
uint32_t topspin_scene_reserve(uint32_t primitive,uint32_t count,uint32_t capacity);

uint32_t topspin_scene_actor(uint32_t actor);
uint32_t topspin_scene_mesh(uint32_t mesh);
void topspin_scene_camera(uint32_t object,const float eye[3],const float target[3]);
void topspin_scene_snapshot(PcSceneState *state,uint32_t device,uint32_t shader);
uint32_t topspin_scene_texture(uint32_t put,uint32_t stage,uint32_t object,
                               uint32_t offset,uint32_t format,uint32_t size);
uint32_t topspin_scene_draw(uint32_t put,uint32_t primitive,uint32_t count,
                            uint32_t indices,const PcSceneState *state,uint32_t reservation);
uint32_t topspin_scene_rows(uint32_t put,uint32_t slot,uint32_t source,uint32_t words,
                            uint32_t caller);
#endif

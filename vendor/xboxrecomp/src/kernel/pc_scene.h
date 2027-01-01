/* Ordered Game scene records. Own work: djultra64. */
#ifndef PC_SCENE_H
#define PC_SCENE_H
#include <stdint.h>
#include <string.h>

/* Neither a method nor a control transfer. Size excludes the marker.
 * The producer asks for the entire span before writing. No references
 * to a mutable pose or index buffer survive submission. */
#define PC_SCENE_MAGIC 0x9d500000u
enum { PC_SCENE_KEY=0, PC_SCENE_DRAW=1, PC_SCENE_BONE=2, PC_SCENE_ROWS=3, PC_SCENE_TEXTURE=4,
       PC_SCENE_PALETTE=8, PC_SCENE_LAYOUT=9, PC_SCENE_STREAMS=10,
       PC_SCENE_PROGRAM=11, PC_SCENE_SELECT=12,
       PC_SCENE_RANGE=13, PC_SCENE_PRIMITIVE=14, PC_SCENE_VERTICES=15,
       PC_SCENE_BIND=16, PC_SCENE_SURFACE=17, PC_SCENE_LAYERS=18,
       PC_SCENE_SAMPLING=19, PC_SCENE_FINAL=20, PC_SCENE_MODE=21,
       PC_SCENE_SAMPLER=22, /* 22 through 25 */
       PC_SCENE_CLIP=26, PC_SCENE_TARGET=27, PC_SCENE_PITCH=28,
       PC_SCENE_COLOR=29, PC_SCENE_DEPTH=30, PC_SCENE_CLEAR=31,
       PC_SCENE_SIGNAL=32, /* 32..35 each carry a single ordered reference */
       PC_SCENE_BARRIER=36, PC_SCENE_NOTICE=37, PC_SCENE_COMPLETE=38,
       PC_SCENE_PRESENT=39, PC_SCENE_CONSTANT_CURSOR=40, PC_SCENE_CONSTANTS=41,
       PC_SCENE_CLEAR_VALUES=42, PC_SCENE_LAST=PC_SCENE_CLEAR_VALUES,
       PC_SCENE_CODE_ROWS=136,
       PC_SCENE_CAP=8191, PC_SCENE_BANK=192,
       PC_SCENE_JOINTS=4096, PC_SCENE_PALETTE_LIMIT=64, PC_SCENE_RESERVE=0x209 };
typedef struct {
    uint32_t actor, mesh, stream, stride, shader, texture[4];
    uint32_t camera;
    float eye[3], target[3];
} PcSceneState;
typedef struct {
    uint32_t primitive, count;
    PcSceneState state;
} PcSceneDraw;
enum { PC_SCENE_FIXED=sizeof(PcSceneDraw)/4, PC_SCENE_INDICES=2*(PC_SCENE_CAP-PC_SCENE_FIXED) };
typedef int (*PcSceneSink)(uint32_t kind,const uint32_t *data,uint32_t words);
void pc_scene_install(PcSceneSink sink);
/* Immutable program index, installed before the worker accepts drawings. */
unsigned pc_program_import(const void *data,size_t bytes);
uint32_t pc_program_find(const uint32_t *words,unsigned count);
int pc_program_bind(unsigned id,unsigned slot);
int pc_scene_execute(uint32_t kind,const uint32_t *data,uint32_t words);
/* Host-only lifetime. A span is borrowed exclusively for the synchronous draw. */
typedef struct {
    const uint8_t *bytes;
    uint32_t origin, first, vertices, stride;
    int used;
} PcSceneVertices;
enum { PC_SYNC_POSITION,PC_SYNC_RELEASE,PC_SYNC_WAIT,PC_SYNC_WAKE,PC_SYNC_IDLE };
int pc_scene_sync(unsigned op,uint32_t value);
uint32_t pc_scene_source(uint32_t offset);
int pc_scene_execute_vertices(const uint32_t *data,uint32_t words,PcSceneVertices *span);

static inline uint32_t pc_scene_marker(uint32_t kind,uint32_t n)
{ return PC_SCENE_MAGIC | (kind<<13) | n; }

static inline int pc_scene_valid_draw(uint32_t primitive,uint32_t count)
{
    if (!count || count>PC_SCENE_INDICES) return 0;
    switch (primitive) {
    case 1: return 1;
    case 2: return count%2==0;
    case 3: case 4: return count>=2;
    case 5: return count%3==0;
    case 6: case 7: case 10: return count>=3;
    case 8: return count%4==0;
    case 9: return count>=4 && count%2==0;
    default: return 0;
    }
}
static inline int pc_scene_valid_rows(uint32_t kind,uint32_t slot,uint32_t n)
{
    return (kind==PC_SCENE_BONE ? n==12 :
            kind==PC_SCENE_ROWS && (n==4 || n==8 || n==12 || n==16)) &&
           slot<=PC_SCENE_BANK-n/4;
}
#endif

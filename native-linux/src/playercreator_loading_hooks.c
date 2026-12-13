/* USA PlayerCreator loading-image route. Own work: djultra64.
 * The loader invokes the quad in each back buffer before the Progress sprite. */
#define LOADING_LABEL "PLAYERCREATOR"
#define LOADING_DEVICE 0x168c68u
#define LOADING_CALLER 0xf535au
#define LOADING_LOCK_CALLER 0x75d85u
#define LOADING_DRAW_CALLER 0x75ecbu
#define LOADING_SELECTED_SIZE topspin_native_video_selected_size
#define LOADING_REAL_OUTER __real_sub_00112340
#define LOADING_REAL_LOCK __real_sub_0015DFA0
#define LOADING_REAL_DRAW __real_sub_00164470
#define LOADING_WRAP_OUTER __wrap_sub_00112340
#define LOADING_WRAP_LOCK __wrap_sub_0015DFA0
#define LOADING_WRAP_DRAW __wrap_sub_00164470
#include "loading_hook_impl.h"

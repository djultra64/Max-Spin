/* Exact USA Shop loading-image route. Own work: djultra64. */
#define LOADING_LABEL "SHOP"
#define LOADING_TRANSITION_JPGS 1
#define LOADING_DEVICE 0x153b08u
#define LOADING_CALLER 0x9f79au
#define LOADING_LOCK_CALLER 0xe5405u
#define LOADING_DRAW_CALLER 0xe554bu
#define LOADING_SELECTED_SIZE topspin_native_video_selected_size
#define LOADING_REAL_OUTER __real_sub_000E2150
#define LOADING_REAL_LOCK __real_sub_00148E40
#define LOADING_REAL_DRAW __real_sub_0014F310
#define LOADING_WRAP_OUTER __wrap_sub_000E2150
#define LOADING_WRAP_LOCK __wrap_sub_00148E40
#define LOADING_WRAP_DRAW __wrap_sub_0014F310
#include "loading_hook_impl.h"

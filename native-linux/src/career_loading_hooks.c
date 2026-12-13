/* Exact USA Career loading-image route. Own work: djultra64. */
#define LOADING_LABEL "CAREER"
#define LOADING_TRANSITION_JPGS 1
#define LOADING_DEVICE 0x157638u
#define LOADING_CALLER 0xd199au
#define LOADING_LOCK_CALLER 0xec2c5u
#define LOADING_DRAW_CALLER 0xec40bu
#define LOADING_SELECTED_SIZE topspin_native_video_selected_size
#define LOADING_REAL_OUTER __real_sub_000E7A90
#define LOADING_REAL_LOCK __real_sub_0014C980
#define LOADING_REAL_DRAW __real_sub_00152E50
#define LOADING_WRAP_OUTER __wrap_sub_000E7A90
#define LOADING_WRAP_LOCK __wrap_sub_0014C980
#define LOADING_WRAP_DRAW __wrap_sub_00152E50
#include "loading_hook_impl.h"

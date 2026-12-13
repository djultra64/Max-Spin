/* Exact USA Online loading-image route. Own work: djultra64. */
#define LOADING_LABEL "ONLINE"
#define LOADING_TRANSITION_JPGS 1
#define LOADING_DEVICE 0x26fa18u
#define LOADING_CALLER 0x5caeau
#define LOADING_LOCK_CALLER 0x499b5u
#define LOADING_DRAW_CALLER 0x49afbu
#define LOADING_SELECTED_SIZE topspin_selector_video_selected_size
#define LOADING_REAL_OUTER __real_sub_00040E40
#define LOADING_REAL_LOCK __real_sub_00264D40
#define LOADING_REAL_DRAW __real_sub_0026B210
#define LOADING_WRAP_OUTER __wrap_sub_00040E40
#define LOADING_WRAP_LOCK __wrap_sub_00264D40
#define LOADING_WRAP_DRAW __wrap_sub_0026B210
#include "loading_hook_impl.h"

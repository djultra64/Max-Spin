/* Exact USA Training loading-image route. Own work: djultra64. */
#define LOADING_LABEL "TRAINING"
#define LOADING_TRANSITION_JPGS 1
#define LOADING_DEVICE 0x1c5548u
#define LOADING_CALLER 0x7418au
#define LOADING_LOCK_CALLER 0x85bd5u
#define LOADING_DRAW_CALLER 0x85d1bu
#define LOADING_SELECTED_SIZE topspin_selector_video_selected_size
#define LOADING_REAL_OUTER __real_sub_00081E70
#define LOADING_REAL_LOCK __real_sub_001B7750
#define LOADING_REAL_DRAW __real_sub_001B7F00
#define LOADING_WRAP_OUTER __wrap_sub_00081E70
#define LOADING_WRAP_LOCK __wrap_sub_001B7750
#define LOADING_WRAP_DRAW __wrap_sub_001B7F00
#include "loading_hook_impl.h"

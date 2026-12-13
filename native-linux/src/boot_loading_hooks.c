/* USA Boot: loader and front end share a translation unit; wrap the
 * separately compiled vertex writer and verify both returns. djultra64. */
#define LOADING_LABEL "BOOT"
#define LOADING_TRANSITION_JPGS 1
#define LOADING_DEVICE 0x674d8u
#define LOADING_CALLER 0x2c51au
#define LOADING_WRITER_CALLER 0x2f591u
#define LOADING_WRITER_FRAME 0x30u
#define LOADING_LOCK_CALLER 0x1d145u
#define LOADING_DRAW_CALLER 0x1d28bu
#define LOADING_SELECTED_SIZE topspin_native_video_selected_size
#define LOADING_REAL_OUTER __real_sub_0001D130
#define LOADING_REAL_LOCK __real_sub_0005CA80
#define LOADING_REAL_DRAW __real_sub_00062D80
#define LOADING_WRAP_OUTER __wrap_sub_0001D130
#define LOADING_WRAP_LOCK __wrap_sub_0005CA80
#define LOADING_WRAP_DRAW __wrap_sub_00062D80
#include "loading_hook_impl.h"

/* Original60Hz deadline accuracy; own work: djultra64. */
#ifndef TOPSPIN_GAME_FRAME_WAIT_H
#define TOPSPIN_GAME_FRAME_WAIT_H
#include <stdlib.h>
static inline int topspin_configure_game_frame_wait(const char *image)
{
    /* Use a monotonic deadline for all modes. Both hosts service other
     * callbacks at least every 1 ms when the scheduler permits. An explicit
     * "0" retains the older fixed wait for comparisons. */
    if(!image||getenv("RECOMP_TIMER_DEADLINE_WAIT"))return 1;
    return setenv("RECOMP_TIMER_DEADLINE_WAIT","1",0)==0;
}
#endif

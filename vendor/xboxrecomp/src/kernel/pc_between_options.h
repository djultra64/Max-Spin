/* One policy for the window request and the tagged executor. djultra64. */
#ifndef PC_BETWEEN_OPTIONS_H
#define PC_BETWEEN_OPTIONS_H

#include <stdlib.h>
#include <string.h>

typedef struct {
    int mode;                          /* 0 off, 1 opening pan, 2 all supported scenes */
    int replays;                       /* a replay also needs a place to keep its original */
} PcBetweenOptions;

static inline PcBetweenOptions pc_between_options(const char *value, const char *replays)
{
    const int mode = !value ? 0 : !strcmp(value, "pan") ? 1 : !strcmp(value, "1") ? 2 : 0;
    return (PcBetweenOptions){ mode, mode == 2 && !(replays && !strcmp(replays, "0")) };
}

static inline PcBetweenOptions pc_between_requested(void)
{
    return pc_between_options(getenv("TOPSPIN_INTERP"), getenv("TOPSPIN_INTERP_REPLAY"));
}

#endif

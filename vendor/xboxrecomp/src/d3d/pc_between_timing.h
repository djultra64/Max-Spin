/* Time before committing a second picture. Own work: djultra64. */
#ifndef MAXSPIN_PC_BETWEEN_TIMING_H
#define MAXSPIN_PC_BETWEEN_TIMING_H

#include <stdint.h>

/* Without timestamps a split frame exposes only the submission of its
 * last part. Use the recent full picture as a floor, never as extra work. */
static inline uint64_t pc_between_title_fallback(uint64_t now, uint64_t submitted, uint64_t recent)
{
    if (now == UINT64_MAX || now < submitted) return UINT64_MAX;
    const uint64_t tail = now - submitted;
    return tail > recent ? tail : recent;
}

/* Estimated draw plus half a millisecond for submission and wake-up. */
static inline uint64_t pc_between_need(uint64_t title, uint32_t share)
{
    if (share && title > UINT64_MAX / share) return UINT64_MAX;
    return title * share / 256u + 500000u;
}

static inline uint64_t pc_between_shortfall(uint64_t at, uint64_t latest, uint64_t need)
{
    if (!latest) return 0;
    const uint64_t left = at < latest ? latest - at : 0;
    return left < need ? need - left : 0;
}

/* Relative to the title in units of 1/256. A partial wait is a lower
 * bound. Only completion can justify decreasing the prediction. */
static inline uint32_t pc_between_share(uint32_t share, uint64_t title, uint64_t elapsed, int complete)
{
    if (!title || title == UINT64_MAX || elapsed == UINT64_MAX) return share;
    const uint64_t ratio = elapsed > UINT64_MAX / 256u ? 1024u : elapsed * 256u / title;
    const uint32_t bounded = ratio < 64u ? 64u : ratio > 1024u ? 1024u : (uint32_t)ratio;
    if (bounded > share) return bounded;
    return complete ? (share * 7u + bounded) / 8u : share;
}

#endif

/* The ball, the player selected at F2F5F and the lights on the court.
 * Reconstruct the projection without inverting it. Own work: djultra64. */
#ifndef NV2A_BALL_SHADOW_H
#define NV2A_BALL_SHADOW_H
#include "pc_frame_tag.h"
#include <float.h>
#include <math.h>

static inline int between_light_source(const PcBallLight *a, const PcBallLight *b)
{
    if (a->actor != b->actor || a->tracks != b->tracks || a->count != b->count) return 0;
    if (a->count) for (unsigned k=0; k<3; ++k)
        if (a->source[k] != b->source[k]) return 0;
    return 1;
}

static inline int between_light_direction(const PcBallLight *light)
{
    if (!light->tracks || light->tracks > 2 || !light->actor || light->actor > 2*light->tracks ||
        light->count > PC_BALL_LIGHTS) return 0;
    for (unsigned k=0; k<3; ++k) {
        if (!isfinite(light->player[k])) return 0;
        if (!light->count) continue;
        const double expected = (double)light->source[k] - light->player[k];
        if (!isfinite(expected) || !isfinite(light->direction[k]) ||
            fabs(expected - light->direction[k]) > FLT_EPSILON * fabs(expected)) return 0;
    }
    return !light->count || light->direction[1] > 0;
}

/* F31C3 projects the body itself. The copy at F2F5F may have a different
 * spin, but it must have the same centre and size. Both world matrices
 * were already checked for uniform scale by between_ball_camera. */
static inline int between_ball_receiver(const PcReplayBall *body, const PcReplayBall *shade, int copy)
{
    const int lit = copy && shade->light.count;
    if (!isfinite(shade->ground) || (lit && shade->ground != 0)) return 0;
    if (copy) {
        if (!between_light_direction(&shade->light)) return 0;
        double size = 0, other = 0;
        for (unsigned r=0; r<3; ++r) {
            size += (double)body->world[0][r] * body->world[0][r];
            other += (double)shade->world[0][r] * shade->world[0][r];
        }
        if (!(fabs(size-other) <= 0.002 * size)) return 0;
    }
    const float *d = shade->light.direction;
    for (unsigned c=0; c<4; ++c) for (unsigned r=0; r<4; ++r) {
        if ((!copy || c == 3) && body->world[c][r] != shade->world[c][r]) return 0;
        double p = c == 1 ? 0 : body->camera[c][r];
        double q = c == 3 ? (double)shade->ground * body->camera[1][r] : 0;
        if (lit) {
            if (c == 1) {
                p = -(double)d[0] * body->camera[0][r];
                q = -(double)d[2] * body->camera[2][r];
            } else p *= d[1];
        }
        if (!(fabs(shade->camera[c][r] - (p + q)) <= 32 * FLT_EPSILON * (1 + fabs(p) + fabs(q)))) return 0;
    }
    return 1;
}

/* A moving player changes the light direction. Form C(mid) P(mid) so
 * that a simultaneous camera move does not drag the shadow sideways. */
static inline void between_light_midpoint(const PcReplayBall *a, const PcReplayBall *b,
                                          const PcBallLight *x, const PcBallLight *y, double out[4][4])
{
    double d[3];
    for (unsigned k=0; k<3; ++k) d[k] = 0.5 * ((double)x->direction[k] + y->direction[k]);
    for (unsigned r=0; r<4; ++r) {
        double c[4];
        for (unsigned k=0; k<4; ++k) c[k] = 0.5 * ((double)a->camera[k][r] + b->camera[k][r]);
        for (unsigned k=0; k<4; ++k) out[r][k] = k == 1 ? -d[0]*c[0] - d[2]*c[2] : d[1]*c[k];
    }
}
#endif

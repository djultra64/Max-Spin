/* Match timing for the verified USA Game worker. djultra64. */
#ifndef TOPSPIN_SCENE_RATE_HOOKS_H
#define TOPSPIN_SCENE_RATE_HOOKS_H

#include <stdint.h>
#include "graphics_settings.h"

void topspin_scene_rate_init(int verified, TopspinCinematicFps preference);
void topspin_scene_event(void);
void topspin_scene_frame(void);
void topspin_scene_render(void);

/* Identity and observations of the guest update thread, scene_rate_adapter.c.
 * They read guest memory and never write it. Other threads are ignored. */
void topspin_motion_update(uint32_t app, uint32_t phase, uint32_t flags);
/* An intermediate that will never be drawn still consumes its serial. */
void topspin_motion_omitted(void);
/* The sequence starts with the next update and ends with the current one. */
uint32_t topspin_motion_begin(uint32_t phase, uint32_t app);
void topspin_motion_end(void);
void topspin_motion_render(uint32_t app, int begin);
void topspin_motion_overlay(void);
void topspin_motion_view(uint32_t return_pc, const uint32_t rect[4]);
void topspin_motion_actors(uint32_t owner, int begin);
void topspin_motion_tier(uint32_t return_pc, uint32_t position, uint32_t tier);
void topspin_motion_part(uint32_t return_pc);
/* Both recorded endpoints of a sample, equal when a record is applied as is. */
void topspin_motion_sample(uint32_t replay, uint32_t first, uint32_t second);

#endif

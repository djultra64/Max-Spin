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
void topspin_motion_connect(void);
/* 1 if the worker may still write a line. The rest are counted. */
int topspin_motion_line(void);
/* One guest word, if all of it can be read. */
int topspin_motion_read(uint32_t va, uint32_t *out);
void topspin_motion_update(uint32_t app, uint32_t phase, uint32_t flags);
/* Playback did not go on from the cursor it had left. */
void topspin_motion_discontinuity(void);
/* The sequence owns the update that starts it if its image is still to come,
 * and ends with the last image drawn. */
uint32_t topspin_motion_begin(uint32_t phase, uint32_t app);
void topspin_motion_end(void);
/* One original step of playback, and one call of the replay director. */
void topspin_motion_step(float from, float to);
void topspin_motion_director(void);
/* Both recorded endpoints of a sample, equal when a record is applied as is. */
void topspin_motion_sample(uint32_t replay, uint32_t first, uint32_t second);
void topspin_motion_render(uint32_t app, int begin);
void topspin_motion_overlay(void);
void topspin_motion_leave(uint32_t return_pc);
/* At the entry of 6D150: its stack and the camera F0330 is drawing. */
void topspin_motion_view(uint32_t esp, uint32_t entry);
/* The gates of a body, in the order of the title. */
void topspin_motion_actors(uint32_t owner, int begin);
void topspin_motion_tier(uint32_t return_pc, uint32_t position, uint32_t tier);
void topspin_motion_visible(uint32_t return_pc, int visible);
void topspin_motion_actor(uint32_t object, int begin);
/* At the entry of 74520: its stack. */
void topspin_motion_palette(uint32_t esp);
void topspin_motion_leaf(uint32_t drawable, uint32_t context);

/* Optional observers of two calls in hair_pass_trace.c, installed once before
 * the guest starts. They run on whichever thread draws and only count.
 * tier: return address, position argument and the tier the title chose.
 * leaf: one mesh and the context it is drawn with, on every route.
 * NULL costs one comparison. */
extern void (*topspin_draw_tier_observer)(uint32_t,uint32_t,uint32_t);
extern void (*topspin_draw_leaf_observer)(uint32_t,uint32_t);

#endif

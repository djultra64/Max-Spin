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
/* Once, before the guest starts. The line that ends each sequence is always
 * written. detail adds one for each camera and body, the updates around the
 * first anomaly and the check of the bones. */
void topspin_motion_connect(int detail);
/* The executor can only read a copy published by the update thread. */
struct PcFrameTag;
struct PcReplayBall;
int topspin_motion_ball(const struct PcFrameTag *tag, struct PcReplayBall *pose);
/* 1 if the worker may still write a line. The rest are counted. */
int topspin_motion_line(void);
/* One guest word, if all of it can be read. */
int topspin_motion_read(uint32_t va, uint32_t *out);
/* Around one update of the match. */
void topspin_motion_update(uint32_t app);
void topspin_motion_updated(void);
/* Playback did not go on from the cursor it had left. */
void topspin_motion_discontinuity(void);
/* A sequence goes from its first image to its last one. */
/* 0 if another thread already owns the match. */
uint32_t topspin_motion_begin(uint32_t phase, uint32_t app);
void topspin_motion_end(void);
/* One original step of playback, and one call of the replay director. */
void topspin_motion_step(float from, float to);
void topspin_motion_director(void);
/* Both recorded endpoints of a sample, equal when a record is applied as is. */
void topspin_motion_sample(uint32_t replay, uint32_t first, uint32_t second);
/* After the main camera is handed to the renderer. */
void topspin_motion_camera(uint32_t app);
/* One image, with the phase the title is in and PC_TAG_WHOLE if its update was
 * an original step. begin always has its end. */
void topspin_motion_render_begin(uint32_t app, uint32_t phase, uint32_t flags);
void topspin_motion_render_end(void);
void topspin_motion_overlay(void);
void topspin_motion_leave(uint32_t return_pc);
/* At the entry of 6D150: its stack and the camera F0330 is drawing. */
void topspin_motion_view(uint32_t esp, uint32_t entry);
/* The gates of a body, in the order of the title. A traversal asks if each one
 * is visible, looks at its enable byte and draws it with one of its routines.
 * body and direct take the object or the manager in ECX and the stack at the
 * entry. Their answer goes to body_end after the original. */
void topspin_motion_actors(uint32_t owner, uint32_t esp, int begin);
void topspin_motion_visible(uint32_t return_pc, int visible);
int topspin_motion_body(uint32_t object, uint32_t esp);
int topspin_motion_direct(uint32_t manager, uint32_t esp);
void topspin_motion_body_end(int token);
/* After 1B4CD0, the only routine that writes the triangles of a mesh. indices
 * counts them, and means nothing unless known. */
void topspin_motion_geometry(int known, uint32_t indices);
/* At the entry of 74520: its stack. Returns at once without the detail. */
void topspin_motion_palette(uint32_t esp);

/* Optional observer of three calls in hair_pass_trace.c, installed once before
 * the guest starts. It watches draws and marks the visible replay ball. NULL
 * costs one comparison. */
typedef enum {
    TOPSPIN_DRAW_TIER,                  /* 86810 starts: its stack */
    TOPSPIN_DRAW_TIER_END,              /* the tier it chose */
    TOPSPIN_DRAW_MODEL,                 /* a manager starts to draw: the manager */
    TOPSPIN_DRAW_MODEL_END,
    TOPSPIN_DRAW_MESH,                  /* 68AE0 starts: the mesh and its stack */
    TOPSPIN_DRAW_MESH_END
} TopspinDrawEvent;
extern void (*topspin_draw_observer)(TopspinDrawEvent,uint32_t,uint32_t);
void topspin_motion_draw(TopspinDrawEvent event, uint32_t a, uint32_t b);

#endif

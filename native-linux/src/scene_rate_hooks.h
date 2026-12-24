/* Match timing for the verified USA Game worker. djultra64. */
#ifndef TOPSPIN_SCENE_RATE_HOOKS_H
#define TOPSPIN_SCENE_RATE_HOOKS_H

#include "graphics_settings.h"

void topspin_scene_rate_init(int verified, TopspinCinematicFps preference);
void topspin_scene_event(void);
void topspin_scene_frame(void);

#endif

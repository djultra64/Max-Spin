/* Command boundaries of the USA Training loading pan. djultra64. */
#ifndef TOPSPIN_TRAINING_PAN_H
#define TOPSPIN_TRAINING_PAN_H

#include <stdint.h>

/* Once at worker startup. The verified loading loop takes ownership. */
int topspin_training_init(int enabled);
void topspin_training_enter(uint32_t app, uint32_t esp, uint32_t site);
void topspin_training_step(uint32_t app, uint32_t camera_return);
void topspin_training_scene(uint32_t app, uint32_t renderer, uint32_t esp);
void topspin_training_overlay(uint32_t app);
void topspin_training_end(uint32_t app);
void topspin_training_leave(void);
void topspin_training_wrap(uint32_t at, uint32_t reset);

#endif

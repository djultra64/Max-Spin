/* Command boundaries of the USA Training pans and lesson results. djultra64. */
#ifndef TOPSPIN_TRAINING_PAN_H
#define TOPSPIN_TRAINING_PAN_H

#include <stdint.h>

/* Once at worker startup. The verified loading loop takes ownership. */
int topspin_training_init(int mode);
void topspin_training_enter(uint32_t app, uint32_t esp, uint32_t site);
void topspin_training_step(uint32_t app, uint32_t camera_return);
void topspin_training_scene(uint32_t app, uint32_t renderer, uint32_t esp);
void topspin_training_overlay(uint32_t app);
void topspin_training_end(uint32_t app);
void topspin_training_leave(void);
void topspin_training_wrap(uint32_t at, uint32_t reset);

/* A result shot is observed only in Adaptive. */
void topspin_training_result_tick(uint32_t app, uint32_t esp, uint32_t site);
void topspin_training_result_before(uint32_t manager, uint32_t entry, uint32_t engine, uint32_t esp);
void topspin_training_result_after(uint32_t manager, uint32_t entry, uint32_t esp);
void topspin_training_result_ready(uint32_t loop, uint32_t esp, uint32_t exiting);
void topspin_training_result_frame(uint32_t app, uint32_t esp, uint32_t site);
void topspin_training_result_scene(uint32_t app, uint32_t esp);
void topspin_training_result_actor(uint32_t slot, uint32_t object, uint32_t esp, uint32_t site);
void topspin_training_result_light(uint32_t esp);
void topspin_training_result_restore(uint32_t site);
void topspin_training_result_overlay(uint32_t app, uint32_t esp);
void topspin_training_result_end(uint32_t app, uint32_t esp);

#endif

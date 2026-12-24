/* Visual work between two original steps, through the title's own functions.
 * Own work: djultra64. */
#ifndef TOPSPIN_SCENE_VISUAL_POSE_H
#define TOPSPIN_SCENE_VISUAL_POSE_H
#include <stdint.h>

/* Each call leaves every guest register, the FP stack and the host rounding
 * mode as they were. A return of 0 means the function did not return to its
 * caller cleanly: nothing else may be called this way in the sequence. */

/* Recorded bodies between index-1 and index. A body that the pair cannot
 * interpolate because it leaves at index keeps its last pose until then. */
int topspin_pose_sample(uint32_t replay, uint32_t index, float alpha, uint32_t *kept);
/* One advance of a body and its attachments at the rate set in guest memory. */
int topspin_pose_animate(uint32_t root);
/* Points that follow the bones of the replay, derived again from the pose. */
int topspin_pose_attach(uint32_t replay);

/* Draw the replay cameras of one update. The title moves a crane and averages
 * its targets once per drawn frame, so an intermediate draws half of that step
 * and puts the state back. Returns 0 if a camera had to keep the plain call. */
int topspin_pose_cameras(uint32_t director, int half, void (*render)(void));

#endif

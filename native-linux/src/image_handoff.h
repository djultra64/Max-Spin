#ifndef TOPSPIN_IMAGE_HANDOFF_H
#define TOPSPIN_IMAGE_HANDOFF_H
/* Exit codes shared by the mode executables and the supervisor.
 * Keep native-linux/launch.py and recomplauncher.json in sync. */
enum { TOPSPIN_HANDOFF_IO_ERROR = 74, TOPSPIN_VULKAN_STARTUP_ERROR = 123 };
/* Own work: djultra64. Configure before bridge initialization/guest threads.
 * Optional TOPSPIN_LAUNCH_PAGE_IN/OUT contain raw 4096-byte snapshots.
 * Returns 1 on success, 0 for invalid input or failed output preparation. */
int topspin_image_handoff_init(void);
#ifdef _WIN32
/* 1 once this image has left a complete page, so another one follows. */
int topspin_image_handoff_saved(void);
#endif
#endif

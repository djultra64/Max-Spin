/* Opt-in Max Spin save namespace for POSIX consumers. Own work: djultra64. */
#ifndef XBOX_KERNEL_SAVE_POSIX_H
#define XBOX_KERNEL_SAVE_POSIX_H

#include <stddef.h>

/* Select the layout before starting a worker. A present but invalid marker
 * is an error. The selected marker must stay the same for this worker. */
int xbox_posix_save_configure(const char *save_dir);
int xbox_posix_save_title(const char *save_dir, char *path, size_t capacity);
/* Map a translated or RootDirectory-relative host path before the save hook. */
int xbox_posix_save_map(char *path, size_t capacity);
int xbox_posix_save_is_user_data(const char *path);
int xbox_posix_save_is_generation(const char *path);
/* Match existing FATX path components below the selected or staged title. */
int xbox_posix_save_match(char *path, size_t root_length);

#define XBOX_POSIX_SAVE_TITLE "4d530035"
#endif

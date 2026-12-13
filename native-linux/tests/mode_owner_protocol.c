/* Exercise the production pipe protocol, with no display server or rendering.
 * The worker treats the owner's process ID as an opaque handle. djultra64. */
#include "window_host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int start(void *unused, TopspinWindowInfo *info)
{
    const char *width = getenv("TOPSPIN_WINDOW_WIDTH");
    const char *height = getenv("TOPSPIN_WINDOW_HEIGHT");
    (void)unused;
    if (!width || strcmp(width, "2560") || !height || strcmp(height, "1440"))
        return 0;
    *info = (TopspinWindowInfo){(uint32_t)getpid(), 2560, 1440};
    fprintf(stderr, "[MODE-IPC] owner=%u no display\n", info->window);
    return 1;
}

static int events(void *unused)
{
    const char *path = getenv("MODE_FIXTURE_CLOSE");
    (void)unused;
    return !path || access(path, F_OK) != 0;
}

static void delay(void *unused) { (void)unused; usleep(1000); }
static void stop(void *unused) { (void)unused; }

int main(void)
{
    TopspinWindowHostOps ops = {NULL, start, events, delay, stop};
    return topspin_window_host_run(&ops, STDIN_FILENO, STDOUT_FILENO);
}

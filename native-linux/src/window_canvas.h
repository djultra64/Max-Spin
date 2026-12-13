/* Opening the shared display in a new process. Own work: djultra64. */
#ifndef MAXSPIN_WINDOW_CANVAS_H
#define MAXSPIN_WINDOW_CANVAS_H
#include "pc_vulkan.h"
#include <string.h>

static inline PcVkResult topspin_open_window_canvas(int attached,const char *driver)
{
    if(!pc_vk_open_canvas(1280,720)) return PC_VK_FAILED;
    /* An independent Wayland surface needs its first commit for the compositor
     * to map it. An existing owner is already mapped. Leave its last content
     * alone until this worker actually has a frame. */
    if(attached || !driver || strcmp(driver,"wayland")) return PC_VK_SKIPPED;
    return pc_vk_present(NULL);
}
#endif

/* Map a decoded, linear YUY2 picture directly to a normalized PC video plane.
 * Our supported intro contains 640x480, 4:3 frames. Its screen rectangle may
 * be widescreen even when the source is not. Own work: djultra64. */
#include "xdk_overlay_plane.h"
#include <string.h>

static int inside(TopspinVideoRect r, uint32_t width, uint32_t height)
{
    return r.left < r.right && r.top < r.bottom &&
           r.right <= width && r.bottom <= height;
}

int topspin_overlay_plane(TopspinVideoSurface surface, TopspinVideoRect src,
                          TopspinVideoRect dst, TopspinOverlayPlane *plane)
{
    const uint32_t w = (surface.size & 4095) + 1;
    const uint32_t h = ((surface.size >> 12) & 4095) + 1;
    const uint32_t stride = ((surface.size >> 24) + 1) * 64;
    const uint32_t address = surface.data & 0x0fffffffu;
    const uint32_t end = address < 0x04000000u ? 0x04000000u : 0x08000000u;
    if (!plane) return 0;
    memset(plane, 0, sizeof *plane);
    if (((surface.format >> 8) & 255) != 0x24 || !surface.size ||
        !inside(src,w,h) || !inside(dst,1280,720) || (src.left & 1) ||
        src.right - src.left > 1920 || src.bottom - src.top > 1080 ||
        2 * w > stride || (address & 1) ||
        (uint64_t)address + (src.bottom - 1) * stride + 2 * ((src.right + 1) & ~1u) > end)
        return 0;
    const int wide = dst.right > 640 || dst.bottom > 480;
    const uint32_t screen_w = wide ? 1280 : 640, screen_h = wide ? 720 : 480;
    plane->address = address + src.top * stride;
    plane->pitch = stride;
    plane->first_x = src.left;
    plane->width = src.right - src.left;
    plane->height = src.bottom - src.top;
    plane->x = (float)dst.left / screen_w;
    plane->y = (float)dst.top / screen_h;
    plane->w = (float)(dst.right - dst.left) / screen_w;
    plane->h = (float)(dst.bottom - dst.top) / screen_h;
    plane->cover = !dst.left && !dst.top && dst.right == screen_w && dst.bottom == screen_h;
    const int display_wide = wide && !(plane->cover && plane->width * 3 == plane->height * 4);
    plane->aspect_num = display_wide ? 16 : 4;
    plane->aspect_den = display_wide ? 9 : 3;
    return 1;
}

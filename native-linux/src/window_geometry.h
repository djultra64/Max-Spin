/* PC client geometry. The internal raster is independent of this fit. djultra64. */
#ifndef MAX_SPIN_WINDOW_GEOMETRY_H
#define MAX_SPIN_WINDOW_GEOMETRY_H

/* The window manager can clamp width and height independently during creation.
 * Reserve at least the space used for the SDL desktop frame on Linux. */
static inline int topspin_fit_window(int requested_w, int requested_h,
                                     int work_w, int work_h,
                                     int frame_w, int frame_h, int *w, int *h)
{
    if (!w || !h || requested_w <= 0 || requested_h <= 0 ||
        frame_w < 0 || frame_h < 0 || work_w < 1 || work_h < 1)
        return 0;
    if (frame_w < 32) frame_w = 32;
    if (frame_h < 64) frame_h = 64;
    if (work_w <= frame_w || work_h <= frame_h)
        return 0;
    int units = requested_w / 16;
    if (units > requested_h / 9) units = requested_h / 9;
    if (units > (work_w - frame_w) / 16) units = (work_w - frame_w) / 16;
    if (units > (work_h - frame_h) / 9) units = (work_h - frame_h) / 9;
    if (units < 20) return 0; /* 320 x 180 minimum */
    *w = 16 * units;
    *h = 9 * units;
    return 1;
}
#endif

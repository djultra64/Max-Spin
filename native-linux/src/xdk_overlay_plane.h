/* Direct movie-surface interface. Own work: djultra64. */
#ifndef TOPSPIN_XDK_OVERLAY_PLANE_H
#define TOPSPIN_XDK_OVERLAY_PLANE_H

#include <stdint.h>

typedef struct { uint32_t left, top, right, bottom; } TopspinVideoRect;
typedef struct { uint32_t data, format, size; } TopspinVideoSurface;

typedef struct {
    uint32_t address;                 /* physical address of the first visible row */
    uint32_t pitch;                   /* bytes between rows */
    uint32_t first_x;                 /* first visible pixel in each row (even) */
    uint32_t width, height;           /* visible source window */
    float x, y, w, h;                 /* destination, fractions of the reference screen */
    uint32_t aspect_num, aspect_den;  /* shape of the reference screen */
    int cover;                        /* the destination is the whole reference screen */
} TopspinOverlayPlane;

/* Copy only a supported visible area of a linear movie surface. */
int topspin_overlay_plane(TopspinVideoSurface, TopspinVideoRect source,
                          TopspinVideoRect destination, TopspinOverlayPlane *);
int topspin_overlay_start(void (*present)(void));
void topspin_overlay_before_present(void);

#endif

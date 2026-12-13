/* X11 sends hardware keycodes in SDL_KeyboardEvent.raw. Retain only keys
 * that were down at the focus boundary. Own work: djultra64. */
#ifndef TOPSPIN_KEYBOARD_FOCUS_H
#define TOPSPIN_KEYBOARD_FOCUS_H
#include <string.h>

typedef struct TopspinKeyHold {
    unsigned char held[32];
    int pending;
} TopspinKeyHold;

static inline int topspin_held_keys_refresh(TopspinKeyHold *hold, const unsigned char keys[32])
{
    int pending = 0;
    for (unsigned i = 0; i < sizeof hold->held; i++) {
        hold->held[i] &= keys[i];
        pending |= hold->held[i];
    }
    hold->pending = pending;
    return pending;
}

static inline void topspin_held_keys_focus(TopspinKeyHold *hold, const unsigned char *keys)
{
    memset(hold, 0, sizeof *hold);
    if (keys) {
        memcpy(hold->held, keys, sizeof hold->held);
        topspin_held_keys_refresh(hold, keys);
    }
}

static inline int topspin_held_key_event(TopspinKeyHold *hold, unsigned raw, int down)
{
    if (!raw || raw >= 256) return 1;
    unsigned char bit = (unsigned char)(1u << (raw % 8));
    if (!down) hold->held[raw / 8] &= (unsigned char)~bit;
    return !(hold->held[raw / 8] & bit);
}
#endif

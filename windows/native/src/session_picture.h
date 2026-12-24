/* What the game window shows while no mode is drawing in it. djultra64. */
#ifndef MAX_SPIN_SESSION_PICTURE_H
#define MAX_SPIN_SESSION_PICTURE_H
#include <windows.h>
/* From a mode to the window's owner. HOLD is sent before the mode ends. Its
 * WPARAM is a section with the mode's last image, as a handle the owner now
 * has to close: B,G,R,X rows from the top, with width and height in the low
 * and high words of LPARAM. Zero for black. SHOWN is posted once the next mode
 * covers that. */
enum { MAXSPIN_PICTURE_HOLD = WM_APP + 1, MAXSPIN_PICTURE_SHOWN };
/* Returns 1 when the message was for the picture and result is the answer. */
int session_picture_message(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT *result);
#endif

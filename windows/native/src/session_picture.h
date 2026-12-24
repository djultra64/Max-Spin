/* What the game window shows while no mode is drawing in it. djultra64. */
#ifndef MAX_SPIN_SESSION_PICTURE_H
#define MAX_SPIN_SESSION_PICTURE_H
#include <windows.h>
/* From a mode to the window's owner. HOLD is sent before the mode ends, with
 * 1 to keep its last image or 0 for black. SHOWN is posted once the next mode
 * covers that. */
enum { MAXSPIN_PICTURE_HOLD = WM_APP + 1, MAXSPIN_PICTURE_SHOWN };
/* Returns 1 when the message was for the picture and result is the answer. */
int session_picture_message(HWND window, UINT message, WPARAM w, LRESULT *result);
#endif
/* The last image of a mode in the persistent window. Own work: djultra64. */
#ifndef MAX_SPIN_SESSION_PICTURE_H
#define MAX_SPIN_SESSION_PICTURE_H
#include <windows.h>

/* Every mode is one worker process with a generation number, counted from 1.
 * The messages carry that number and nothing else:
 *  SHOWN is posted once the mode's view covers the window.
 *  HOLD is sent before the mode ends, when its picture is on the page.
 * They are only notifications. What they announce is on this page, which the
 * window's owner makes and every worker inherits. */
enum { MAXSPIN_PICTURE_HOLD = WM_APP + 1, MAXSPIN_PICTURE_SHOWN };
typedef struct {
    volatile LONG shown;    /* the last generation whose view covered the window */
    volatile LONG ready;    /* the generation that the rest belongs to, set last */
    UINT32 width, height;   /* B,G,R,X rows from the top, width * 4 bytes each */
    UINT64 section;         /* with those rows, as a handle of the worker */
} SessionPicturePage;
#define SESSION_PICTURE_PAGE "MAX_SPIN_PICTURE_PAGE"            /* inherited handle */
#define SESSION_PICTURE_GENERATION "TOPSPIN_WORKER_GENERATION"

/* A window of 5120x2880 still fits. A larger one goes black. */
enum { SESSION_PICTURE_MAX_SIDE = 16384, SESSION_PICTURE_MAX_BYTES = 64 << 20 };
/* Timer numbers from here on belong to the picture. No number is used twice. */
#define SESSION_PICTURE_TIMERS ((UINT_PTR)0x50000000)

/* For the window's owner, on its thread. Without a page there is no picture
 * and the window goes black between modes. */
int session_picture_open(void);
void session_picture_close(void);
/* A worker runs. `process` stays the caller's, open until session_picture_ended. */
void session_picture_started(HANDLE process, DWORD generation);
/* That worker has ended. Its messages have no effect from here on. */
void session_picture_ended(HWND window);
/* Black now. */
void session_picture_clear(HWND window);
/* Returns 1 when the message was for the picture and result is the answer. */
int session_picture_message(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT *result);
#endif

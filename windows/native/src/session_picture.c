/* Every mode draws in a view of its own, which Windows destroys with the
 * process. The window below it then shows through until the next mode has an
 * image. Keep the last image there instead of an unpainted surface.
 * The mode hands over its own copy of that image. A copy of the screen or of
 * the window is not reliable: a driver may show images without the desktop.
 * Own work: djultra64. */
#include "session_picture.h"

/* The next mode's view needs a few refreshes to cover the window for certain. */
enum { FORGET_TIMER = 1, FORGET_MS = 250 };

static HBITMAP picture;
static HANDLE section; /* the picture's pixels */
static int picture_width, picture_height;

static void drop(void)
{
    if (picture) DeleteObject(picture);
    if (section) CloseHandle(section);
    picture = NULL;
    section = NULL;
}

static void draw(HDC target, HWND window)
{
    RECT client;
    if (!GetClientRect(window, &client)) return;
    HDC source = picture ? CreateCompatibleDC(target) : NULL;
    if (source) {
        HGDIOBJ previous = SelectObject(source, picture);
        SetStretchBltMode(target, COLORONCOLOR);
        BOOL drawn = StretchBlt(target, 0, 0, client.right, client.bottom,
                                source, 0, 0, picture_width, picture_height, SRCCOPY);
        SelectObject(source, previous);
        DeleteDC(source);
        if (drawn) return;
    }
    FillRect(target, &client, (HBRUSH)GetStockObject(BLACK_BRUSH));
}

/* Paint now, under the mode's view as well. A repaint after the view is gone
 * would leave the old surface visible for an image or two. */
static void draw_below(HWND window)
{
    HDC below = GetDCEx(window, NULL, DCX_CACHE);
    if (!below) return;
    draw(below, window);
    ReleaseDC(window, below);
    GdiFlush();
}

/* Without a picture the window goes black, never to an older mode's image. */
static int hold(HWND window, HANDLE pixels, int width, int height)
{
    drop();
    section = pixels;
    if (pixels && width && height) {
        BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader, .biWidth = width,
            .biHeight = -height, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
        void *mapped;
        picture = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &mapped, pixels, 0);
        picture_width = width;
        picture_height = height;
    }
    draw_below(window);
    return picture != NULL;
}

int session_picture_message(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT *result)
{
    *result = 0;
    switch (message) {
    case WM_ERASEBKGND:
        *result = 1;
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC target = BeginPaint(window, &paint);
        if (target) draw(target, window);
        EndPaint(window, &paint);
        return 1;
    }
    case WM_SIZE:
        /* Not only the new strips: the whole picture has another scale. */
        if (picture) InvalidateRect(window, NULL, FALSE);
        return 0;
    case MAXSPIN_PICTURE_HOLD:
        KillTimer(window, FORGET_TIMER);
        *result = hold(window, (HANDLE)w, LOWORD(l), HIWORD(l));
        return 1;
    case MAXSPIN_PICTURE_SHOWN:
        SetTimer(window, FORGET_TIMER, FORGET_MS, NULL);
        return 1;
    case WM_TIMER:
        if (w != FORGET_TIMER) return 0;
        /* A mode that stops without a word leaves black, not this picture. */
        KillTimer(window, FORGET_TIMER);
        drop();
        draw_below(window);
        return 1;
    case WM_DESTROY:
        drop();
        return 0;
    }
    return 0;
}

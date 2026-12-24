/* Every mode draws in a view of its own, which Windows destroys with the
 * process. The window below it then shows through until the next mode has an
 * image. Keep the last image there instead of an unpainted surface.
 * Own work: djultra64. */
#include "session_picture.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 2 /* Also what the GPU draws. Windows 8.1. */
#endif

static HBITMAP picture;
static int picture_width, picture_height;

static void drop(void)
{
    if (picture) DeleteObject(picture);
    picture = NULL;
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

/* Without a picture the window goes black, never to an older mode's image. */
static int hold(HWND window, int keep)
{
    RECT client;
    drop();
    if (IsIconic(window) || !GetClientRect(window, &client) || !client.right || !client.bottom)
        return 0;
    HDC screen = keep ? GetDC(NULL) : NULL;
    HDC target = screen ? CreateCompatibleDC(screen) : NULL;
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader, .biWidth = client.right,
        .biHeight = -client.bottom, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    void *pixels;
    HBITMAP copy = target ? CreateDIBSection(target, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
    if (copy) {
        HGDIOBJ previous = SelectObject(target, copy);
        BOOL copied = PrintWindow(window, target, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
        SelectObject(target, previous);
        if (copied) {
            picture = copy;
            picture_width = client.right;
            picture_height = client.bottom;
        } else {
            DeleteObject(copy);
        }
    }
    if (target) DeleteDC(target);
    if (screen) ReleaseDC(NULL, screen);
    /* Paint now, under the mode's view as well. A repaint after the view is
     * gone would leave the old surface visible for an image or two. */
    HDC below = GetDCEx(window, NULL, DCX_CACHE);
    if (below) {
        draw(below, window);
        ReleaseDC(window, below);
        GdiFlush();
    }
    return picture != NULL;
}

int session_picture_message(HWND window, UINT message, WPARAM w, LRESULT *result)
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
    case MAXSPIN_PICTURE_HOLD:
        *result = hold(window, w != 0);
        return 1;
    case MAXSPIN_PICTURE_SHOWN:
        drop();
        return 1;
    case WM_DESTROY:
        drop();
        return 0;
    }
    return 0;
}
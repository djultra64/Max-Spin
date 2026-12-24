/* Every mode draws in a view of its own, which Windows destroys with the
 * process. The window below it then shows through until the next mode has an
 * image. Keep the last image there instead of an unpainted surface.
 * The mode offers its own copy of that image. A copy of the screen or of the
 * window is not reliable: a driver may show images without the desktop.
 * The picture that is painted is always memory of this process. A handle is
 * only taken from the worker that runs now, and closed before returning.
 * Own work: djultra64. */
#include "session_picture.h"
#include <stdio.h>
#include <string.h>

/* The next mode's view needs a few refreshes to cover the window for certain. */
enum { FORGET_MS = 250 };

static HANDLE page_section;
static SessionPicturePage *page;
static HANDLE worker;                   /* the caller's */
static DWORD worker_generation;         /* 0: none runs */

static HBITMAP picture;
static DWORD picture_generation;
static int picture_width, picture_height;

static UINT_PTR last_timer = SESSION_PICTURE_TIMERS, armed_timer;
static DWORD armed_generation;

int session_picture_open(void)
{
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    char handle[32];
    page_section = CreateFileMappingW(INVALID_HANDLE_VALUE, &inherit, PAGE_READWRITE, 0, sizeof *page, NULL);
    if (page_section) page = MapViewOfFile(page_section, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof *page);
    snprintf(handle, sizeof handle, "%llu", (unsigned long long)(uintptr_t)page_section);
    if (page && SetEnvironmentVariableA(SESSION_PICTURE_PAGE, handle)) return 1;
    session_picture_close();
    return 0;
}

void session_picture_close(void)
{
    SetEnvironmentVariableA(SESSION_PICTURE_PAGE, NULL);
    if (page) UnmapViewOfFile(page);
    if (page_section) CloseHandle(page_section);
    page = NULL;
    page_section = NULL;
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

/* A timer message can already be in the queue. Its number no longer counts. */
static void disarm(HWND window)
{
    if (armed_timer) KillTimer(window, armed_timer);
    armed_timer = 0;
}

static void keep(HWND window, HBITMAP next)
{
    HBITMAP old = picture;
    disarm(window);
    picture = next;
    draw_below(window);
    if (old) DeleteObject(old);
}

void session_picture_clear(HWND window)
{
    if (picture) keep(window, NULL);
    else disarm(window);
}

/* Copy the rows out of the worker's section. The size on the page is only
 * believed when the section really has that many bytes. */
static HBITMAP copy_offered(const SessionPicturePage *offer)
{
    const UINT64 bytes = (UINT64)offer->width * offer->height * 4;
    HANDLE section = NULL;
    HBITMAP copy = NULL;
    if (!offer->width || !offer->height || offer->width > SESSION_PICTURE_MAX_SIDE ||
        offer->height > SESSION_PICTURE_MAX_SIDE || bytes > SESSION_PICTURE_MAX_BYTES)
        return NULL;
    if (!DuplicateHandle(worker, (HANDLE)(uintptr_t)offer->section, GetCurrentProcess(), &section,
                         FILE_MAP_READ, FALSE, 0))
        return NULL;
    const void *rows = MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0);
    MEMORY_BASIC_INFORMATION memory;
    if (rows && VirtualQuery(rows, &memory, sizeof memory) == sizeof memory &&
        memory.State == MEM_COMMIT && memory.RegionSize >= bytes) {
        BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader, .biWidth = (LONG)offer->width,
            .biHeight = -(LONG)offer->height, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
        void *pixels = NULL;
        copy = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
        if (copy) memcpy(pixels, rows, (size_t)bytes);
    }
    if (rows) UnmapViewOfFile(rows);
    CloseHandle(section);
    return copy;
}

/* Only from the worker that runs now, and once. If its picture cannot be had
 * the window goes black, never to an older mode's image. */
static int hold(HWND window, WPARAM from)
{
    if (!page || !worker_generation || from != worker_generation ||
        InterlockedCompareExchange(&page->ready, 0, (LONG)worker_generation) != (LONG)worker_generation)
        return 0;
    const SessionPicturePage offer = *page;
    HBITMAP copy = copy_offered(&offer);
    if (copy) {
        picture_width = (int)offer.width;
        picture_height = (int)offer.height;
        picture_generation = worker_generation;
    }
    keep(window, copy);
    return copy != NULL;
}

/* The worker that runs now covers the picture of an earlier one. One that
 * comes late, after the same worker's own picture, must not touch it. */
static void shown(HWND window, WPARAM from)
{
    if (!picture || !worker_generation || from != worker_generation ||
        picture_generation == worker_generation) return;
    disarm(window);
    if (!SetTimer(window, ++last_timer, FORGET_MS, NULL)) {
        session_picture_clear(window);
        return;
    }
    armed_timer = last_timer;
    armed_generation = worker_generation;
}

void session_picture_started(HANDLE process, DWORD generation)
{
    worker = process;
    worker_generation = generation;
}

void session_picture_ended(HWND window)
{
    /* It covered an older picture and left none, or the message or the timer
     * for that was lost. Both show black, not the older picture again. */
    if (picture && worker_generation && picture_generation != worker_generation && page &&
        InterlockedCompareExchange(&page->shown, 0, 0) == (LONG)worker_generation)
        session_picture_clear(window);
    worker = NULL;
    worker_generation = 0;
}

int session_picture_message(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT *result)
{
    (void)l;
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
        *result = hold(window, w);
        return 1;
    case MAXSPIN_PICTURE_SHOWN:
        shown(window, w);
        return 1;
    case WM_TIMER:
        if (w <= SESSION_PICTURE_TIMERS || w > last_timer) return 0;
        if (w != armed_timer) return 1;
        /* A mode that stops without a word leaves black, not this picture. */
        if (armed_generation == worker_generation) session_picture_clear(window);
        else disarm(window);
        return 1;
    case WM_DESTROY:
        disarm(window);
        if (picture) DeleteObject(picture);
        picture = NULL;
        return 0;
    }
    return 0;
}

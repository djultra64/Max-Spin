/* Brief sharing conflicts can follow a close on a newly written page.
 * Keep file access, exclusive creation and atomic replacement unchanged.
 * Own work: djultra64. */
#ifndef MAXSPIN_PAGE_IO_WINDOWS_H
#define MAXSPIN_PAGE_IO_WINDOWS_H
#include <windows.h>

static inline int page_retry(DWORD error, unsigned attempt)
{
    if (attempt >= 12 || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION)) {
        SetLastError(error);
        return 0;
    }
    Sleep(25);
    return 1;
}

static inline HANDLE page_open(const wchar_t *path, DWORD access, DWORD share,
                               DWORD creation, DWORD flags)
{
    for (unsigned attempt = 0;; ++attempt) {
        HANDLE file = CreateFileW(path, access, share, NULL, creation, flags, NULL);
        if (file != INVALID_HANDLE_VALUE || !page_retry(GetLastError(), attempt)) return file;
    }
}

static inline BOOL page_remove(const wchar_t *path)
{
    for (unsigned attempt = 0;; ++attempt) {
        if (DeleteFileW(path)) return TRUE;
        if (!page_retry(GetLastError(), attempt)) return FALSE;
    }
}
#endif

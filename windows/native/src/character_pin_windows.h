/* Keep validated names stable when a copy finishes during startup. djultra64. */
#ifndef TOPSPIN_CHARACTER_PIN_WINDOWS_H
#define TOPSPIN_CHARACTER_PIN_WINDOWS_H
#include <windows.h>

/* The whole session validation shares one allowance across every component.
 * Keep all previously verified ancestors pinned until success or rollback. */
enum { TOPSPIN_CHARACTER_PIN_WAITS = 12 };

static HANDLE topspin_character_pin(const wchar_t *path, DWORD extra_access, unsigned *remaining)
{
    for (;;) {
        HANDLE file = CreateFileW(path, GENERIC_READ | extra_access, FILE_SHARE_READ,
                                  NULL, OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (file != INVALID_HANDLE_VALUE) return file;
        DWORD error = GetLastError();
        if (!*remaining || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION))
            return INVALID_HANDLE_VALUE;
        --*remaining;
        Sleep(25);
    }
}
#endif

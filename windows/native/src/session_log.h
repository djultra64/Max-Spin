/* MaxSpin.log, seen from the launcher. Own work: djultra64.
 *
 * The workers write into a pipe and a thread of the launcher copies it to the
 * file. A busy disk then stops no worker, and because the launcher outlives
 * them, the file also receives all that a worker wrote before it was ended:
 * by _exit, by a fault, by Windows without calling any handler, or from outside.
 * The launcher's own lines take the same way, so everything keeps its order. */
#ifndef MAXSPIN_SESSION_LOG_H
#define MAXSPIN_SESSION_LOG_H
#include <windows.h>
#include <stdio.h>

typedef struct {
    HANDLE file, read, write, thread;   /* write is NULL without a pipe */
    volatile LONG ending;
} SessionLog;

static DWORD session_log_put(HANDLE file, const char *text, DWORD size)
{
    DWORD done = 0, put;
    while (done < size && WriteFile(file, text + done, size - done, &put, NULL) && put) done += put;
    return done;
}

static DWORD WINAPI session_log_copy(void *context)
{
    static char text[1 << 16];
    SessionLog *log = context;
    unsigned long long lost = 0;
    DWORD got;
    int last = 0;
    while (!last && ReadFile(log->read, text, sizeof text, &got, NULL)) {
        /* session_log_end marks the end of the text with a zero. */
        if (InterlockedCompareExchange(&log->ending, 0, 0)) {
            DWORD end = got;
            while (end && text[end - 1]) end--;
            if (end) { got = end - 1; last = 1; }
        }
        /* A full disk must not stop the game. Leave out what it refuses, and
         * say how much as soon as there is room again. */
        if (lost) {
            char line[80];
            int n = snprintf(line, sizeof line,
                             "\r\n[LAUNCH] %llu bytes of the log could not be written\r\n", lost);
            if (session_log_put(log->file, line, (DWORD)n) == (DWORD)n) lost = 0;
        }
        lost += got - (lost ? 0 : session_log_put(log->file, text, got));
    }
    return 0;
}

/* Takes the file over. The result is what the workers inherit: the pipe, or
 * the file itself when there is none. */
static HANDLE session_log_begin(SessionLog *log, HANDLE file)
{
    log->file = file;
    if (!CreatePipe(&log->read, &log->write, NULL, 1u << 20)) {
        log->write = NULL;
        return file;
    }
    if (!SetHandleInformation(log->write, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
        !(log->thread = CreateThread(NULL, 0, session_log_copy, log, 0, NULL))) {
        CloseHandle(log->read);
        CloseHandle(log->write);
        log->write = NULL;
        return file;
    }
    SetHandleInformation(file, HANDLE_FLAG_INHERIT, 0);
    return log->write;
}

/* Returns when everything written so far is in the file. The pipe alone would
 * not end while another process, such as a crash reporter, still holds it. */
static void session_log_end(SessionLog *log)
{
    if (log->write) {
        DWORD put;
        InterlockedExchange(&log->ending, 1);
        WriteFile(log->write, "", 1, &put, NULL);
        CloseHandle(log->write);
        log->write = NULL;
        WaitForSingleObject(log->thread, INFINITE);
        CloseHandle(log->thread);
        CloseHandle(log->read);
    }
    if (log->file) CloseHandle(log->file);
    log->file = NULL;
}
#endif

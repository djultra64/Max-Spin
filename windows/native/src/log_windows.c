/* MaxSpin.log, seen from a worker. Own work: djultra64.
 *
 * The C runtime leaves a redirected stderr unbuffered and then writes it one
 * character at a time: a report of a few lines held its thread for milliseconds.
 * Here stderr collects the text of one call, and the call ends by writing it at
 * once. The launcher reads the other end (session_log.h), so a finished line is
 * safe whatever ends this process next: _exit with a stream lock held, a driver
 * that hangs in its shutdown, damage to the heap, or an outside kill.
 *
 * log_wraps.cmake leads the calls of the whole program here, the runtime
 * libraries included. */
#include "host_windows.h"
#include <windows.h>
#include <io.h>
#include <signal.h>
#include <stdarg.h>

extern int __real_vfprintf(FILE *, const char *, va_list);
extern int __real___mingw_vfprintf(FILE *, const char *, va_list);
extern size_t __real_fwrite(const void *, size_t, size_t, FILE *);
extern int __real_fputs(const char *, FILE *);
extern int __real_fputc(int, FILE *);

static FILE *log_stream;                    /* stderr, once it is buffered */
static char log_text[1 << 16];
static LPTOP_LEVEL_EXCEPTION_FILTER next_filter;

static int sent(FILE *stream, int result)
{
    if (stream == log_stream) fflush(stream);
    return result;
}
int __wrap_vfprintf(FILE *stream, const char *format, va_list values)
{
    return sent(stream, __real_vfprintf(stream, format, values));
}
int __wrap___mingw_vfprintf(FILE *stream, const char *format, va_list values)
{
    return sent(stream, __real___mingw_vfprintf(stream, format, values));
}
int __wrap_fprintf(FILE *stream, const char *format, ...)
{
    va_list values;
    va_start(values, format);
    int result = sent(stream, __real_vfprintf(stream, format, values));
    va_end(values);
    return result;
}
int __wrap___mingw_fprintf(FILE *stream, const char *format, ...)
{
    va_list values;
    va_start(values, format);
    int result = sent(stream, __real___mingw_vfprintf(stream, format, values));
    va_end(values);
    return result;
}
size_t __wrap_fwrite(const void *data, size_t size, size_t count, FILE *stream)
{
    size_t result = __real_fwrite(data, size, count, stream);
    sent(stream, 0);
    return result;
}
int __wrap_fputs(const char *text, FILE *stream)
{
    return sent(stream, __real_fputs(text, stream));
}
/* The toolchain's formatter passes each of its characters through here. */
int __wrap_fputc(int character, FILE *stream)
{
    int result = __real_fputc(character, stream);
    return character == '\n' ? sent(stream, result) : result;
}

/* For what other libraries left in the streams, before the process ends. */
void topspin_windows_log_flush(void)
{
    fflush(stdout);
    fflush(stderr);
}
static void log_abort(int number)
{
    (void)number;
    topspin_windows_log_flush();
}
static LONG WINAPI log_failure(EXCEPTION_POINTERS *exception)
{
    topspin_windows_log_flush();
    return next_filter ? next_filter(exception) : EXCEPTION_CONTINUE_SEARCH;
}

/* Call this before any other thread starts. */
void topspin_windows_buffer_log(void)
{
    HANDLE output = (HANDLE)_get_osfhandle(2);
    if (output == INVALID_HANDLE_VALUE || output == (HANDLE)(intptr_t)-2 ||
        GetFileType(output) == FILE_TYPE_CHAR)
        return;                             /* no log, or a console */
    if (setvbuf(stderr, log_text, _IOFBF, sizeof log_text)) return;
    log_stream = stderr;
    signal(SIGABRT, log_abort);
    next_filter = SetUnhandledExceptionFilter(log_failure);
}

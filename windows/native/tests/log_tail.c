/* The log keeps its last line however a worker ends. Own work: djultra64. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "host_windows.h"
#include "session_log.h"
enum { LINES = 2000 };
/* The runtime libraries call the plain one, the title the toolchain's own. */
extern int plain_fprintf(FILE *, const char *, ...) __asm__("fprintf");
static const wchar_t *const endings[] = {L"return", L"exit", L"kill", L"fail-fast", L"fault", L"abort"};
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static DWORD WINAPI hold_stream(LPVOID ready)
{
    _lock_file(stderr);
    SetEvent(ready);
    Sleep(INFINITE);
    return 0;
}
static int worker(int ending)
{
    topspin_windows_buffer_log();
    for (int i = 0; i < LINES; i++) {
        fprintf(stderr, "title %d ", i);
        plain_fprintf(stderr, "runtime %d ", i);
        fputs("text", stderr);
        fwrite(" bytes", 1, 6, stderr);
        fputc('\n', stderr);
    }
    IO_COUNTERS io;
    if (!GetProcessIoCounters(GetCurrentProcess(), &io)) return 3;
    if (!ending) return io.WriteOperationCount > 5 * LINES + 100 ? 4 : 0;
    /* A stream lock that nobody will release must cost no line. */
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ending < 4 && ready && CreateThread(NULL, 0, hold_stream, ready, 0, NULL))
        WaitForSingleObject(ready, INFINITE);
    if (ending == 1) _exit(0);
    if (ending == 2) TerminateProcess(GetCurrentProcess(), 0);
    if (ending == 3) RaiseFailFastException(NULL, NULL, 0);
    if (ending == 4) RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, NULL);
    abort();
}
static int run(int ending, const wchar_t *program, const wchar_t *name, const char *expected, size_t size)
{
    static wchar_t command[33000];
    SessionLog log = {0};
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE file = CreateFileW(name, GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    HANDLE output = session_log_begin(&log, file), other = NULL;
    CHECK(output == log.write);
    /* Like a crash reporter that still holds what the worker inherited. */
    CHECK(DuplicateHandle(GetCurrentProcess(), output, GetCurrentProcess(), &other, 0, FALSE,
                          DUPLICATE_SAME_ACCESS));

    CHECK(_snwprintf(command, 33000, L"\"%ls\" --worker %d", program, ending) > 0);
    STARTUPINFOW startup = {.cb = sizeof startup, .dwFlags = STARTF_USESTDHANDLES,
                            .hStdOutput = output, .hStdError = output};
    PROCESS_INFORMATION child;
    CHECK(CreateProcessW(program, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &startup, &child));
    CloseHandle(child.hThread);
    CHECK(WaitForSingleObject(child.hProcess, 30000) == WAIT_OBJECT_0);
    DWORD code, written;
    CHECK(GetExitCodeProcess(child.hProcess, &code));
    CloseHandle(child.hProcess);
    CHECK(ending > 2 ? code != 0 : code == 0);
    CHECK(WriteFile(output, "launcher\r\n", 10, &written, NULL) && written == 10);
    session_log_end(&log);
    CloseHandle(other);

    FILE *stream = _wfopen(name, L"rb");
    char *text = malloc(size + 1);
    CHECK(stream && text);
    CHECK(fread(text, 1, size + 1, stream) == size && !memcmp(text, expected, size));
    fclose(stream);
    free(text);
    return 0;
}
int wmain(int argc, wchar_t **argv)
{
    if (argc == 3 && !wcscmp(argv[1], L"--worker")) return worker(_wtoi(argv[2]));
    static char expected[LINES * 64];
    size_t size = 0;
    for (int i = 0; i < LINES; i++)
        size += (size_t)snprintf(expected + size, sizeof expected - size,
                                 "title %d runtime %d text bytes\r\n", i, i);
    size += (size_t)snprintf(expected + size, sizeof expected - size, "launcher\r\n");

    static wchar_t program[32768], folder[MAX_PATH + 1], name[MAX_PATH];
    CHECK(GetModuleFileNameW(NULL, program, 32768) && GetTempPathW(MAX_PATH + 1, folder) &&
          GetTempFileNameW(folder, L"log", 0, name));
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    for (int i = 0; i < (int)(sizeof endings / sizeof *endings); i++) {
        CHECK(!run(i, program, name, expected, size));
        printf("PASS %ls: %d lines and the launcher's own\n", endings[i], LINES);
    }
    DeleteFileW(name);
    return 0;
}

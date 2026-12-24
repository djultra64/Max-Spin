/* Menu disk error trace. Own work: djultra64. */
#include "menu_disk_trace.h"
#include "menu_pc_sha256.h"

#include <errno.h>
#include <fenv.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

extern _Thread_local uint32_t g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern void __real_sub_0001DBC0(void);
/* kernel_file.c */
extern int xbox_LastEmptyRead(char *text, size_t size);

static int menu_identity_matches;

void topspin_menu_disk_trace_init(const void *image, size_t size)
{
    menu_identity_matches = image && size &&
        menu_pc_sha_is(image, size, TOPSPIN_MENU_XBE_SHA256);
}

static void trace_disk_error(void)
{
    struct {
        uint32_t caller_return;
        uint32_t code;
        int32_t attempts;
    } call;
    const uint32_t stack = g_esp;
    if (!g_xbox_mem_offset || stack < 0x10000u || stack > 0x04000000u - sizeof call)
        return;
    memcpy(&call, (const void *)((uintptr_t)g_xbox_mem_offset + stack), sizeof call);

    /* The verified handler takes the Disk branch only for these codes, after
     * the fourth attempt or with the -1 argument for an immediate error. */
    if (call.attempts <= 3 && call.attempts != -1)
        return;
    const char *reason;
    switch (call.code) {
    case 2:
        reason = "a stream read failed";
        break;
    case 4:
        reason = "a copy to the cache failed";
        break;
    case 5:
        reason = "a data file read failed";
        break;
    case 7:
        reason = "a file is missing";
        break;
    default:
        return;
    }

    const int saved_errno = errno;
#ifdef _WIN32
    const DWORD saved_error = GetLastError();
#endif
    fenv_t fp_environment;
    const int have_environment = fegetenv(&fp_environment) == 0;
    /* The last read is only a hint. It can belong to another file. */
    char last_read[192];
    if (!xbox_LastEmptyRead(last_read, sizeof last_read))
        strcpy(last_read, "none");
    fprintf(stderr,
        "[MENU-DISK] caller_return=0x%08" PRIx32 " code=%" PRIu32 " attempts=%" PRId32
        ": %s; last failed or empty read: %s\n",
        call.caller_return, call.code, call.attempts, reason, last_read);
    fflush(stderr);
    if (have_environment)
        fesetenv(&fp_environment);
    errno = saved_errno;
#ifdef _WIN32
    SetLastError(saved_error);
#endif
}

void __wrap_sub_0001DBC0(void)
{
    if (menu_identity_matches)
        trace_disk_error();
    __real_sub_0001DBC0();
}

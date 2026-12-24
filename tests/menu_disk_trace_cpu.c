/* Synthetic dispatch into the verified Menu Disk wrapper. Own work: djultra64. */
#include "menu_disk_trace.h"

#include <assert.h>
#include <errno.h>
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

enum { STACK_BASE = 0x00f7e100, FRAME_START = 16, RETURN_VALUE = 0x13572468 };
static unsigned char stack_memory[64];
static unsigned char expected_memory[sizeof stack_memory];
static uint32_t called_stack;
static unsigned calls;
static int expected_exceptions;
static int expected_rounding;

_Thread_local uint32_t g_esp, g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_seh_ebp;
ptrdiff_t g_xbox_mem_offset;

/* Stands in for kernel_file.c. The trace must preserve the error codes. */
int xbox_LastEmptyRead(char *text, size_t size)
{
    static unsigned asked;
    errno = ERANGE;
#ifdef _WIN32
    SetLastError(ERROR_ACCESS_DENIED);
#endif
    if (!asked++)
        return 0;
    snprintf(text, size, "error=5 offset=2048 wanted=512 file=TEST.DAT");
    return 1;
}

/* This relocation stands in for the separate generated dispatch table. */
void sub_0001DBC0(void);
static void (*volatile dispatch_entry)(void) = sub_0001DBC0;

void menu_disk_fixture_original_body(void)
{
#ifdef _WIN32
    assert(GetLastError() == ERROR_BAD_LENGTH);
#endif
    assert(errno == EDOM);
    assert(fegetround() == expected_rounding);
    assert(fetestexcept(FE_ALL_EXCEPT) == expected_exceptions);
    assert(g_esp == called_stack && g_eax == 1 && g_ebx == 2);
    assert(g_ecx == 3 && g_edx == 4 && g_esi == 5 && g_edi == 6 && g_ebp == 7);
    assert(g_seh_ebp == 8);
    assert(memcmp(stack_memory, expected_memory, sizeof stack_memory) == 0);
    ++calls;
    g_eax = RETURN_VALUE;
    g_esp += 12; /* The original has ret 8, including the saved return. */
}

static void invoke(uint32_t stack, uint32_t caller_return, uint32_t code, int32_t attempts)
{
    uint32_t frame[3] = {caller_return, code, (uint32_t)attempts};
    memset(stack_memory, 0xa5, sizeof stack_memory);
    memcpy(stack_memory + FRAME_START, frame, sizeof frame);
    memcpy(expected_memory, stack_memory, sizeof stack_memory);
    called_stack = g_esp = stack;
    g_eax = 1;
    g_ebx = 2;
    g_ecx = 3;
    g_edx = 4;
    g_esi = 5;
    g_edi = 6;
    g_ebp = 7;
    g_seh_ebp = 8;
    expected_rounding = fegetround();
    expected_exceptions = fetestexcept(FE_ALL_EXCEPT);
    const unsigned previous_calls = calls;
    errno = EDOM;
#ifdef _WIN32
    SetLastError(ERROR_BAD_LENGTH);
#endif
    dispatch_entry();
    assert(calls == previous_calls + 1);
    assert(g_eax == RETURN_VALUE && g_esp == stack + 12);
    assert(memcmp(stack_memory, expected_memory, sizeof stack_memory) == 0);
}

int main(void)
{
    const uint32_t stack = STACK_BASE + FRAME_START;
    g_xbox_mem_offset = (ptrdiff_t)((uintptr_t)stack_memory - STACK_BASE);
    assert(fesetround(FE_DOWNWARD) == 0);

    /* SHA mismatch and unavailable image each bypass observation. */
    topspin_menu_disk_trace_init("abd", 3);
    invoke(stack, 0x000f9cef, 2, 4);
    topspin_menu_disk_trace_init(NULL, 0);
    invoke(stack, 0x000f9cef, 2, 4);

    topspin_menu_disk_trace_init("abc", 3);
    invoke(stack, 0x000f9cef, 2, 3);
    invoke(stack, 0x000f9cef, 2, 0);
    invoke(stack, 0x000f9cef, 2, -2);
    invoke(stack, 0x000f9cef, 2, INT32_MIN);
    invoke(stack, 0x000f9cef, 0, 4);
    invoke(stack, 0x000f9cef, 3, 4);
    invoke(stack, 0x000f9cef, 8, 4);
    invoke(stack, 0x000f9cef, UINT32_MAX, -1);
    invoke(0x0000ffff, 0x000f9cef, 2, 4);
    invoke(0x03fffff5, 0x000f9cef, 2, 4);

    invoke(stack, 0x000f9cef, 2, 4);
    invoke(stack, 0x00097fcb, 4, -1);
    invoke(stack, 0x0009a10e, 5, 8);
    invoke(stack, 0x000f775b, 7, INT32_MAX);

    g_xbox_mem_offset = 0;
    invoke(stack, 0x000f9cef, 2, 4);
    return 0;
}

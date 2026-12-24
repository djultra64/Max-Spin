"""Exercise named events with synthetic kernel calls. Own work: djultra64.

The XDK's OpenEvent keeps the name and the returned handle in one stack slot.
A kernel call that succeeds without a handle turns the address of the name into
an event. That ended Career when a tournament opened.
"""
import os
from pathlib import Path
import shutil
import subprocess

import pytest


BRIDGE = Path(__file__).resolve().parents[1] / 'vendor/xboxrecomp/src/kernel/kernel_bridge.c'


def test_open_by_name_reaches_the_created_event(tmp_path):
    compiler = shutil.which(os.environ.get('CC', 'clang' if os.name == 'nt' else 'cc'))
    if not compiler:
        pytest.skip('C compiler required')
    source = BRIDGE.read_text(encoding='utf-8')

    def function(start):
        start = source.index(start)
        return source[start:source.index('\n}\n', start) + 3]

    path = function('static const char* bridge_get_xbox_path(uint32_t obj_attrs_va)\n{')
    table = source[source.index('#define BRIDGE_HANDLE_TAG'):
                   source.index('/* Build a native OBJECT_ATTRIBUTES')]
    opened = function('static void bridge_ObOpenObjectByName(void)\n{')
    assert 'case 189: return bridge_NtCreateNamedEvent;' in source
    assert 'case 243: return bridge_ObOpenObjectByName;' in source

    unit = tmp_path / 'named_events.c'
    unit.write_text(r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef void *HANDLE;
typedef int32_t NTSTATUS;
typedef unsigned char BOOLEAN;
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define XBOX_KERNEL_DATA_BASE 0x740000u
#define KDATA_EVENT_OBJ_TYPE 0x50u
#define DUPLICATE_SAME_ACCESS 2
#define FALSE 0
#define RECOMP_TLS
#define KERNEL_LOG_ON() 0
static uint32_t ram[1024], g_eax, args[4];
#define XBOX_TO_NATIVE(va) ((void *)((char *)ram + (va)))
#define BRIDGE_MEM32(va) (*(uint32_t *)XBOX_TO_NATIVE(va))
#define BRIDGE_MEM16(va) (*(uint16_t *)XBOX_TO_NATIVE(va))
#define STACK_ARG(i) args[i]
static int bridge_va_mapped(uint32_t va, uint32_t n) { return va + n <= sizeof ram; }
/* One host object is a reference count. */
static int objects[128], made, unnamed;
static HANDLE GetCurrentProcess(void) { return NULL; }
static void CloseHandle(HANDLE h) { if (--*(int *)h < 0) abort(); }
static int DuplicateHandle(HANDLE a, HANDLE h, HANDLE b, HANDLE *out, int c, int d, int e) {
    (void)a; (void)b; (void)c; (void)d; (void)e;
    ++*(int *)h; *out = h; return 1;
}
static NTSTATUS xbox_NtCreateEvent(HANDLE *out, void *oa, uint32_t type, BOOLEAN init) {
    if (oa || type != 1 || init) abort();
    objects[made] = 1; *out = &objects[made++]; return 0;
}
static void bridge_NtCreateEvent(void) { ++unnamed; g_eax = 0; }
''' + path + table + opened + r'''
enum { OA = 64, NAME = 96, TEXT = 128, SLOT = 512 };
static void attributes(const char *name, uint32_t flags) {
    BRIDGE_MEM32(OA) = (uint32_t)-4; BRIDGE_MEM32(OA + 4) = NAME; BRIDGE_MEM32(OA + 8) = flags;
    BRIDGE_MEM16(NAME) = (uint16_t)strlen(name);
    BRIDGE_MEM16(NAME + 2) = (uint16_t)(strlen(name) + 1);
    BRIDGE_MEM32(NAME + 4) = TEXT;
    strcpy(XBOX_TO_NATIVE(TEXT), name);
    BRIDGE_MEM32(SLOT) = TEXT;      /* as OpenEvent leaves it */
}
static uint32_t create(const char *name, uint32_t flags) {
    attributes(name, flags);
    args[0] = SLOT; args[1] = OA; args[2] = 1; args[3] = 0;
    bridge_NtCreateNamedEvent();
    return BRIDGE_MEM32(SLOT);
}
static uint32_t open_type(const char *name, uint32_t type) {
    attributes(name, 0);
    args[0] = OA; args[1] = type; args[2] = 0; args[3] = SLOT;
    bridge_ObOpenObjectByName();
    return BRIDGE_MEM32(SLOT);
}
static uint32_t open_event(const char *name) { return open_type(name, 0x740050u); }
static void close_token(uint32_t token) { CloseHandle(bridge_take_handle(token)); }
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    char name[300];
    /* A missing name fails and leaves no address behind. */
    CHECK(open_event("Ready") == 0 && g_eax == 0xC0000034u);
    uint32_t a = create("Ready", 0x80);
    CHECK(a && g_eax == 0);
    uint32_t b = open_event("rEADY");
    CHECK(b && b != a && g_eax == 0 && bridge_resolve_handle(b) == bridge_resolve_handle(a));
    CHECK(open_event("Read") == 0 && open_event("Ready2") == 0);
    CHECK(open_type("Ready", 0x740054u) == 0 && g_eax == 0xC0000034u);
    uint32_t c = create("Ready", 0x80);
    CHECK(c && c != a && g_eax == 0x40000000u && made == 1);
    create("Ready", 0);
    CHECK(g_eax == 0xC0000035u && made == 1);
    /* The name lives as long as any handle, whichever closes first. */
    close_token(a); close_token(c);
    CHECK(bridge_resolve_handle(a) == NULL && objects[0] == 2);
    CHECK((a = open_event("Ready")) != 0);
    close_token(a); close_token(b);
    CHECK(objects[0] == 0 && open_event("Ready") == 0);
    CHECK(create("Ready", 0x80) && made == 2);
    /* Unnamed events keep their own path. */
    args[0] = SLOT; args[1] = 0; bridge_NtCreateNamedEvent();
    CHECK(unnamed == 1);
    bridge_write_handle(SLOT, &objects[1]);
    CHECK(bridge_read_handle(SLOT) == &objects[1]);
    /* A full directory and a name that does not fit fail loudly. */
    memset(name, 'x', 299); name[299] = 0;
    create(name, 0x80);
    CHECK(g_eax == 0xC000009Au);
    for (int i = 0; i < 63; i++) { sprintf(name, "e%d", i); CHECK(create(name, 0x80) && !g_eax); }
    create("one more", 0x80);
    CHECK(g_eax == 0xC000009Au);
    return 0;
}
''', encoding='utf-8')
    binary = tmp_path / ('named.exe' if os.name == 'nt' else 'named')
    subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror', unit, '-o', binary], check=True)
    subprocess.run([binary], check=True)

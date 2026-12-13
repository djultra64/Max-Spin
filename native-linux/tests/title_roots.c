/* Disc view and save-root routing regression. Own work: djultra64. */
#include "kernel.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>

void xbox_log(int level, const char *subsystem, const char *fmt, ...) {
    (void)level; (void)subsystem; (void)fmt;
}
void xbox_AnchorNoteOpen(const char *path) { (void)path; }
const char *xbox_LookupSymbolicLink(const char *name) { (void)name; return NULL; }
void xbox_KernelTrail(int calls) { (void)calls; }

static int check(const char *source, const char *expected) {
    xbox_host_char actual[MAX_PATH];
    if (!xbox_translate_path(source, actual, MAX_PATH)) return 0;
#ifdef _WIN32
    WCHAR wide[MAX_PATH];
    if (!MultiByteToWideChar(CP_UTF8, 0, expected, -1, wide, MAX_PATH)) return 0;
    for (WCHAR *p = wide; *p; ++p) if (*p == L'/') *p = L'\\';
    WCHAR full[MAX_PATH], wanted[MAX_PATH];
    DWORD got = GetFullPathNameW(actual, MAX_PATH, full, NULL);
    DWORD need = GetFullPathNameW(wide, MAX_PATH, wanted, NULL);
    int same = got && need && got < MAX_PATH && need < MAX_PATH && !wcscmp(full, wanted);
#else
    int same = strcmp(actual, expected) == 0;
#endif
    if (!same) fprintf(stderr, "Expected %s -> %s\n", source, expected);
    return same;
}

int main(void) {
    const char *source[] = { "TDATA", "tDaTa\\", "TDATA\\4d530035",
                             "udata", "UDATA\\", "UDATA\\4d530035",
                             "TDATA.old", "UDATA2" };
    const char *target[] = { "saves/TitleData", "saves/TitleData", "saves/TitleData/4d530035",
                             "saves/UserData", "saves/UserData", "saves/UserData/4d530035",
                             "disc/TDATA.old", "disc/UDATA2" };
    xbox_path_init("disc", "saves");
    int ok = 1;
    for (unsigned i = 0; i < sizeof(source)/sizeof(*source); i++) {
        char name[128];
        snprintf(name, sizeof(name), "\\Device\\Harddisk0\\partition1\\%s", source[i]);
        ok &= check(name, target[i]);
    }
#ifdef _WIN32
    /* A drive root can be short while the resolved asset path exceeds the
     * legacy Win32 limit. No write beyond a small caller-provided buffer. */
    char guest[380];
    int len = snprintf(guest, sizeof guest, "\\Device\\CdRom0\\%0140d\\%0140d.dds", 1, 2);
    WCHAR host[1024], small[12];
    if (len <= MAX_PATH || (size_t)len >= sizeof guest ||
        !xbox_translate_path(guest,host,1024) || wcslen(host)<=MAX_PATH ||
        wcscmp(host+wcslen(host)-4,L".dds") != 0) return 1;
    small[0]=L'X';small[11]=L'Y';
    if (xbox_translate_path(guest,small,11) || small[0]!=0 || small[11]!=L'Y') return 1;
#endif
    return ok ? 0 : 1;
}

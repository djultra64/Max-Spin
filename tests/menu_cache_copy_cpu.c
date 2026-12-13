/* CopyFileEx onto an existing music cache file. Own work: djultra64. */
#include "kernel/kernel.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include "material_save_transaction_windows.h"
#else
#include <sys/stat.h>
#endif

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

/* FILE_SEQUENTIAL_ONLY; the SDK header does not name it. */
#define SEQUENTIAL_ONLY 0x00000004u

static const char guest_path[] = "\\Device\\Harddisk0\\Partition5\\synthetic.xwb";
static const char fixture_path[] = "synthetic.xwb";
static const char old_cache[] = "previous cache";

void xbox_log(int level, const char *category, const char *format, ...)
{
    (void)level;
    (void)category;
    (void)format;
}

/* Keep the cache-path fixture while linking the POSIX save resolver. */
#ifndef _WIN32
#define xbox_translate_path __wrap_xbox_translate_path
#endif
BOOL xbox_translate_path(const char *guest, xbox_host_char *host, DWORD capacity)
{
    if (strcmp(guest, guest_path) != 0 || capacity < sizeof(fixture_path))
        return FALSE;
    for (size_t i = 0; i < sizeof(fixture_path); ++i)
        host[i] = fixture_path[i];
    return TRUE;
}

#ifdef _WIN32
/* The production transaction applies to save files. This fixture writes only
 * a cache file in the isolated test directory. */
int xbox_save_path_transaction_windows(WCHAR *path, size_t capacity)
{
    (void)path;
    (void)capacity;
    return 1;
}

int xbox_save_mutation_transaction_windows(HANDLE file, const WCHAR *path)
{
    (void)file;
    (void)path;
    return 1;
}

int xbox_save_opened_transaction_windows(HANDLE file, const WCHAR *path)
{
    (void)file;
    (void)path;
    return 1;
}

void xbox_save_closed_transaction_windows(HANDLE file) { (void)file; }
void xbox_save_failed_transaction_windows(void) {}
#endif

static int write_cache(void)
{
    FILE *file = fopen(fixture_path, "wb");
    if (!file)
        return 0;
    size_t written = fwrite(old_cache, 1, sizeof(old_cache), file);
    return fclose(file) == 0 && written == sizeof(old_cache);
}

static int cache_unchanged(void)
{
    char bytes[sizeof(old_cache) + 1];
    FILE *file = fopen(fixture_path, "rb");
    if (!file)
        return 0;
    size_t read = fread(bytes, 1, sizeof(bytes), file);
    fclose(file);
    return read == sizeof(old_cache) && memcmp(bytes, old_cache, read) == 0;
}

static int set_read_only(int enabled)
{
#ifdef _WIN32
    return SetFileAttributesA(fixture_path,
        enabled ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL) != 0;
#else
    return chmod(fixture_path, enabled ? 0444 : 0644) == 0;
#endif
}

static NTSTATUS open_guest(HANDLE *file, XBOX_IO_STATUS_BLOCK *io,
    ULONG access, ULONG share, ULONG disposition, ULONG options)
{
    XBOX_ANSI_STRING name = {sizeof(guest_path) - 1, sizeof(guest_path), (char *)guest_path};
    XBOX_OBJECT_ATTRIBUTES oa = {NULL, &name, 0};
    return xbox_NtCreateFile(file, access, &oa, io, NULL,
        XBOX_FILE_ATTRIBUTE_NORMAL, share, disposition, options);
}

/* XAPI CopyFileEx opens its destination like this: write access, no sharing,
 * FILE_CREATE when the caller passes failIfExists, else FILE_OVERWRITE_IF. */
static NTSTATUS open_destination(HANDLE *file, XBOX_IO_STATUS_BLOCK *io, ULONG disposition)
{
    return open_guest(file, io, XBOX_GENERIC_WRITE | XBOX_SYNCHRONIZE, 0, disposition,
        SEQUENTIAL_ONLY | XBOX_FILE_SYNCHRONOUS_IO_NONALERT | XBOX_FILE_NON_DIRECTORY_FILE);
}

/* Menu passes failIfExists for its music cache and accepts only
 * ERROR_ALREADY_EXISTS; other errors count towards the Disk screen. */
static int expect_collision(const char *label)
{
    XBOX_IO_STATUS_BLOCK io = {0};
    HANDLE file = NULL;
    NTSTATUS status = open_destination(&file, &io, XBOX_FILE_CREATE);
    unsigned long error = 183;
#ifdef _WIN32
    /* The same host conversion the kernel bridge uses for GetLastError(). */
    typedef ULONG (WINAPI *convert_status)(LONG);
    convert_status convert = (convert_status)(void *)GetProcAddress(
        GetModuleHandleA("ntdll.dll"), "RtlNtStatusToDosError");
    CHECK(convert != NULL);
    error = convert((LONG)status);
#endif
    if (status != STATUS_OBJECT_NAME_COLLISION || error != 183) {
        fprintf(stderr, "%s: status 0x%08x, guest error %lu (want 0xc0000035, 183)\n",
            label, (unsigned)status, error);
        return 1;
    }
    return 0;
}

int main(void)
{
    XBOX_IO_STATUS_BLOCK io = {0};
    HANDLE file = NULL, holder = NULL;
    int failed = 0;

    CHECK(write_cache());
    failed |= expect_collision("existing cache");
    CHECK(cache_unchanged());

    /* A cache Menu cannot delete before copying. */
    CHECK(set_read_only(1));
    failed |= expect_collision("read-only cache");
    CHECK(set_read_only(0));
    CHECK(cache_unchanged());

    /* A cache another opener holds without sharing. */
    CHECK(open_guest(&holder, &io, XBOX_GENERIC_READ | XBOX_SYNCHRONIZE, 0, XBOX_FILE_OPEN,
        XBOX_FILE_SYNCHRONOUS_IO_NONALERT | XBOX_FILE_NON_DIRECTORY_FILE) == STATUS_SUCCESS);
    failed |= expect_collision("locked cache");
    CHECK(xbox_NtClose(holder) == STATUS_SUCCESS);
    CHECK(cache_unchanged());

    /* Without failIfExists the same destination is replaced. */
    CHECK(open_destination(&file, &io, XBOX_FILE_OVERWRITE_IF) == STATUS_SUCCESS);
    CHECK(xbox_NtClose(file) == STATUS_SUCCESS);

    /* A first copy still creates the cache. */
    CHECK(remove(fixture_path) == 0);
    CHECK(open_destination(&file, &io, XBOX_FILE_CREATE) == STATUS_SUCCESS);
    CHECK(io.Status == STATUS_SUCCESS && io.Information == 2);
    CHECK(xbox_NtClose(file) == STATUS_SUCCESS);
    return failed;
}

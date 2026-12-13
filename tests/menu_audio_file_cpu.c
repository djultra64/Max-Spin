/* Native file I/O for a synthetic streaming bank. Own work: djultra64. */
#include "kernel/kernel.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include "material_save_transaction_windows.h"
#endif

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); \
        return 1; \
    } \
} while (0)

static const char guest_path[] = "\\Device\\Harddisk0\\Partition5\\synthetic.xwb";
static const char fixture_path[] = "synthetic.xwb";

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
/* The production transaction applies to save files. This fixture opens only
 * a read-only cache file in the isolated test directory. */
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

static unsigned char sample_byte(size_t offset)
{
    return (unsigned char)(offset ^ (offset >> 8));
}

static int check_read(HANDLE file, long start, ULONG size)
{
    unsigned char buffer[2048];
    LARGE_INTEGER offset = {.QuadPart = start};
    XBOX_IO_STATUS_BLOCK io = {0};
    NTSTATUS status = xbox_NtReadFile(file, NULL, NULL, NULL, &io, buffer, size, &offset);
    if (status != STATUS_SUCCESS)
        fprintf(stderr, "read at %ld (%lu bytes) returned 0x%08x\n",
            start, (unsigned long)size, (unsigned)status);
    CHECK(status == STATUS_SUCCESS);
    CHECK(io.Status == STATUS_SUCCESS && io.Information == size);
    for (ULONG i = 0; i < size; ++i)
        CHECK(buffer[i] == sample_byte((size_t)start + i));
    return 0;
}

int main(void)
{
    FILE *fixture = fopen(fixture_path, "wb");
    CHECK(fixture != NULL);
    for (size_t i = 0; i < 8192; ++i)
        CHECK(fputc(sample_byte(i), fixture) != EOF);
    CHECK(fclose(fixture) == 0);

    XBOX_ANSI_STRING name = {sizeof(guest_path) - 1, sizeof(guest_path), (char *)guest_path};
    XBOX_OBJECT_ATTRIBUTES oa = {NULL, &name, 0};
    XBOX_IO_STATUS_BLOCK io = {0};
    HANDLE file = NULL;
    /* Menu opens the cached bank with generic read, read sharing and
     * options 0x48 before XACT reads the first 2 KiB. */
    ULONG access = XBOX_GENERIC_READ | XBOX_SYNCHRONIZE | XBOX_FILE_READ_ATTRIBUTES;
    ULONG options = XBOX_FILE_NON_DIRECTORY_FILE | XBOX_FILE_NO_INTERMEDIATE_BUFFERING;
    CHECK(xbox_NtCreateFile(&file, access, &oa, &io, NULL,
        XBOX_FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, XBOX_FILE_OPEN, options) == STATUS_SUCCESS);
    int failed = check_read(file, 0, 2048);
    failed |= check_read(file, 512, 2048);
    /* On a 512-byte host, 2 KiB also passes with native direct I/O. Exercise
     * the file contract with an unaligned one-byte read to detect that case. */
    failed |= check_read(file, 1, 1);
    CHECK(xbox_NtClose(file) == STATUS_SUCCESS);
    return failed;
}

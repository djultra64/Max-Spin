/* Synthetic POSIX save namespace contract. Own work: djultra64. */
#include "kernel.h"
#include "material_save_transaction.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* The baseline predates this entry point. Everything else uses the same
 * native file API and transaction implementation in both builds. */
extern int xbox_posix_save_configure(const char *) __attribute__((weak));
#pragma weak mc_save_transaction_configure
#pragma weak mc_save_transaction_begin
#pragma weak mc_save_transaction_end

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

void xbox_log(int level, const char *subsystem, const char *fmt, ...) {
    (void)level; (void)subsystem; (void)fmt;
}
void xbox_AnchorNoteOpen(const char *path) { (void)path; }
const char *xbox_LookupSymbolicLink(const char *name) {
    return !strcmp(name, "\\??\\U:") ? "\\Device\\Harddisk0\\Partition1\\UDATA\\4D530035\\" : NULL;
}

static XBOX_OBJECT_ATTRIBUTES attributes(HANDLE root, const char *path, XBOX_ANSI_STRING *name) {
    *name = (XBOX_ANSI_STRING){strlen(path), strlen(path) + 1, (char *)path};
    return (XBOX_OBJECT_ATTRIBUTES){.RootDirectory = root, .ObjectName = name};
}

static HANDLE open_file_mode(HANDLE root, const char *path, int write, int directory,
                             ULONG disposition) {
    HANDLE handle = NULL;
    XBOX_ANSI_STRING name;
    XBOX_OBJECT_ATTRIBUTES oa = attributes(root, path, &name);
    XBOX_IO_STATUS_BLOCK ios;
    if (xbox_NtCreateFile(&handle, write ? XBOX_GENERIC_WRITE : XBOX_GENERIC_READ,
                          &oa, &ios, NULL, 0, 0, disposition,
                          directory ? XBOX_FILE_DIRECTORY_FILE : 0) != STATUS_SUCCESS)
        return NULL;
    return handle;
}

static HANDLE open_file(HANDLE root, const char *path, int write, int directory) {
    return open_file_mode(root, path, write, directory, XBOX_FILE_OPEN);
}

static void expect_file(HANDLE root, const char *path, const char *expected) {
    XBOX_ANSI_STRING name;
    XBOX_OBJECT_ATTRIBUTES oa = attributes(root, path, &name);
    XBOX_FILE_NETWORK_OPEN_INFORMATION file_info;
    CHECK(xbox_NtQueryFullAttributesFile(&oa, &file_info) == STATUS_SUCCESS);
    HANDLE handle = open_file(root, path, 0, 0);
    XBOX_IO_STATUS_BLOCK ios;
    char bytes[64];
    CHECK(handle);
    CHECK(xbox_NtReadFile(handle, NULL, NULL, NULL, &ios, bytes, sizeof bytes, NULL) == STATUS_SUCCESS);
    if (ios.Information != strlen(expected) || memcmp(bytes, expected, strlen(expected)))
        fprintf(stderr, "expected %s, got %.*s for %s\n", expected, (int)ios.Information, bytes, path);
    CHECK(ios.Information == strlen(expected) && !memcmp(bytes, expected, strlen(expected)));
    CHECK(file_info.EndOfFile.QuadPart == (LONGLONG)strlen(expected));
    CHECK(xbox_NtClose(handle) == STATUS_SUCCESS);
}

static void expect_directory(HANDLE handle, const char *pattern, const char *expected) {
    XBOX_IO_STATUS_BLOCK ios;
    union {
        XBOX_FILE_DIRECTORY_INFORMATION entry;
        unsigned char buffer[512];
    } result;
    XBOX_ANSI_STRING name;
    attributes(NULL, pattern, &name);
    CHECK(xbox_NtQueryDirectoryFile(handle, NULL, NULL, NULL, &ios, &result, sizeof result,
                                    XboxFileDirectoryInformation, &name, TRUE) == STATUS_SUCCESS);
    CHECK(result.entry.FileNameLength == strlen(expected) &&
          !memcmp(result.entry.FileName, expected, strlen(expected)));
}

static void write_file(HANDLE handle, const char *bytes) {
    XBOX_IO_STATUS_BLOCK ios;
    CHECK(handle);
    CHECK(xbox_NtWriteFile(handle, NULL, NULL, NULL, &ios, (void *)bytes, strlen(bytes), NULL) == STATUS_SUCCESS);
    CHECK(ios.Information == strlen(bytes));
    CHECK(xbox_NtClose(handle) == STATUS_SUCCESS);
}

int main(int argc, char **argv) {
    CHECK(argc == 4 || argc == 5);
    const char *mode = argv[1], *saves = argv[2], *disc = argv[3];
    int configured = !xbox_posix_save_configure || xbox_posix_save_configure(saves);
    if (!strcmp(mode, "invalid")) {
        CHECK(!configured);
        return 0;
    }
    CHECK(configured);
    xbox_path_init(disc, saves);
    static const char path[] = "U:\\slot\\career.dat";
    if (!strcmp(mode, "symlink")) {
        CHECK(!open_file(NULL, "U:\\outside.dat", 1, 0));
        CHECK(!open_file(NULL, "U:\\outside-dir\\career.dat", 0, 0));
        CHECK(!open_file(NULL, "U:\\..\\4d530035\\slot\\career.dat", 1, 0));
        CHECK(!open_file(NULL, "U:\\outside-hard.dat", 1, 0));
        CHECK(mc_save_transaction_configure(saves));
        CHECK(!mc_save_transaction_begin());
        return 0;
    }
    int legacy = !strcmp(mode, "legacy") || !strcmp(mode, "marker-arrival");
    int repeat = !strcmp(mode, "repeat");
    const char *initial = legacy ? "legacy-data" :
                          repeat || !strcmp(mode, "committed") ? "linux-write" : "windows-new";
    expect_file(NULL, path, initial);
    expect_file(NULL, "T:\\4D530035\\title.dat", "title-state");
    if (!strcmp(mode, "committed")) {
        expect_file(NULL, "U:\\slot\\staged.dat", "staged-auxiliary");
        return 0;
    }
    if (!strcmp(mode, "stale-handle")) {
        CHECK(argc == 5);
        HANDLE opened = open_file(NULL, path, 1, 0);
        CHECK(opened);
        char marker[260];
        CHECK(snprintf(marker, sizeof marker, "%s/UserData/.4d530035.current", saves) < (int)sizeof marker);
        CHECK(rename(argv[4], marker) == 0);
        XBOX_IO_STATUS_BLOCK ios;
        CHECK(xbox_NtWriteFile(opened, NULL, NULL, NULL, &ios, "x", 1, NULL) == STATUS_ACCESS_DENIED);
        CHECK(xbox_NtClose(opened) == STATUS_SUCCESS);
        CHECK(!open_file(NULL, path, 0, 0));
        return 0;
    }

    HANDLE userdata = open_file(NULL, "\\Device\\Harddisk0\\Partition1\\UDATA", 0, 1);
    CHECK(userdata);
    expect_directory(userdata, "4D530035", "4d530035");
    expect_file(userdata, legacy ? "4d530035\\Slot\\CAREER.DAT" : "4D530035\\slot\\career.dat", initial);
    CHECK(xbox_NtClose(userdata) == STATUS_SUCCESS);
    HANDLE title = open_file(NULL, "U:\\", 0, 1);
    CHECK(title);
    expect_directory(title, "sLoT", "Slot");
    expect_file(title, legacy ? "Slot\\CAREER.DAT" : "slot\\career.dat", initial);
    if (!strcmp(mode, "direct")) {
        write_file(open_file(title, "slot\\career.dat", 1, 0), "linux-write");
        expect_file(NULL, path, "linux-write");
        write_file(open_file(NULL, "T:\\4d530035\\title.dat", 1, 0), "linux-title");
        expect_file(NULL, "T:\\4D530035\\title.dat", "linux-title");
        XBOX_ANSI_STRING name;
        XBOX_OBJECT_ATTRIBUTES oa = attributes(title, "slot\\remove.dat", &name);
        CHECK(xbox_NtDeleteFile(&oa) == STATUS_SUCCESS);
        CHECK(!open_file(title, "slot\\remove.dat", 0, 0));
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        return 0;
    }

    CHECK(mc_save_transaction_configure && mc_save_transaction_begin && mc_save_transaction_end);
    if (!strcmp(mode, "backup-link") || !strcmp(mode, "backup-permissions")) {
        CHECK(mc_save_transaction_configure(saves));
        CHECK(!mc_save_transaction_begin());
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        return 0;
    }
    CHECK(mc_save_transaction_configure(saves) && mc_save_transaction_begin());
    write_file(open_file(title, legacy ? "Slot\\CAREER.DAT" : "slot\\career.dat", 1, 0), "linux-write");
    expect_file(NULL, path, "linux-write");
    if (!legacy && !repeat) {
        HANDLE staged_slot = open_file(title, "slot", 0, 1);
        CHECK(staged_slot);
        write_file(open_file_mode(staged_slot, "Staged.DAT", 1, 0, XBOX_FILE_CREATE),
                   "staged-auxiliary");
        expect_file(staged_slot, "staged.dat", "staged-auxiliary");
        expect_directory(staged_slot, "staged.*", "Staged.DAT");
        CHECK(xbox_NtClose(staged_slot) == STATUS_SUCCESS);
        expect_file(NULL, "U:\\slot\\STAGED.DAT", "staged-auxiliary");
    }
    if (!strncmp(mode, "marker-", 7)) {
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        CHECK(argc == 5);
        char marker[260];
        CHECK(snprintf(marker, sizeof marker, "%s/UserData/.4d530035.current", saves) < (int)sizeof marker);
        if (!strcmp(mode, "marker-removal"))
            CHECK(remove(marker) == 0);
        else
            CHECK(rename(argv[4], marker) == 0);
        CHECK(!mc_save_transaction_end(1));
        return 0;
    }
    if (!strcmp(mode, "backup-change")) {
        CHECK(argc == 5 && mkdir(argv[4], 0700) == 0 && chmod(argv[4], 0775) == 0);
        CHECK(!mc_save_transaction_end(1));
        expect_file(NULL, path, "windows-new");
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        return 0;
    }
    if (!strcmp(mode, "source-change")) {
        CHECK(argc == 5);
        FILE *source = fopen(argv[4], "wb");
        CHECK(source && fputs("changed elsewhere", source) >= 0 && fclose(source) == 0);
        CHECK(!mc_save_transaction_end(1));
        expect_file(NULL, path, "changed elsewhere");
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        return 0;
    }
    if (!strcmp(mode, "rollback")) {
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
        CHECK(!mc_save_transaction_end(0));
        expect_file(NULL, path, "windows-new");
        CHECK(!open_file(NULL, "U:\\slot\\staged.dat", 0, 0));
        return 0;
    }
    if (legacy) CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
    CHECK(mc_save_transaction_end(1));
    expect_file(NULL, path, "linux-write");
    if (!legacy) {
        expect_file(title, "Slot\\CAREER.DAT", "linux-write");
        CHECK(xbox_NtClose(title) == STATUS_SUCCESS);
    }
    return 0;
}

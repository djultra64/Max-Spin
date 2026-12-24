/*
 * kernel_path.c - Xbox device-path translation
 *
 * Translates Xbox device-style paths to host filesystem paths:
 *   \Device\CdRom0\  -> <game_dir>/
 *   D:\               -> <game_dir>/
 *   T:\               -> <save_dir>/TitleData/
 *   U:\               -> <save_dir>/UserData/
 *   Z:\               -> <save_dir>/Cache/
 *
 * The Win32 build emits UTF-16 paths (for CreateFileW); the Linux build
 * emits UTF-8 paths with '/' separators (for open()).
 */

#include "kernel.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdatomic.h>

/* Startup option. Several guest threads translate paths concurrently. */
static int path_quiet(void)
{
    static atomic_int quiet = -1;
    int value = atomic_load_explicit(&quiet, memory_order_relaxed);
    if (value < 0) {
        const char *setting = getenv("RECOMP_RUNTIME_QUIET");
        value = setting && !strcmp(setting, "1");
        atomic_store_explicit(&quiet, value, memory_order_relaxed);
    }
    return value;
}

/* A project may set this to watch every guest path the kernel translates (for
 * example to print who opened a file). NULL by default. */
void (*g_xbox_path_hook)(const char *xbox_path) = NULL;

/*
 * Helper: check if an ANSI string starts with a prefix (case-insensitive).
 * Returns the number of chars consumed from the prefix, or 0 if no match.
 * Platform-independent.
 */
static int match_prefix(const char* path, const char* prefix)
{
    int i = 0;
    while (prefix[i]) {
        if (tolower((unsigned char)path[i]) != tolower((unsigned char)prefix[i]))
            return 0;
        i++;
    }
    return i;
}

/* A device-path translation rule, shared by both backends. */
typedef struct {
    const char* prefix;     /* Xbox path prefix (backslash form)         */
    int         to_save;    /* 1 = under save_dir, 0 = under game_dir    */
    const char* sub_win;    /* sub-directory, Win32 backslash form       */
    const char* sub_posix;  /* sub-directory, POSIX slash form           */
} path_rule;

static const path_rule s_rules[] = {
    { "\\Device\\CdRom0\\",                   0, NULL,         NULL          },
    /* Partition 1 is the hard disk, and a title's own saved data lives on it
     * under TDATA -- the same place T: points at, and somewhere that has to be
     * writable. Routing it with the rest of partition 1 sent it to the game
     * directory, which is the disc: read-only, and carrying only the empty
     * TDATA\<titleid> stub every disc ships. Def Jam: Fight for NY opens
     * TDATA\45410049\$u\contentmeta.xbx there, gets
     * STATUS_OBJECT_PATH_NOT_FOUND, and could not have created it either.
     *
     * UDATA is where saved games live, so it is writable storage too: the
     * same place U: points at. It used to stay with the game directory, which
     * is the user's dump -- harmless while titles only read TitleMeta.xbx and
     * TitleImage.xbx there, and the first save a title made would have been
     * written into the dump. The dashboard copies a title's UDATA files from
     * the disc to the disk on first run; xbox_PathInit does the same. */
    /* Boot and Menu create the roots before opening a title ID. Both
     * spellings must stay in Saves, never in the immutable disc view. */
    { "\\Device\\Harddisk0\\Partition1\\TDATA",     1, "\\TitleData", "/TitleData" },
    { "\\Device\\Harddisk0\\Partition1\\UDATA",     1, "\\UserData",  "/UserData"  },
    { "\\Device\\Harddisk0\\Partition1\\",    0, NULL,         NULL          },
    /* The rest of the disk. Partition 0 is the whole raw device, 2 holds
     * system data, and 3-5 are the per-title caches behind X:, Y: and Z:.
     * Without these the path layer reported "Unrecognized Xbox path" and
     * NtOpenFile returned STATUS_OBJECT_PATH_NOT_FOUND; DSTEAL_JP probes
     * partition0 at startup and treats the failure as fatal.
     *
     * No trailing separator: the probe opens the device itself, with nothing
     * after it. Listed after Partition1 so that keeps its own mapping. */
    /* Partition2 is C:, the system partition. On a console that is where the
     * dashboard and its own assets live, and the dashboard opens them by
     * device path as well as through Y:, so a path *under* partition2 is an
     * ordinary asset read and belongs in the game dir -- the same place Y:
     * already goes. Only the bare device keeps the system-data image, which
     * is why this rule carries the trailing separator and is listed first. */
    { "\\Device\\Harddisk0\\Partition2\\",    0, NULL,         NULL          },
    { "C:\\",                                 0, NULL,         NULL          },
    { "\\??\\C:\\",                           0, NULL,         NULL          },
    { "\\Device\\Harddisk0\\Partition2",     1, "\\SystemData", "/SystemData" },
    { "\\Device\\Harddisk0\\Partition3",     1, "\\Cache",   "/Cache"      },
    { "\\Device\\Harddisk0\\Partition4",     1, "\\Cache",   "/Cache"      },
    { "\\Device\\Harddisk0\\Partition5",     1, "\\Cache",   "/Cache"      },
    { "D:\\",                                 0, NULL,         NULL          },
    { "d:\\",                                 0, NULL,         NULL          },
    /* Y: is the Xbox dashboard partition; the dashboard opens its assets
     * (e.g. "Y:\default.xip") from there. Map it to the game dir. */
    { "Y:\\",                                 0, NULL,         NULL          },
    { "y:\\",                                 0, NULL,         NULL          },
    { "T:\\",                                 1, "\\TitleData","/TitleData"  },
    { "U:\\",                                 1, "\\UserData", "/UserData"   },
    { "Z:\\",                                 1, "\\Cache",    "/Cache"      },
    { "\\??\\D:\\",                           0, NULL,         NULL          },
    { "\\??\\Y:\\",                           0, NULL,         NULL          },
    { "\\??\\y:\\",                           0, NULL,         NULL          },
    { "\\??\\T:\\",                           1, "\\TitleData","/TitleData"  },
};
#define PATH_RULE_COUNT ((int)(sizeof(s_rules) / sizeof(s_rules[0])))

/* Match a whole device or folder component. A root without a final slash
 * may end here or be followed by a separator, never by part of another
 * name such as TDATA.old or UDATA2. Own work: djultra64. */
static int match_rule(const char *path, const path_rule *rule)
{
    int n = match_prefix(path, rule->prefix);
    if (!n || rule->prefix[n - 1] == '\\' || !path[n]) return n;
    return path[n] == '\\' || path[n] == '/' ? n + 1 : 0;
}

/*
 * Rewrite a path through a drive letter the title mapped for itself.
 *
 * Titles do their own mounting. Wreckless calls IoCreateSymbolicLink at guest
 * 0x000E9B1D to link "\??\Z:" to "\Device\Harddisk0\Partition1\", then loads
 * every asset through z:\. kernel_io.c has recorded that link since it was
 * written, but nothing ever read the table back, so the static rule below --
 * Z: is the cache partition, which is true of the console in general and wrong
 * for this title -- sent every asset open to the save directory and it failed
 * with ERROR_FILE_NOT_FOUND.
 *
 * Accepts "Z:\rest" and "\??\Z:\rest"; the table is keyed on the "\??\Z:" form
 * the kernel actually registers.
 *
 * Deliberately conservative: the rewritten path is returned only when it
 * matches a static rule. A link whose target this layer has no rule for would
 * otherwise turn a path that translated adequately into one that does not
 * translate at all.
 *
 * Returns 1 and fills `out` on success, 0 to leave the path alone.
 */
static int resolve_symlink(const char* xbox_path, char* out, size_t out_size)
{
    char        link[8];
    const char* rest;
    const char* target;
    size_t      tlen, rlen;
    int         i;

    if (!xbox_path || !out || out_size == 0)
        return 0;

    if (match_prefix(xbox_path, "\\??\\") && xbox_path[4] && xbox_path[5] == ':')
        xbox_path += 4;
    if (!xbox_path[0] || xbox_path[1] != ':')
        return 0;
    rest = xbox_path + 2;

    link[0] = '\\';
    link[1] = '?';
    link[2] = '?';
    link[3] = '\\';
    link[4] = (char)toupper((unsigned char)xbox_path[0]);
    link[5] = ':';
    link[6] = '\0';

    target = xbox_LookupSymbolicLink(link);
    if (!target || !target[0])
        return 0;

    while (*rest == '\\' || *rest == '/')
        rest++;

    tlen = strlen(target);
    rlen = strlen(rest);
    if (tlen + rlen + 2 > out_size)
        return 0;

    memcpy(out, target, tlen);
    if (tlen && target[tlen - 1] != '\\' && target[tlen - 1] != '/')
        out[tlen++] = '\\';
    memcpy(out + tlen, rest, rlen);
    out[tlen + rlen] = '\0';

    for (i = 0; i < PATH_RULE_COUNT; i++) {
        if (match_rule(out, &s_rules[i]))
            return 1;           /* the target is somewhere we can place */
    }
    return 0;
}

/* ======================================================================== */
/* Shared by both backends, for the same reason as xbox_LastFileError: the
 * bridge calls it unconditionally, and a _WIN32-only definition breaks every
 * POSIX link. The Win32 backend fills this during translation; the POSIX one
 * does not yet, so it reads empty there. */
static XBOX_THREAD_LOCAL wchar_t s_last_host_path_shared[MAX_PATH];

const wchar_t *xbox_LastHostPath(void)
{
    return s_last_host_path_shared;
}

#if defined(_WIN32)
/* ======================================================================== */

#include <shlobj.h>
#include <winioctl.h>

static WCHAR s_game_dir[MAX_PATH];
static WCHAR s_save_dir[MAX_PATH];
static BOOL  s_initialized = FALSE;

/*
 * The raw disk device, \Device\Harddisk0\Partition0.
 *
 * A title opens it to read the Xbox partition table at sector 4 (offset 0x800)
 * and find the cache partitions behind X:, Y: and Z: -- XAPI's utility-drive
 * mount does exactly that, and DSTEAL_JP calls HalReturnToFirmware when the
 * read fails. A directory cannot answer a 512-byte read at a file offset, so
 * the device is backed by an image file instead.
 *
 * The table is the standard retail geometry. This is emulating a device that
 * has to be there, not fabricating anything the title owns.
 */
#define XBOX_DISK_IMAGE_NAME   L"Partition0.img"
#define XBOX_PART_TABLE_OFFSET 0x800
#define XBOX_PART_IN_USE       0x80000000u

static void xbox_write_partition_table(const WCHAR *path)
{
    /* name[16], flags, lba_start, lba_size, reserved -- 32 bytes each */
    static const struct { const char *name; ULONG start, size; } parts[] = {
        { "XBOX_PART_X",  0x00000400, 0x00177000 },  /* X: cache      */
        { "XBOX_PART_Y",  0x00177400, 0x00177000 },  /* Y: cache      */
        { "XBOX_PART_Z",  0x002EE400, 0x00177000 },  /* Z: cache      */
        { "XBOX_PART_C",  0x00465400, 0x000FA000 },  /* C: system     */
        { "XBOX_PART_E",  0x0055F400, 0x00465400 },  /* E: game/save  */
    };
    unsigned char sector[512];
    HANDLE h;
    DWORD written;
    LARGE_INTEGER off;
    size_t i;

    h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;

    memset(sector, 0, sizeof(sector));
    memcpy(sector, "****PARTINFO****", 16);
    for (i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        unsigned char *e = sector + 48 + i * 32;   /* 16 magic + 32 reserved */
        size_t n = strlen(parts[i].name);
        memset(e, ' ', 16);
        memcpy(e, parts[i].name, n < 16 ? n : 16);
        *(ULONG *)(e + 16) = XBOX_PART_IN_USE;
        *(ULONG *)(e + 20) = parts[i].start;
        *(ULONG *)(e + 24) = parts[i].size;
        *(ULONG *)(e + 28) = 0;
    }

    off.QuadPart = XBOX_PART_TABLE_OFFSET;
    if (SetFilePointerEx(h, off, NULL, FILE_BEGIN))
        WriteFile(h, sector, sizeof(sector), &written, NULL);
    CloseHandle(h);
}

/*
 * Map a partition device onto an image file.
 *
 * Matches "\Device\Harddisk0\PartitionN" with nothing below it, which is how a
 * device is opened. Anything with a path under it -- Partition1\TDATA and the
 * like -- is an ordinary filesystem access and falls through to the rules
 * table, which puts it in a directory.
 *
 * Partition0 is the whole disk and carries the partition table written above.
 * The rest start empty, which is what an unformatted partition looks like, so
 * a title that wants a filesystem there formats one.
 */
static BOOL xbox_partition_device_path(const char *xbox_path, WCHAR *out, DWORD n)
{
    static const char *prefix = "\\Device\\Harddisk0\\Partition";
    int len = match_prefix(xbox_path, prefix);
    int digit;
    const char *rest;

    if (!len)
        return FALSE;
    digit = xbox_path[len];
    if (digit < '0' || digit > '9')
        return FALSE;

    rest = xbox_path + len + 1;
    /* Nothing below it, allowing for a single trailing separator. */
    if (*rest == '\\' || *rest == '/')
        rest++;
    if (*rest != '\0')
        return FALSE;

    swprintf_s(out, n, L"%s\\Partition%c.img", s_save_dir, (WCHAR)digit);
    return TRUE;
}

void xbox_path_init(const char* game_dir, const char* save_dir)
{
    WCHAR save_base[MAX_PATH];

    /* The fallbacks used to name Burnout 3 specifically, so any other title
     * that passed NULL silently pointed its game dir and its saves at another
     * game's folders. Generic now -- a caller that wants a title-specific
     * location should pass one. */
    if (game_dir) {
        MultiByteToWideChar(CP_UTF8, 0, game_dir, -1, s_game_dir, MAX_PATH);
    } else {
        /* Neutral default: the CWD's "game" subdirectory, which is the
         * layout the game projects use (see templates/new-game). */
        GetCurrentDirectoryW(MAX_PATH, s_game_dir);
    }

    if (save_dir) {
        MultiByteToWideChar(CP_UTF8, 0, save_dir, -1, s_save_dir, MAX_PATH);
    } else {
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, save_base))) {
            swprintf_s(s_save_dir, MAX_PATH, L"%s\\xboxrecomp", save_base);
        } else {
            GetCurrentDirectoryW(MAX_PATH, s_save_dir);
            wcscat_s(s_save_dir, MAX_PATH, L"\\SaveData");
        }
    }

    size_t len = wcslen(s_game_dir);
    if (len > 0 && s_game_dir[len - 1] == L'\\')
        s_game_dir[len - 1] = L'\0';

    len = wcslen(s_save_dir);
    if (len > 0 && s_save_dir[len - 1] == L'\\')
        s_save_dir[len - 1] = L'\0';

    /* Absolute, because SHCreateDirectoryExW below only accepts a fully
     * qualified path: handed the relative "saves" a host passes, it fails with
     * ERROR_BAD_PATHNAME and creates nothing. The partition images then cannot
     * be created either, and a title that opens \Device\Harddisk0\Partition1\
     * at boot gets STATUS_OBJECT_PATH_NOT_FOUND and quits to the dashboard.
     * It only ever worked where someone had made the directory by hand. */
    {
        WCHAR full[MAX_PATH];
        if (GetFullPathNameW(s_save_dir, MAX_PATH, full, NULL))
            wcscpy_s(s_save_dir, MAX_PATH, full);
    }

    /* Create the save-side directories. T:/U:/Z: map into subdirectories of
     * save_dir, and a title that opens a file there with a create disposition
     * fails if the parent does not exist -- which reads as "cannot create save
     * file" and sends the title down its init-failure path. Halo asserts
     * exactly that at saved games/game_state_xbox.c:97 and then unwinds,
     * clearing global_d3d_device on the way out, so a missing directory
     * surfaces as a graphics failure.
     *
     * Cheap and idempotent: SHCreateDirectoryExW builds intermediates and is
     * happy if they already exist. */
    {
        static const WCHAR *subs[] = { L"TitleData", L"UserData", L"Cache",
                                       L"SystemData" };
        WCHAR image[MAX_PATH];
        WCHAR dir[MAX_PATH];
        SHCreateDirectoryExW(NULL, s_save_dir, NULL);
        for (int i = 0; i < (int)(sizeof(subs) / sizeof(subs[0])); i++) {
            swprintf_s(dir, MAX_PATH, L"%s\\%s", s_save_dir, subs[i]);
            SHCreateDirectoryExW(NULL, dir, NULL);
        }
        /* The dashboard's first-run copy: the disc's UDATA\<title id>\* to
         * the save area's UserData, without replacing anything already there.
         * Two levels is all a disc carries (the title's directory and its
         * TitleMeta.xbx / TitleImage.xbx). */
        {
            WCHAR pat[MAX_PATH], sub[MAX_PATH], src[MAX_PATH], dst[MAX_PATH];
            WIN32_FIND_DATAW t, f;
            HANDLE ht, hf;
            swprintf_s(pat, MAX_PATH, L"%s\\UDATA\\*", s_game_dir);
            ht = FindFirstFileW(pat, &t);
            if (ht != INVALID_HANDLE_VALUE) {
                do {
                    if (!(t.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || t.cFileName[0] == L'.')
                        continue;
                    swprintf_s(dir, MAX_PATH, L"%s\\UserData\\%s", s_save_dir, t.cFileName);
                    SHCreateDirectoryExW(NULL, dir, NULL);
                    swprintf_s(sub, MAX_PATH, L"%s\\UDATA\\%s\\*", s_game_dir, t.cFileName);
                    hf = FindFirstFileW(sub, &f);
                    if (hf == INVALID_HANDLE_VALUE)
                        continue;
                    do {
                        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                            continue;
                        swprintf_s(src, MAX_PATH, L"%s\\UDATA\\%s\\%s", s_game_dir, t.cFileName, f.cFileName);
                        swprintf_s(dst, MAX_PATH, L"%s\\%s", dir, f.cFileName);
                        CopyFileW(src, dst, TRUE);      /* never over a file already there */
                    } while (FindNextFileW(hf, &f));
                    FindClose(hf);
                } while (FindNextFileW(ht, &t));
                FindClose(ht);
            }
        }
        swprintf_s(image, MAX_PATH, L"%s\\%s", s_save_dir, XBOX_DISK_IMAGE_NAME);
        xbox_write_partition_table(image);
        /* The other partition devices, sized to the same geometry the table
         * above describes, so a title that asks the device how big it is gets
         * an answer consistent with the table it just read. Marked sparse
         * first: the cache partitions are 750 MB each and none of that is
         * touched until something writes to it. */
        {
            static const ULONGLONG part_sectors[6] = {
                0,             /* 0: whole disk, sized below      */
                0x00465400ull, /* 1: E: game and saves            */
                0x000FA000ull, /* 2: C: system                    */
                0x00177000ull, /* 3: X: cache                     */
                0x00177000ull, /* 4: Y: cache                     */
                0x00177000ull, /* 5: Z: cache                     */
            };
            for (int p = 1; p <= 5; p++) {
                HANDLE h;
                DWORD ret;
                LARGE_INTEGER end;

                swprintf_s(image, MAX_PATH, L"%s\\Partition%d.img",
                           s_save_dir, p);
                h = CreateFileW(image, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                if (h == INVALID_HANDLE_VALUE)
                    continue;
                DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0,
                                &ret, NULL);
                end.QuadPart = (LONGLONG)(part_sectors[p] * 512ull);
                if (SetFilePointerEx(h, end, NULL, FILE_BEGIN))
                    SetEndOfFile(h);
                CloseHandle(h);
            }
        }
    }

    s_initialized = TRUE;
    xbox_log(XBOX_LOG_INFO, XBOX_LOG_PATH, "Path init: game=%S, save=%S", s_game_dir, s_save_dir);
}

/* The host path the last translation produced.
 *
 * A caller that wants to act on the file a title just opened -- playing an FMV
 * the host can decode itself, say -- has the guest path but not the host one,
 * and re-deriving it would duplicate every rule above. */
/* Thread-local: several threads open files at once, and a plain static let one
 * thread's translation overwrite another's between the translate and the read.
 * That showed up as the FMV trigger firing on roughly two runs in three. */

static void xbox_remember_host_path(const wchar_t *p)
{
    if (p) wcsncpy_s(s_last_host_path_shared, MAX_PATH, p, _TRUNCATE);
}




BOOL xbox_translate_path(const char* xbox_path, xbox_host_char* host_path_buf, DWORD buf_size)
{
    const char*  remainder = NULL;
    const WCHAR* base_dir  = NULL;
    const char*  sub_dir   = NULL;
    int          skip;

    if (!xbox_path || !host_path_buf || buf_size == 0)
        return FALSE;

    if (!s_initialized)
        xbox_path_init(NULL, NULL);

    {
        char linked[512];
        if (resolve_symlink(xbox_path, linked, sizeof(linked)))
            return xbox_translate_path(linked, host_path_buf, buf_size);
    }

    if (xbox_partition_device_path(xbox_path, host_path_buf, buf_size)) {
        fprintf(stderr, "  [PATH] %s -> partition image\n", xbox_path);
        fflush(stderr);
        return TRUE;
    }

    for (int i = 0; i < PATH_RULE_COUNT; i++) {
        skip = match_rule(xbox_path, &s_rules[i]);
        if (skip) {
            remainder = xbox_path + skip;
            base_dir  = s_rules[i].to_save ? s_save_dir : s_game_dir;
            sub_dir   = s_rules[i].sub_win;
            goto translate;
        }
    }

    xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "Unrecognized Xbox path: %s", xbox_path);
    return MultiByteToWideChar(CP_ACP, 0, xbox_path, -1, host_path_buf, buf_size) != 0;

translate:
    if (g_xbox_path_hook)
        g_xbox_path_hook(xbox_path);
    fprintf(stderr, "  [PATH] %s\n", xbox_path);
    xbox_AnchorNoteOpen(xbox_path);
    if (!path_quiet()) {
        xbox_KernelTrail(8);
        fflush(stderr);
    }
    {
        WCHAR remainder_wide[1024];
        host_path_buf[0] = L'\0';
        if (!MultiByteToWideChar(CP_ACP, 0, remainder, -1, remainder_wide, 1024))
            return FALSE;

        for (WCHAR* p = remainder_wide; *p; p++) {
            if (*p == L'/') *p = L'\\';
        }

        if (sub_dir) {
            WCHAR sub_wide[MAX_PATH];
            if (!MultiByteToWideChar(CP_ACP, 0, sub_dir, -1, sub_wide, MAX_PATH))
                return FALSE;
            const size_t dir_len = wcslen(base_dir) + wcslen(sub_wide);
            if (dir_len >= MAX_PATH || dir_len + 1 + wcslen(remainder_wide) >= buf_size)
                return FALSE;
            if (swprintf_s(host_path_buf, buf_size, L"%s%s\\%s", base_dir, sub_wide, remainder_wide) < 0)
                return FALSE;

            WCHAR dir_path[MAX_PATH];
            if (swprintf_s(dir_path, MAX_PATH, L"%s%s", base_dir, sub_wide) < 0)
                return FALSE;
            CreateDirectoryW(s_save_dir, NULL);
            CreateDirectoryW(dir_path, NULL);
        } else {
            /* A managed game directory includes its content digest. Never hand
             * a truncated or cleared CRT output to the save transaction. */
            if (wcslen(base_dir) + 1 + wcslen(remainder_wide) >= buf_size ||
                swprintf_s(host_path_buf, buf_size, L"%s\\%s", base_dir, remainder_wide) < 0)
                return FALSE;
        }

        /* An empty remainder means the title opened the device itself, so
         * the join above leaves a trailing separator -- which CreateFileW
         * rejects even with FILE_FLAG_BACKUP_SEMANTICS, turning an existing
         * directory into STATUS_OBJECT_PATH_NOT_FOUND. */
        {
            size_t n = wcslen(host_path_buf);
            while (n > 1 && (host_path_buf[n - 1] == L'\\'
                             || host_path_buf[n - 1] == L'/'))
                host_path_buf[--n] = L'\0';
        }

        XBOX_TRACE(XBOX_LOG_PATH, "%s -> %S", xbox_path, host_path_buf);
        xbox_remember_host_path(host_path_buf);
        return TRUE;
    }
}

/* ======================================================================== */
#else /* !_WIN32  -- POSIX / Linux */
/* ======================================================================== */

#include "kernel_save_posix.h"
#include <limits.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <dirent.h>
#include <strings.h>
#include <fcntl.h>

static char s_game_dir[MAX_PATH];
static char s_save_dir[MAX_PATH];
static BOOL s_initialized = FALSE;

/* Max Spin uses a Windows generation in place when an imported marker is
 * present. The marker and the plain Linux title are left intact. */
#define SAVE_MARKER "." XBOX_POSIX_SAVE_TITLE ".current"
#define SAVE_GENERATION "." XBOX_POSIX_SAVE_TITLE ".g-"
#define SAVE_MAGIC "MAXSPIN1\n"
enum {
    SAVE_NAME_LENGTH = sizeof SAVE_GENERATION - 1 + 32,
    SAVE_MARKER_LENGTH = sizeof SAVE_MAGIC - 1 + SAVE_NAME_LENGTH + 1,
};

static struct {
    int configured;
    char userdata[MAX_PATH];
    size_t root_length;
    char generation[SAVE_NAME_LENGTH + 1];
    struct stat marker;
} save_generation;

static const char *save_child(const char *path, const char *parent)
{
    size_t n = strlen(parent);
    if (strncmp(path, parent, n) || (path[n] && path[n] != '/'))
        return NULL;
    path += n;
    while (*path == '/')
        path++;
    return path;
}

static int owned(const struct stat *st)
{
    return st->st_uid == getuid() && !(st->st_mode & 022);
}

static int same_marker(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
           a->st_size == b->st_size && a->st_mode == b->st_mode &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec && a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
           a->st_ctim.tv_sec == b->st_ctim.tv_sec && a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

static int read_generation(const char *userdata, char name[SAVE_NAME_LENGTH + 1],
                           struct stat *marker)
{
    int parent = open(userdata, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    name[0] = '\0';
    if (parent < 0)
        return errno == ENOENT;
    int fd = openat(parent, SAVE_MARKER, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        int missing = errno == ENOENT;
        close(parent);
        return missing;
    }

    char data[SAVE_MARKER_LENGTH + 1], canonical[PATH_MAX];
    struct stat dir, after, generation;
    int ok = 0;
    if (fstat(parent, &dir) || !owned(&dir) ||
        !realpath(userdata, canonical) || strcmp(userdata, canonical) ||
        stat(canonical, &after) || dir.st_dev != after.st_dev || dir.st_ino != after.st_ino ||
        fstat(fd, marker) || !S_ISREG(marker->st_mode) || !owned(marker) ||
        marker->st_nlink != 1 || marker->st_size != SAVE_MARKER_LENGTH)
        goto done;
    size_t used = 0;
    while (used < sizeof data) {
        ssize_t n = read(fd, data + used, sizeof data - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            goto done;
        if (!n)
            break;
        used += (size_t)n;
    }
    if (used != SAVE_MARKER_LENGTH || data[used - 1] != '\n' ||
        memcmp(data, SAVE_MAGIC SAVE_GENERATION, sizeof(SAVE_MAGIC SAVE_GENERATION) - 1))
        goto done;
    for (const char *hex = data + sizeof(SAVE_MAGIC SAVE_GENERATION) - 1;
         hex < data + used - 1; hex++)
        if (!((*hex >= '0' && *hex <= '9') || (*hex >= 'a' && *hex <= 'f')))
            goto done;
    memcpy(name, data + sizeof SAVE_MAGIC - 1, SAVE_NAME_LENGTH);
    name[SAVE_NAME_LENGTH] = '\0';
    ok = !fstatat(parent, name, &generation, AT_SYMLINK_NOFOLLOW) &&
         S_ISDIR(generation.st_mode) && owned(&generation) &&
         !fstatat(parent, SAVE_MARKER, &after, AT_SYMLINK_NOFOLLOW) && same_marker(marker, &after);
done:
    close(fd);
    close(parent);
    return ok;
}

static int save_userdata(const char *save_dir, char path[MAX_PATH])
{
    int n = snprintf(path, MAX_PATH, "%s%sUserData", save_dir,
                     save_dir[0] && save_dir[strlen(save_dir) - 1] == '/' ? "" : "/");
    return n > 0 && n < MAX_PATH;
}

static int generation_unchanged(void)
{
    char name[SAVE_NAME_LENGTH + 1];
    struct stat marker;
    return read_generation(save_generation.userdata, name, &marker) &&
           !strcmp(name, save_generation.generation) &&
           (!name[0] || same_marker(&marker, &save_generation.marker));
}

int xbox_posix_save_configure(const char *save_dir)
{
    char userdata[MAX_PATH];
    if (!save_dir || !save_userdata(save_dir, userdata))
        return 0;
    if (save_generation.configured)
        return !strcmp(userdata, save_generation.userdata) && generation_unchanged();
    if (!read_generation(userdata, save_generation.generation, &save_generation.marker))
        return 0;
    strcpy(save_generation.userdata, userdata);
    save_generation.root_length = strlen(userdata) - sizeof("/UserData") + 1;
    save_generation.configured = 1;
    return 1;
}

int xbox_posix_save_title(const char *save_dir, char *path, size_t capacity)
{
    if (!xbox_posix_save_configure(save_dir))
        return 0;
    const char *name = save_generation.generation[0] ? save_generation.generation : XBOX_POSIX_SAVE_TITLE;
    int n = snprintf(path, capacity, "%s/%s", save_generation.userdata, name);
    return n > 0 && (size_t)n < capacity;
}

int xbox_posix_save_is_user_data(const char *path)
{
    return save_generation.configured && save_generation.generation[0] &&
           !strcmp(path, save_generation.userdata);
}

int xbox_posix_save_is_generation(const char *path)
{
    if (!save_generation.configured || !save_generation.generation[0])
        return 0;
    const char *name = save_child(path, save_generation.userdata);
    return name && save_child(name, save_generation.generation);
}

/* Resolve spelling below the mapped title or private stage. Reject ambiguous
 * case aliases, links and special files before any file operation. Missing
 * components retain their spelling so normal FATX creation still works. */
int xbox_posix_save_match(char *path, size_t root_length)
{
    char *component = path + root_length;
    char separator_at_root = *component;
    struct stat root;
    *component = '\0';
    int real_directory = !lstat(path, &root) && S_ISDIR(root.st_mode) && owned(&root);
    *component = separator_at_root;
    if (!real_directory)
        return 0;
    while (*component) {
        char *separator = component++;
        char *end = strchr(component, '/');
        if (end)
            *end = '\0';
        struct stat st;
        if (lstat(path, &st)) {
            if (errno != ENOENT)
                return 0;
            *separator = '\0';
            DIR *dir = opendir(path);
            *separator = '/';
            if (!dir)
                return 0;
            unsigned matches = 0;
            struct dirent *entry;
            errno = 0;
            while ((entry = readdir(dir))) {
                if (!strcasecmp(entry->d_name, component)) {
                    memcpy(component, entry->d_name, strlen(component));
                    matches++;
                }
            }
            int error = errno;
            closedir(dir);
            if (error || matches > 1)
                return 0;
            if (!matches) {
                if (end)
                    *end = '/';
                return 1;
            }
            if (lstat(path, &st))
                return 0;
        }
        if (!owned(&st) || !(S_ISDIR(st.st_mode) || (!end && S_ISREG(st.st_mode) && st.st_nlink == 1)))
            return 0;
        if (!end)
            return 1;
        *end = '/';
        component = end;
    }
    return 1;
}

static int save_dot_components(const char *path)
{
    if (strncmp(path, save_generation.userdata, save_generation.root_length) ||
        path[save_generation.root_length] != '/')
        return 0;
    path += save_generation.root_length;
    while (*path) {
        if (*path++ == '/' && path[0] == '.') {
            size_t bytes = strcspn(path, "/");
            if (bytes == 1 || (bytes == 2 && path[1] == '.'))
                return 1;
        }
    }
    return 0;
}

/* Drop repeated separators and map both absolute requests and requests
 * relative to a handle in the selected generation. */
int xbox_posix_save_map(char *path, size_t capacity)
{
    if (!save_generation.configured)
        return 1;
    if (save_generation.generation[0] && save_dot_components(path))
        return 0;
    const char *name = save_child(path, save_generation.userdata);
    if (!name || !*name)
        return 1;
    size_t length = strcspn(name, "/");
    int logical = length == sizeof XBOX_POSIX_SAVE_TITLE - 1 &&
                  !strncasecmp(name, XBOX_POSIX_SAVE_TITLE, length);
    if (!save_generation.generation[0])
        return !logical || generation_unchanged();
    int selected = length == SAVE_NAME_LENGTH && !strncmp(name, save_generation.generation, length);
    if (!logical && !selected)
        return strncmp(name, SAVE_GENERATION, sizeof SAVE_GENERATION - 1) &&
               strncmp(name, SAVE_MARKER, sizeof SAVE_MARKER - 1);

    if (!generation_unchanged())
        return 0;
    char mapped[MAX_PATH];
    int n = snprintf(mapped, sizeof mapped, "%s/%s", save_generation.userdata, save_generation.generation);
    if (n < 0 || n >= (int)sizeof mapped)
        return 0;
    size_t root_length = n, used = n;
    const char *part = name + length;
    while (*part) {
        while (*part == '/')
            part++;
        if (!*part)
            break;
        size_t bytes = strcspn(part, "/");
        if (used + bytes + 1 >= sizeof mapped)
            return 0;
        mapped[used++] = '/';
        memcpy(mapped + used, part, bytes);
        used += bytes;
        part += bytes;
    }
    mapped[used] = '\0';
    if (used >= capacity || !xbox_posix_save_match(mapped, root_length))
        return 0;
    memcpy(path, mapped, used + 1);
    return 1;
}

/* Strip a single trailing '/' (but never the root '/'). */
static void strip_trailing_slash(char* s)
{
    size_t len = strlen(s);
    if (len > 1 && s[len - 1] == '/')
        s[len - 1] = '\0';
}

/* Match the path below the mapped root without regard to case.
 *
 * Xbox file systems ignore case, and titles rely on it: Def Jam opens
 * D:\GCONFIG.XML and D:\FONTS\FONTS.VIV, and the disc has gconfig.xml and
 * fonts/fonts.viv. Windows and a default macOS volume ignore case too, so this
 * only shows on Linux, where the opens failed and the title went on with the
 * data missing -- the front end then computed a 300 MB allocation, the zero
 * fill after its failure ran over the kernel thunk table, and the boot ended
 * in calls through null.
 *
 * Only runs when the exact path does not exist, and only below root_len, so a
 * player's own folders are never touched. Each existing component is replaced
 * in place by its on-disk spelling (an ASCII case difference keeps the
 * length); the first component with no match ends the walk, so a file being
 * created keeps the name the title gave it. */
static void match_case_below(char* path, size_t root_len)
{
    struct stat st;
    char* comp;

    if (stat(path, &st) == 0 || strlen(path) <= root_len)
        return;
    comp = path + root_len;
    while (*comp == '/')
        comp++;
    while (*comp) {
        char* end = strchr(comp, '/');
        char saved = 0;
        DIR* dir;
        struct dirent* ent;
        int found = 0;

        if (end) { saved = *end; *end = '\0'; }
        if (lstat(path, &st) != 0) {
            /* comp is the last component; its directory is everything before it. */
            char* sep = comp - 1;
            *sep = '\0';
            dir = opendir(sep == path ? "/" : path);
            *sep = '/';
            if (dir) {
                while ((ent = readdir(dir)) != NULL) {
                    if (strlen(ent->d_name) == strlen(comp) && strcasecmp(ent->d_name, comp) == 0) {
                        memcpy(comp, ent->d_name, strlen(comp));
                        found = 1;
                        break;
                    }
                }
                closedir(dir);
            }
        } else {
            found = 1;
        }
        if (end) *end = saved;
        if (!found || !end)
            return;
        comp = end + 1;
        while (*comp == '/')
            comp++;
    }
}

/* Recursively create a directory and all missing parents. */
static void mkdir_p(const char* path)
{
    char tmp[MAX_PATH];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp))
        return;
    memcpy(tmp, path, len + 1);

    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "mkdir %s: %s", tmp, strerror(errno));
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
        xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "mkdir %s: %s", tmp, strerror(errno));
}

/* The raw disk and partition devices as image files; see the Windows half
 * for the table and why a directory cannot answer for them. */
#define XBOX_PART_TABLE_OFFSET 0x800
#define XBOX_PART_IN_USE       0x80000000u

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static void posix_disk_images(void)
{
    static const struct { const char *name; uint32_t start, size; } parts[] = {
        { "XBOX_PART_X",  0x00000400, 0x00177000 },  /* X: cache      */
        { "XBOX_PART_Y",  0x00177400, 0x00177000 },  /* Y: cache      */
        { "XBOX_PART_Z",  0x002EE400, 0x00177000 },  /* Z: cache      */
        { "XBOX_PART_C",  0x00465400, 0x000FA000 },  /* C: system     */
        { "XBOX_PART_E",  0x0055F400, 0x00465400 },  /* E: game/save  */
    };
    static const uint64_t part_sectors[6] = {
        0, 0x00465400ull, 0x000FA000ull, 0x00177000ull, 0x00177000ull, 0x00177000ull,
    };
    unsigned char sector[512];
    char image[MAX_PATH * 2];
    int fd;

    memset(sector, 0, sizeof(sector));
    memcpy(sector, "****PARTINFO****", 16);
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        unsigned char *e = sector + 48 + i * 32;   /* 16 magic + 32 reserved */
        size_t n = strlen(parts[i].name);
        memset(e, ' ', 16);
        memcpy(e, parts[i].name, n < 16 ? n : 16);
        put_le32(e + 16, XBOX_PART_IN_USE);
        put_le32(e + 20, parts[i].start);
        put_le32(e + 24, parts[i].size);
        put_le32(e + 28, 0);
    }
    snprintf(image, sizeof(image), "%s/Partition0.img", s_save_dir);
    fd = open(image, O_WRONLY | O_CREAT, 0644);
    if (fd >= 0) {
        if (pwrite(fd, sector, sizeof(sector), XBOX_PART_TABLE_OFFSET) < 0)
            xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "partition table: %s", strerror(errno));
        close(fd);
    }
    /* Extending a file leaves a hole, so these cost nothing until written. */
    for (int p = 1; p <= 5; p++) {
        snprintf(image, sizeof(image), "%s/Partition%d.img", s_save_dir, p);
        fd = open(image, O_WRONLY | O_CREAT, 0644);
        if (fd < 0)
            continue;
        if (ftruncate(fd, (off_t)(part_sectors[p] * 512ull)) != 0)
            xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "size %s: %s", image, strerror(errno));
        close(fd);
    }
}

/* The dashboard's first-run copy: the disc's UDATA/<title id>/ files to the
 * save area's UserData, never over a file already there. */
static void posix_first_run_udata(void)
{
    char root[MAX_PATH * 2], src[MAX_PATH * 3], dst[MAX_PATH * 3];
    DIR *titles, *files;
    struct dirent *t, *f;

    snprintf(root, sizeof(root), "%s/UDATA", s_game_dir);
    titles = opendir(root);
    if (!titles)
        return;
    while ((t = readdir(titles)) != NULL) {
        if (t->d_name[0] == '.' ||
            (save_generation.generation[0] && !strcasecmp(t->d_name, XBOX_POSIX_SAVE_TITLE)))
            continue;
        snprintf(src, sizeof(src), "%s/%s", root, t->d_name);
        files = opendir(src);
        if (!files)
            continue;
        snprintf(dst, sizeof(dst), "%s/UserData/%s", s_save_dir, t->d_name);
        mkdir_p(dst);
        while ((f = readdir(files)) != NULL) {
            struct stat st;
            char buf[65536];
            ssize_t n;
            int in, out;

            snprintf(src, sizeof(src), "%s/%s/%s", root, t->d_name, f->d_name);
            if (stat(src, &st) != 0 || !S_ISREG(st.st_mode))
                continue;
            snprintf(dst, sizeof(dst), "%s/UserData/%s/%s", s_save_dir, t->d_name, f->d_name);
            out = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0644);
            if (out < 0)
                continue;
            in = open(src, O_RDONLY);
            while (in >= 0 && (n = read(in, buf, sizeof(buf))) > 0)
                if (write(out, buf, (size_t)n) != n)
                    break;
            if (in >= 0)
                close(in);
            close(out);
        }
        closedir(files);
    }
    closedir(titles);
}

/* "\Device\Harddisk0\PartitionN" with nothing below it is the device. */
static BOOL posix_partition_device_path(const char *xbox_path, char *out, DWORD n)
{
    int len = match_prefix(xbox_path, "\\Device\\Harddisk0\\Partition");
    const char *rest;

    if (!len || xbox_path[len] < '0' || xbox_path[len] > '9')
        return FALSE;
    rest = xbox_path + len + 1;
    if (*rest == '\\' || *rest == '/')
        rest++;
    if (*rest != '\0')
        return FALSE;
    snprintf(out, n, "%s/Partition%c.img", s_save_dir, xbox_path[len]);
    return TRUE;
}

void xbox_path_init(const char* game_dir, const char* save_dir)
{
    if (game_dir) {
        snprintf(s_game_dir, sizeof(s_game_dir), "%s", game_dir);
    } else {
        /* Neutral default: CWD/"game", the layout game projects use. */
        char cwd[MAX_PATH];
        if (!getcwd(cwd, sizeof(cwd)))
            snprintf(cwd, sizeof(cwd), ".");
        snprintf(s_game_dir, sizeof(s_game_dir), "%s/game", cwd);
    }

    if (save_dir) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", save_dir);
    } else {
        /* XDG base-directory spec: $XDG_DATA_HOME or ~/.local/share */
        const char* xdg = getenv("XDG_DATA_HOME");
        if (xdg && xdg[0]) {
            snprintf(s_save_dir, sizeof(s_save_dir), "%s/xboxrecomp", xdg);
        } else {
            const char* home = getenv("HOME");
            snprintf(s_save_dir, sizeof(s_save_dir), "%s/.local/share/xboxrecomp",
                     (home && home[0]) ? home : ".");
        }
    }

    strip_trailing_slash(s_game_dir);
    strip_trailing_slash(s_save_dir);

    /* What the Windows half sets up, for the same reasons given there: the
     * save-side directories, the disc's first-run UDATA copy, and the image
     * files that stand in for the raw partition devices. */
    {
        static const char *const subs[] = { "TitleData", "UserData", "Cache",
                                            "SystemData" };
        char path[MAX_PATH * 2];
        mkdir_p(s_save_dir);
        for (size_t i = 0; i < sizeof(subs) / sizeof(subs[0]); i++) {
            snprintf(path, sizeof(path), "%s/%s", s_save_dir, subs[i]);
            mkdir_p(path);
        }
        posix_first_run_udata();
        posix_disk_images();
    }

    s_initialized = TRUE;
    xbox_log(XBOX_LOG_INFO, XBOX_LOG_PATH, "Path init: game=%s, save=%s",
             s_game_dir, s_save_dir);
}

BOOL xbox_translate_path(const char* xbox_path, xbox_host_char* host_path_buf, DWORD buf_size)
{
    const char* remainder = NULL;
    const char* base_dir  = NULL;
    const char* sub_dir   = NULL;
    int         skip;

    if (!xbox_path || !host_path_buf || buf_size == 0)
        return FALSE;

    if (!s_initialized)
        xbox_path_init(NULL, NULL);

    {
        char linked[512];
        if (resolve_symlink(xbox_path, linked, sizeof(linked)))
            return xbox_translate_path(linked, host_path_buf, buf_size);
    }

    if (posix_partition_device_path(xbox_path, host_path_buf, buf_size)) {
        fprintf(stderr, "  [PATH] %s -> partition image\n", xbox_path);
        fflush(stderr);
        return TRUE;
    }

    for (int i = 0; i < PATH_RULE_COUNT; i++) {
        skip = match_rule(xbox_path, &s_rules[i]);
        if (skip) {
            remainder = xbox_path + skip;
            base_dir  = s_rules[i].to_save ? s_save_dir : s_game_dir;
            sub_dir   = s_rules[i].sub_posix;
            goto translate;
        }
    }

    /* Unrecognized path: pass through, just normalize separators. */
    xbox_log(XBOX_LOG_WARN, XBOX_LOG_PATH, "Unrecognized Xbox path: %s", xbox_path);
    snprintf(host_path_buf, buf_size, "%s", xbox_path);
    for (char* p = host_path_buf; *p; p++)
        if (*p == '\\') *p = '/';
    return TRUE;

translate:
    /* The same line and the same notification as the Windows translator: the
     * unattended-run tooling reads one and times its input by the other. */
    fprintf(stderr, "  [PATH] %s\n", xbox_path);
    xbox_AnchorNoteOpen(xbox_path);
    if (!path_quiet()) fflush(stderr);
    {
        char remainder_posix[MAX_PATH];
        if (snprintf(remainder_posix, sizeof(remainder_posix), "%s", remainder)
                >= (int)sizeof remainder_posix)
            return FALSE;

        /* Xbox paths use backslashes -> POSIX slashes. */
        for (char* p = remainder_posix; *p; p++)
            if (*p == '\\') *p = '/';

        if (sub_dir) {
            if (snprintf(host_path_buf, buf_size, "%s%s/%s", base_dir, sub_dir, remainder_posix)
                    >= (int)buf_size)
                return FALSE;

            /* Ensure the save directory tree exists. */
            char dir_path[MAX_PATH];
            snprintf(dir_path, sizeof(dir_path), "%s%s", base_dir, sub_dir);
            mkdir_p(dir_path);
        } else {
            if (snprintf(host_path_buf, buf_size, "%s/%s", base_dir, remainder_posix) >= (int)buf_size)
                return FALSE;
        }

        {
            size_t n = strlen(host_path_buf);
            while (n > 1 && host_path_buf[n - 1] == '/')
                host_path_buf[--n] = '\0';
        }
        const char *userdata = save_generation.generation[0]
            ? save_child(host_path_buf, save_generation.userdata) : NULL;
        if (!userdata || (strncasecmp(userdata, XBOX_POSIX_SAVE_TITLE, sizeof XBOX_POSIX_SAVE_TITLE - 1)
                          && userdata[0] != '.'))
            match_case_below(host_path_buf,
                             strlen(base_dir) + (sub_dir ? strlen(sub_dir) : 0));

        XBOX_TRACE(XBOX_LOG_PATH, "%s -> %s", xbox_path, host_path_buf);
        return TRUE;
    }
}

#endif /* _WIN32 */

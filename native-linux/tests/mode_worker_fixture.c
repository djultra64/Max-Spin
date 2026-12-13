/* Synthetic process for exercising the native supervisor. djultra64. */
#include "image_handoff.h"
#include "kernel/kernel.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#ifndef MODE_FIXTURE_IPC
#include <X11/Xlib.h>
#endif
#include <sys/stat.h>
#include <unistd.h>
#endif

enum { PAGE_BYTES = 4096, SEQUENCE_OFFSET = 600 };
static const char *const route[] = {
    "default.xbe", "TopSpin(Menu).xbe", "TopSpin(Game).xbe",
    "TopSpin(Menu).xbe", "TopSpin(Training).xbe", "TopSpin(Menu).xbe",
    "TopSpin(Career).xbe", "TopSpin(PlayerCreator).xbe", "TopSpin(Career).xbe",
    "TopSpin(Shop).xbe", "TopSpin(Online).xbe", "TopSpin(Stop).xbe",
};
static const char original_settings[] =
    "version=1\nresolution_height=1440\naa=guest\nfilter2d=original\nframe_cap=60\nwindow_mode=windowed\n";
static unsigned char input[PAGE_BYTES];
static size_t input_size;
static XboxFirmwareReturnCallback firmware;
#ifdef MODE_FIXTURE_VULKAN
int mode_fixture_present(uint64_t owner, unsigned step);
#endif

int xbox_SetInitialLaunchDataPage(const void *page, size_t bytes)
{
    if (bytes && (!page || bytes != sizeof input))
        return 0;
    if (bytes)
        memcpy(input, page, bytes);
    input_size = bytes;
    return 1;
}

void xbox_SetFirmwareReturnCallback(XboxFirmwareReturnCallback callback)
{
    firmware = callback;
}

void topspin_host_input_shutdown(void) {}

static void make_page(unsigned char page[PAGE_BYTES], unsigned step, const char *filename)
{
    const char *const prefixes[] = {"", "d:\\", "\\Device\\CdRom0;", "\\Device\\CdRom0\\"};
    for (size_t i = 0; i < PAGE_BYTES; ++i)
        page[i] = (unsigned char)(i * 73u + step);
    snprintf((char *)page + 8, 520, "%s%s", prefixes[step % 4], filename);
    page[SEQUENCE_OFFSET] = (unsigned char)step;
}

static int write_file(const char *path, const void *bytes, size_t count)
{
    FILE *file = path ? fopen(path, "wb") : NULL;
    if (!file)
        return 0;
    int ok = fwrite(bytes, 1, count, file) == count;
    return fclose(file) == 0 && ok;
}

static int check_settings(void)
{
    const char *filename = getenv("TOPSPIN_SESSION_RENDER_INI");
    FILE *file = filename ? fopen(filename, "rb") : NULL;
    if (!file)
        return 0;
    char settings[sizeof original_settings] = {0};
    size_t count = fread(settings, 1, sizeof settings, file);
    return fclose(file) == 0 && count == sizeof original_settings - 1 &&
        memcmp(settings, original_settings, count) == 0;
}

static int make_output_directory(void)
{
    const char *path = getenv("TOPSPIN_LAUNCH_PAGE_OUT");
    if (!path)
        return 0;
#ifdef _WIN32
    return CreateDirectoryA(path, NULL) != 0;
#else
    return mkdir(path, 0700) == 0;
#endif
}

static uint64_t owner_window(int cancel)
{
#ifdef _WIN32
    const char *value = getenv("MAX_SPIN_PARENT_HWND");
    HWND window = value ? (HWND)(uintptr_t)strtoull(value, NULL, 10) : NULL;
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) || pid == GetCurrentProcessId())
        return 0;
    if (cancel) {
        const char *name = getenv("MAX_SPIN_QUIT_EVENT");
        HANDLE quit = name ? OpenEventA(SYNCHRONIZE, FALSE, name) : NULL;
        if (!quit)
            return 0;
        int ok = PostMessageW(window, WM_CLOSE, 0, 0) &&
            WaitForSingleObject(quit, 5000) == WAIT_OBJECT_0;
        CloseHandle(quit);
        if (!ok)
            return 0;
    }
#elif defined(MODE_FIXTURE_IPC)
    const char *value = getenv("TOPSPIN_PARENT_X11_WINDOW");
    unsigned long window = value ? strtoul(value, NULL, 10) : 0;
    if (!window || (cancel && !write_file(getenv("MODE_FIXTURE_CLOSE"), "Q", 1)))
        return 0;
#else
    const char *value = getenv("TOPSPIN_PARENT_X11_WINDOW");
    Window window = value ? strtoul(value, NULL, 10) : None;
    Display *display = XOpenDisplay(NULL);
    if (!display)
        return 0;
    XWindowAttributes attributes;
    int ok = window && XGetWindowAttributes(display, window, &attributes);
    if (ok && cancel) {
        XEvent event = {0};
        event.xclient.type = ClientMessage;
        event.xclient.window = window;
        event.xclient.message_type = XInternAtom(display, "WM_PROTOCOLS", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = XInternAtom(display, "WM_DELETE_WINDOW", False);
        event.xclient.data.l[1] = CurrentTime;
        ok = XSendEvent(display, window, False, NoEventMask, &event);
        XSync(display, False);
    }
    XCloseDisplay(display);
    if (!ok)
        return 0;
#endif
    return (uint64_t)(uintptr_t)window;
}

/* Missing athlete slots must keep the original directory on every handoff. */
static int default_assets_intact(const char *assets)
{
    const char *expected = getenv("MODE_FIXTURE_DEFAULT_ASSETS");
    if (!expected)
        return 1; /* Packaged-session checks have their own asset layout. */
    char path[4096];
#ifdef _WIN32
    if (!_fullpath(path, assets, sizeof path) || _stricmp(path, expected))
        return 0;
#else
    struct stat source, received;
    if (stat(expected, &source) || stat(assets, &received) ||
        source.st_dev != received.st_dev || source.st_ino != received.st_ino)
        return 0;
#endif
    int n = snprintf(path, sizeof path, "%s/resource", assets);
    if (n < 0 || (size_t)n >= sizeof path)
        return 0;
    FILE *file = fopen(path, "rb");
    if (!file)
        return 0;
    static const char original[] = "original player";
    char data[sizeof original];
    int ok = fread(data, 1, sizeof data, file) == sizeof original - 1 &&
             !ferror(file) && !memcmp(data, original, sizeof original - 1);
    return fclose(file) == 0 && ok;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--query-video-size")) {
        if (!check_settings() || getenv("TOPSPIN_SESSION_INTERNAL_HEIGHT"))
            return 89;
        puts("{\"width\":2560,\"height\":1440}");
        return 0;
    }
    enum { ROUTE_COUNT = sizeof route / sizeof route[0] };
    const char *scenario = getenv("MODE_FIXTURE_SCENARIO");
    const char *family = getenv("TOPSPIN_CONTROLLER_FAMILY");
    const char *height = getenv("TOPSPIN_SESSION_INTERNAL_HEIGHT");
    if (!height || strcmp(height, "1440")) {
        fprintf(stderr, "MODE-FIXTURE expected frozen 1440p; got %s\n", height ? height : "(unset)");
        return 88;
    }
    if (argc != 4 || !scenario || !family || !topspin_image_handoff_init() || !firmware)
        return 90;
    if (!strcmp(scenario, "storage")) {
        /* Read a fixture-only marker through the actual worker argument.
         * Never write to a supplied save path. */
        char path[4096], marker[32] = {0};
        int length = snprintf(path, sizeof path, "%s/UserData/fixture-only.txt", argv[3]);
        if (length <= 0 || (size_t)length >= sizeof path || !check_settings())
            return 101;
        FILE *file = fopen(path, "rb");
        if (!file) return 102;
        size_t got = fread(marker, 1, sizeof marker, file);
        if (fclose(file) || !got || got >= sizeof marker) return 103;
        if (strcmp(marker, "standalone") && strcmp(marker, "managed")) return 104;
        fprintf(stderr, "STORAGE-FIXTURE %s %s\n", marker, family);
        return !strcmp(marker, "managed") ? 37 : 0;
    }
    if (!default_assets_intact(argv[1])) {
        fprintf(stderr, "MODE-FIXTURE missing slots changed default assets: %s\n", argv[1]);
        return 87;
    }
    /* Both packaged entry points start at Menu. The standalone supervisor
     * tests start one hop earlier at Boot. Only a real handoff has input. */
    const unsigned step = input_size ? input[SEQUENCE_OFFSET] : !!getenv("MODE_FIXTURE_FROM_MENU");
    if (step >= ROUTE_COUNT || (input_size && !step))
        return 91;
    const char *filename = argv[2];
    for (const char *p = filename; *p; ++p)
        if (*p == '/' || *p == '\\')
            filename = p + 1;
    if (strcmp(filename, route[step]) || !check_settings() ||
        strcmp(family, input_size ? "nintendo" : "xbox"))
        return 92;

    unsigned char page[PAGE_BYTES + 1] = {0};
    if (input_size) {
        make_page(page, step, route[step]);
        if (memcmp(page, input, PAGE_BYTES))
            return 93;
    } else {
        const char *state = getenv("TOPSPIN_CONTROLLER_SESSION_FILE");
        if (!write_file(state, "nintendo\n", 9) ||
            !write_file(getenv("MODE_FIXTURE_SETTINGS"), "# changed during session\n", 25))
            return 94;
    }

    uint64_t window = owner_window(0);
    if (!window)
        return 95;
#ifdef MODE_FIXTURE_VULKAN
    if (!strcmp(scenario, "normal")) {
        if (!mode_fixture_present(window, step) || owner_window(0) != window)
            return 99;
        fprintf(stderr, "MODE-PRESENT %u %" PRIu64 "\n", step, window);
    }
#endif
    fprintf(stderr, "MODE-FIXTURE %u %" PRIu64 " %s\n", step, window, filename);
    const char *frames = getenv("TOPSPIN_FRAME_CSV");
    const char *career = getenv("TOPSPIN_CAREER_TRACE");
    if (frames && career) {
        const char *p;
        for (p = frames; *p; ++p) if (*p == '/' || *p == '\\') frames = p + 1;
        for (p = career; *p; ++p) if (*p == '/' || *p == '\\') career = p + 1;
        fprintf(stderr, "MODE-TRACE %u %s %s\n", step, frames, career);
    }
    fflush(stderr);
    /* Report startup failure without starting a renderer on an unsupported adapter. */
    if (!strcmp(scenario, "gpu-startup-error"))
        return TOPSPIN_VULKAN_STARTUP_ERROR;
    if (step + 1 == ROUTE_COUNT)
        return 0;

    make_page(page, step + 1, !strcmp(scenario, "unknown") ? "unknown.xbe" : route[step + 1]);
    if (!strcmp(scenario, "nonfile"))
        return make_output_directory() ? 0 : 96;
    if (!strcmp(scenario, "truncated") || !strcmp(scenario, "oversized")) {
        size_t bytes = !strcmp(scenario, "truncated") ? PAGE_BYTES - 1 : PAGE_BYTES + 1;
        return write_file(getenv("TOPSPIN_LAUNCH_PAGE_OUT"), page, bytes) ? 0 : 96;
    }
    if (!strcmp(scenario, "publish-error")) {
        if (!make_output_directory()) return 96;
        int status = firmware(2, page, PAGE_BYTES);
        const char *out = getenv("TOPSPIN_LAUNCH_PAGE_OUT");
#ifdef _WIN32
        if (!RemoveDirectoryA(out)) return 96;
#else
        if (rmdir(out)) return 96;
#endif
        return status;
    }
    int status = firmware(2, page, PAGE_BYTES);
    if (status) return status;
    if (!strcmp(scenario, "worker-error"))
        return 17;
    if (!strcmp(scenario, "cancel")) {
        if (!owner_window(1))
            return 97;
#ifndef _WIN32
        /* The supervisor stops its own fixture after the owner reports close. */
        sleep(5);
        return 98;
#endif
    }
    return 0;
}

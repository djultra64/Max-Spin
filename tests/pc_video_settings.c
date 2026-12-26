/* Exercise real graphics.ini and the pre-device renderer. No title or GPU. djultra64. */
#include "render_config.h"
#include "native_graphics.h"
#include "d3d/d3d8_present.h"
#include "d3d/d3d8_sprite_xbr.h"
#include "d3d/d3d8_vk_rt.h"
#include "d3d/pc_vulkan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
/* This test links without host_windows.c; its values are ASCII. */
#undef getenv
char *topspin_windows_getenv(const char *key) { return getenv(key); }
int topspin_windows_setenv(const char *key, const char *value, int replace)
{
    return !replace && getenv(key) ? 0 : _putenv_s(key, value);
}
int topspin_windows_lstat(const char *path, struct topspin_windows_stat *result)
{
    /* Only our regular, ASCII-named temporary INI. Actual I/O uses the
     * Windows graphics settings adapter, including its path checks. */
    struct _stat64 st;
    if (_stat64(path, &st)) return -1;
    result->st_mode = st.st_mode;
    return 0;
}
#endif
static unsigned numerator, factor, calls;
static uint32_t limit_w = 8192, limit_h = 8192;
static int depth_bytes = 4, padded, measurements;
static int measure(uint32_t w, uint32_t h, uint64_t *color, uint64_t *depth)
{
    assert(w <= limit_w && h <= limit_h);
    ++measurements;
    *color = (uint64_t)w*h*4 + padded;
    *depth = (uint64_t)w*h*depth_bytes + padded;
    return 1;
}
int sxui_available(void) { return 1; }
int d3d8_vk_sprite_filter_supported(void) { return 1; }
int d3d8_vk_set_sprite_filter(unsigned f) { factor = f; return 1; }
int pc_vk_set_raster(uint32_t width, uint32_t height, uint32_t aa1_width, uint32_t aa1_height)
{
    assert(aa1_width == 640 && aa1_height == 480 && height && width*9 == height*16 && !calls++);
    numerator = height;
    return 1;
}
int d3d8_vk_raster_limits(uint32_t *w, uint32_t *h)
{
    *w = limit_w;
    *h = limit_h;
    return 1;
}
void d3d8_present_enable_scaling(int enabled) { assert(enabled); }
void d3d8_present_set_render_scale(unsigned scale) { assert(scale == 1); }
void d3d8_present_set_canvas_aspect(unsigned n, unsigned d) { assert(!n && !d); }
void d3d8_present_set_aspect(int keep, unsigned n, unsigned d) { assert(keep && n == 16 && d == 9); }

static void menu(void)
{
    TopspinNativeGraphics model = {0};
    PcVkRasterCaps caps = {limit_w, limit_h, UINT64_MAX, measure, 0};
    uint32_t width = 1280, height = 720;
    char label[40];
    assert(topspin_render_fit(&caps, &width, &height));
    assert(topspin_native_graphics_configure(&model, "graphics.ini", topspin_render_graphics_ready,
                                            NULL, 720, TOPSPIN_AA_GUEST, TOPSPIN_FILTER_ORIGINAL));
    topspin_native_graphics_begin(&model);
    assert(model.running.interpolation == TOPSPIN_INTERPOLATION_ON);
    assert(model.saved.interpolation == TOPSPIN_INTERPOLATION_PAN);
    assert(strstr(model.status, "RESTART"));
    assert(topspin_native_graphics_value(&model, 3, label, sizeof label) && !strcmp(label, "PAN ONLY"));
    assert(topspin_native_graphics_adjust(&model, 3, -1));
    assert(topspin_native_graphics_value(&model, 3, label, sizeof label) && !strcmp(label, "ADAPTIVE"));
    assert(topspin_native_graphics_adjust(&model, 3, -1));
    assert(topspin_native_graphics_value(&model, 3, label, sizeof label) && !strcmp(label, "OFF"));
    assert(topspin_native_graphics_adjust(&model, 3, 1));
    assert(model.requested.interpolation == TOPSPIN_INTERPOLATION_ON);
    topspin_native_graphics_begin(&model);  /* Exit without saving. */
    assert(model.requested.interpolation == TOPSPIN_INTERPOLATION_PAN);
    assert(topspin_native_graphics_adjust(&model, 3, 1));
    assert(topspin_native_graphics_save(&model));
    assert(model.saved.interpolation == TOPSPIN_INTERPOLATION_OFF);
    assert(model.saved.frame_cap == 60 && model.saved.cinematic_fps == TOPSPIN_CINEMATIC_ORIGINAL);
    assert(strstr(model.status, "RESTART"));
    assert(topspin_render_interpolation() == TOPSPIN_INTERPOLATION_ON);
    assert(!strcmp(getenv("TOPSPIN_INTERP"), "1"));
}

int main(int argc, char **argv)
{
    TopspinGraphicsSettings value, stored;
    topspin_graphics_settings_defaults(&value);
    char error[192] = "";
    if (argc == 2 && !strcmp(argv[1], "write")) {
        TopspinGraphicsCapabilities caps;
        topspin_graphics_capabilities_defaults(&caps);
        /* New settings are explicit, including the legacy pan choice. */
        assert(value.interpolation == TOPSPIN_INTERPOLATION_ON);
        for (int i = 0; i < TOPSPIN_INTERPOLATION_COUNT; ++i) {
            TopspinGraphicsSettings chosen = value;
            char text[1536];
            chosen.interpolation = (TopspinInterpolation)i;
            assert(topspin_graphics_settings_format(&chosen, text, sizeof text, error, sizeof error));
            assert(strstr(text, "\ninterpolation="));
            assert(topspin_graphics_settings_parse(text, strlen(text), &stored, error, sizeof error));
            assert(stored.interpolation == chosen.interpolation);
        }
        if (!topspin_graphics_settings_apply("graphics.ini", &value, &caps, &stored, error, sizeof error) ||
            !topspin_graphics_settings_load("graphics.ini", &value, error, sizeof error)) {
            fprintf(stderr, "Cannot round trip graphics.ini: %s\n", error);
            return 2;
        }
        return 0;
    }
    if (!topspin_configure_render_scale()) return 2;
    if (argc == 2 && !strcmp(argv[1], "menu")) {
        menu();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "interpolation")) {
        const char *chosen = getenv("TOPSPIN_INTERP");
        assert(topspin_render_interpolation() == (chosen && !strcmp(chosen, "1") ? TOPSPIN_INTERPOLATION_ON :
                                                 chosen && !strcmp(chosen, "pan") ? TOPSPIN_INTERPOLATION_PAN :
                                                 TOPSPIN_INTERPOLATION_OFF));
        puts(chosen ? chosen : "not set");
        return 0;
    }
    unsigned w, h;
    topspin_render_output_size(&w, &h);
    if ((argc == 4 || argc == 7 || argc == 8) && !strcmp(argv[1], "fit")) {
        limit_w = (uint32_t)strtoul(argv[2], NULL, 10);
        limit_h = (uint32_t)strtoul(argv[3], NULL, 10);
        uint32_t rw = numerator / 9u * 16u, rh = numerator;
        value.resolution_height = h;
        value.aa = topspin_render_antialiasing();
        PcVkRasterCaps caps = {limit_w, limit_h, UINT64_MAX, measure, 0};
        if (argc >= 7) {
            if (argc == 8) caps.extended_target_budget = strtoull(argv[7],NULL,10);
            caps.target_budget = strtoull(argv[4],NULL,10);
            depth_bytes = atoi(argv[5]);
            padded = atoi(argv[6]);
        }
        int accepted = topspin_render_fit(&caps, &rw, &rh);
        int measured = measurements;
        int ready = topspin_render_graphics_ready(&value, NULL);
        assert(measured <= 18 && measured == measurements);
        unsigned after_w, after_h;
        topspin_render_output_size(&after_w, &after_h);
        assert(w == after_w && h == after_h);
        if (!accepted) {
            assert(!ready && rh == numerator && rw == numerator / 9u * 16u);
            puts("0");
            return 0;
        }
        value.resolution_height = topspin_render_active_height();
        value.aa = topspin_render_antialiasing();
        assert(topspin_render_graphics_ready(&value, NULL));
        printf("%u %u %u %u %u %d %d\n", w, h, rw, rh, value.resolution_height,
               value.aa == TOPSPIN_AA_SSAA2X2, ready);
        return 0;
    }
    printf("%u %u %u %u %d\n", w, h, numerator, factor, (int)topspin_graphics_session_window_mode());
    return 0;
}

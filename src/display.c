#include "common.h"
#include "display.h"
#include "config.h"
#include "input.h"
#include "memory.h"
#include "unreal.h"

static int eye_width, eye_height;

static const float MIRROR_ORIGINAL[4] = {0.05f, 0.2f, 0.45f, 0.8f};
static const float MIRROR_LEFT_EYE[4] = {0, 0, 0.5f, 1};
static int mirror_patched;

static void fix_mirror(void) {
    static int done;
    if (done) return;
    done = 1;
    mirror_patched = patch_memory(exe_address(EXE_MIRROR_RECT), MIRROR_ORIGINAL, sizeof MIRROR_ORIGINAL,
                                  MIRROR_LEFT_EYE, sizeof MIRROR_LEFT_EYE);
    log_line("mirror crop %s", mirror_patched ? "patched" : "unknown");
}

static float visible_width(void) { return mirror_patched ? 1 : 0.8f; }
static float visible_height(void) { return mirror_patched ? 1 : 0.6f; }

void render_size(int *width, int *height) {
    if (!eye_width) {
        fix_mirror();
        eye_width = (int)((int)(config.width * config.render_scale) / visible_width()) & ~1;
        eye_height = (int)((int)(config.height * config.render_scale) / visible_height()) & ~1;
        log_line("eye render size %dx%d", eye_width, eye_height);
    }
    *width = eye_width;
    *height = eye_height;
}

void view_extent(float *x, float *y) {
    int width = 16, height = 9;
    window_size(&width, &height);
    *x = tanf(config.fov * 0.5f * DEG_TO_RAD);
    *y = *x * height / width;
}

void projection_extent(float *x, float *y) {
    int width, height;
    render_size(&width, &height);
    float aspect = (height * visible_height()) / (width * visible_width());
    if (window_size(&width, &height)) aspect = (float)height / width;
    float half_width = tanf(config.fov * 0.5f * DEG_TO_RAD);
    *x = half_width / visible_width();
    *y = half_width * aspect / visible_height();
}

float refresh_rate(void) {
    static float rate;
    if (rate) return rate;
    if (config.max_fps > 0) return rate = config.max_fps;

    DEVMODEW mode = {.dmSize = sizeof mode};
    rate = 60;
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 30)
        rate = (float)mode.dmDisplayFrequency;
    log_line("pacing to %.0f Hz", rate);
    return rate;
}

void wait_for_next_frame(void) {
    static int64_t next;
    int64_t frame = (int64_t)(clock_rate() / refresh_rate()), now = clock_now();
    if (now > next + frame) next = now;
    while (now < next) {
        int64_t ms = (next - now) * 1000 / clock_rate();
        if (ms > 1)
            Sleep((DWORD)ms - 1);
        else
            SwitchToThread();
        now = clock_now();
    }
    next += frame;
}

typedef struct {
    int width, height, mode;
} Resolution;

static Resolution *engine_resolution(void) { return exe_address(EXE_RESOLUTION); }

static int request_window_mode(void) {
    static const uint8_t code[8] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74};
    void (*request_resolution_change)(int, int, int) = exe_function(EXE_REQUEST_RESOLUTION, code);
    if (!request_resolution_change) return 0;
    request_resolution_change(config.width, config.height, config.window_mode);
    return 1;
}

void window_mode_at_start(void) {
    static int done;
    if (done) return;
    done = 1;

    Resolution *now = engine_resolution();
    if (game_window() || !request_window_mode()) return;
    log_line("window: %s %dx%d instead of mode %d %dx%d",
             config.window_mode == WINDOW_FULLSCREEN ? "fullscreen" : "windowed", config.width, config.height,
             now->mode, now->width, now->height);
    *now = (Resolution){config.width, config.height, config.window_mode};
}

void window_mode_update(void) {
    static int requests;
    const Resolution *now = engine_resolution();
    int is_stereo_window = now->width == 2 * eye_width && now->height == eye_height;
    if (requests && !is_stereo_window) return;
    if (requests < 4) log_line("window: was mode %d %dx%d", now->mode, now->width, now->height);
    if (requests < 1000) requests++;
    request_window_mode();
}

#include "common.h"
#include "config.h"

#define SECTION L"wd-courage"

Config config;

static void read_text(const wchar_t *key, char *out, int size) {
    wchar_t path[MOD_PATH_SIZE], value[64];
    mod_path(path, L"wd-courage.ini");
    GetPrivateProfileStringW(SECTION, key, L"", value, ARRAY_SIZE(value), path);
    int i = 0;
    for (; value[i] && i < size - 1; i++) out[i] = (char)value[i];
    out[i] = 0;
}

static float read_number(const wchar_t *key, float fallback) {
    char value[32];
    read_text(key, value, sizeof value);
    return value[0] ? (float)atof(value) : fallback;
}

static void load_window_settings(void) {
    char mode[16];
    read_text(L"WindowMode", mode, sizeof mode);
    config.window_mode = _stricmp(mode, "windowed") ? WINDOW_FULLSCREEN : WINDOW_WINDOWED;
    config.width = (int)read_number(L"Width", 0);
    config.height = (int)read_number(L"Height", 0);

    int screen_width = GetSystemMetrics(SM_CXSCREEN), screen_height = GetSystemMetrics(SM_CYSCREEN);
    if (config.width <= 0 || config.height <= 0) {
        config.width = screen_width;
        config.height = screen_height;
    }

    const wchar_t *args = GetCommandLineW(), *option;
    if ((option = wcsstr(args, L"-ResX="))) config.width = _wtoi(option + 6);
    if ((option = wcsstr(args, L"-ResY="))) config.height = _wtoi(option + 6);
    if (wcsstr(args, L"-windowed"))
        config.window_mode = WINDOW_WINDOWED;
    else if (wcsstr(args, L"-fullscreen"))
        config.window_mode = WINDOW_FULLSCREEN;

    if (config.width < 320 || config.height < 200) {
        config.width = screen_width;
        config.height = screen_height;
    }
}

void config_load(void) {
    load_window_settings();
    config.render_scale = clampf(read_number(L"RenderScale", 100), 25, 200) / 100;
    config.max_fps = read_number(L"MaxFPS", 0);

    read_text(L"Subtitles", config.subtitles, sizeof config.subtitles);
    if (!config.subtitles[0]) strcpy(config.subtitles, "en");
    read_text(L"Voice", config.voice, sizeof config.voice);
    config.subtitle_scale = clampf(read_number(L"SubtitleSize", 100), 50, 300) / 100;

    config.fov = clampf(read_number(L"FOV", 90), 50, 130);
    config.sensitivity = read_number(L"Sensitivity", 0.06f);
    config.invert_y = (int)read_number(L"InvertY", 0);
    config.crosshair = (int)read_number(L"Crosshair", 1);
    config.reach = clampf(read_number(L"Reach", 1.6f), 0.5f, 3);
    config.shift_speed = read_number(L"ShiftSpeed", 1.3f);
    config.stand_height = read_number(L"StandHeight", 1.62f);
    config.crouch_height = read_number(L"CrouchHeight", 0.85f);
    config.lean_distance = read_number(L"LeanDistance", 0.25f);

    config.mask_right_eye = (int)read_number(L"MaskRightEye", 0);
    config.log = (int)read_number(L"Log", 1);

#ifdef DEBUG
    config.no_probe = (int)read_number(L"NoProbe", 0);
    config.startup_delay = (int)read_number(L"Delay", 0);
    config.slow_hands = read_number(L"Slow", 1);
#endif
}

int config_save(const wchar_t *key, const wchar_t *value) {
    wchar_t path[MOD_PATH_SIZE];
    mod_path(path, L"wd-courage.ini");
    return WritePrivateProfileStringW(SECTION, key, value, path);
}

#pragma once
#include "common.h"

enum { WINDOW_FULLSCREEN = 1, WINDOW_WINDOWED = 2 };

typedef struct {
    int width, height, window_mode;
    float render_scale;
    float max_fps;

    char subtitles[16], voice[16];
    float subtitle_scale;

    float fov;
    float sensitivity;
    int invert_y;
    int crosshair;
    float reach, shift_speed, stand_height, crouch_height, lean_distance;

    int mask_right_eye;
    int log;

#ifdef DEBUG
    int no_probe;
    int startup_delay;
    float slow_hands;
#endif
} Config;

extern Config config;

void config_load(void);

int config_save(const wchar_t *key, const wchar_t *value);

#pragma once

#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#define COBJMACROS
#include <windows.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEG_TO_RAD 0.0174533f
#define HALF_PI 1.5707963f
#define TWO_PI 6.2831853f
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#define MOD_PATH_SIZE (MAX_PATH + 32)

void log_line(const char *format, ...) __attribute__((format(ms_printf, 1, 2)));

void mod_path(wchar_t *path, const wchar_t *file);

void lock_state(void);
void unlock_state(void);

int64_t clock_now(void);
int64_t clock_rate(void);

static inline float clampf(float value, float low, float high) {
    return value < low ? low : value > high ? high : value;
}

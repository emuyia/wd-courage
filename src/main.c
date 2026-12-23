#include "common.h"
#include "config.h"
#include "language.h"
#include "openvr.h"
#include "subtitles.h"

#include <mmsystem.h>
#include <stdarg.h>

static wchar_t mod_dir[MAX_PATH];
static FILE *log_file;
static CRITICAL_SECTION state_lock;
static int64_t ticks_per_second;

void log_line(const char *format, ...) {
    if (!log_file) return;
    va_list args;
    va_start(args, format);
    fprintf(log_file, "[%8lu] ", GetTickCount());
    vfprintf(log_file, format, args);
    fputc('\n', log_file);
    fflush(log_file);
    va_end(args);
}

void mod_path(wchar_t *path, const wchar_t *file) { swprintf(path, MOD_PATH_SIZE, L"%ls\\%ls", mod_dir, file); }

void lock_state(void) { EnterCriticalSection(&state_lock); }
void unlock_state(void) { LeaveCriticalSection(&state_lock); }

int64_t clock_now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

int64_t clock_rate(void) { return ticks_per_second; }

static void find_mod_dir(HINSTANCE dll) {
    GetModuleFileNameW(dll, mod_dir, MAX_PATH);
    wchar_t *slash = wcsrchr(mod_dir, L'\\');
    if (slash) *slash = 0;
}

BOOL WINAPI DllMain(HINSTANCE dll, DWORD reason, LPVOID reserved) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;

    DisableThreadLibraryCalls(dll);
    InitializeCriticalSection(&state_lock);
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    ticks_per_second = frequency.QuadPart;

    find_mod_dir(dll);
    config_load();
    if (config.log) {
        wchar_t path[MOD_PATH_SIZE];
        mod_path(path, L"wd-courage.log");
        log_file = _wfopen(path, L"w");
    }

    text_language = language_from_name(config.subtitles);
    if (text_language >= 0) subtitles_load();
    openvr_init();
    timeBeginPeriod(1);
    log_line("wd-courage loaded");
    return TRUE;
}

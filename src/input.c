#include "input.h"
#include "state.h"

static HWND window;
static WNDPROC original_wndproc;
static double mouse_dx, mouse_dy;

HWND game_window(void) { return window; }
int window_focused(void) { return window && GetForegroundWindow() == window; }
int key_down(int virtual_key) { return (GetAsyncKeyState(virtual_key) & 0x8000) != 0; }

int window_size(int *width, int *height) {
    RECT r;
    if (!window || !GetClientRect(window, &r) || r.right < 64 || r.bottom < 64) return 0;
    *width = r.right;
    *height = r.bottom;
    return 1;
}

void take_mouse_movement(float *dx, float *dy) {
    *dx = (float)mouse_dx;
    *dy = (float)mouse_dy;
    mouse_dx = mouse_dy = 0;
}

int mouse_position(POINT *point) { return GetCursorPos(point) && ScreenToClient(window, point); }

void centre_mouse(void) {
    int width, height;
    if (!window_focused() || !window_size(&width, &height)) return;
    POINT p = {width / 2, height / 2};
    ClipCursor(NULL);
    ClientToScreen(window, &p);
    SetCursorPos(p.x, p.y);
}

static int have_last_position;

static void add_mouse_movement(const RAWMOUSE *mouse) {
    static LONG last_x, last_y;
    LONG x = mouse->lLastX, y = mouse->lLastY;
    lock_state();
    if (mouse->usFlags & MOUSE_MOVE_ABSOLUTE) {
        if (have_last_position) {
            mouse_dx += (x - last_x) * GetSystemMetrics(SM_CXSCREEN) / 65535.0;
            mouse_dy += (y - last_y) * GetSystemMetrics(SM_CYSCREEN) / 65535.0;
        }
        last_x = x;
        last_y = y;
        have_last_position = 1;
    } else {
        mouse_dx += x;
        mouse_dy += y;
    }
    unlock_state();
}

static int is_mod_input(UINT message, WPARAM key) {
    if (message >= WM_LBUTTONDOWN && message <= WM_RBUTTONDBLCLK) return 1;
    if (message == WM_MBUTTONDOWN || message == WM_MBUTTONUP) return 1;
    return (message == WM_KEYDOWN || message == WM_KEYUP) && (key == 'W' || key == 'S' || key == 'R');
}

static LRESULT CALLBACK mod_wndproc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_INPUT) {
        RAWINPUT input;
        UINT size = sizeof input;
        UINT read = GetRawInputData((HRAWINPUT)lparam, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER));
        if (read != (UINT)-1 && input.header.dwType == RIM_TYPEMOUSE) add_mouse_movement(&input.data.mouse);
    } else if (message == WM_KILLFOCUS) {
        ClipCursor(NULL);
        have_last_position = 0;
    } else if (message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT && window_focused()) {
        SetCursor(NULL);
        return TRUE;
    }
    if (is_mod_input(message, wparam)) return 0;
    return CallWindowProcW(original_wndproc, hwnd, message, wparam, lparam);
}

static BOOL CALLBACK match_game_window(HWND hwnd, LPARAM result) {
    DWORD process;
    wchar_t class_name[64];
    GetWindowThreadProcessId(hwnd, &process);
    if (process != GetCurrentProcessId() || !IsWindowVisible(hwnd)) return TRUE;
    if (!GetClassNameW(hwnd, class_name, ARRAY_SIZE(class_name)) || wcscmp(class_name, L"UnrealWindow")) return TRUE;
    *(HWND *)result = hwnd;
    return FALSE;
}

static int hook_window(void) {
    if (window && IsWindow(window)) return 1;
    HWND found = NULL;
    EnumWindows(match_game_window, (LPARAM)&found);
    if (!found) return 0;

    original_wndproc = (WNDPROC)GetWindowLongPtrW(found, GWLP_WNDPROC);
    window = found;
    SetWindowLongPtrW(found, GWLP_WNDPROC, (LONG_PTR)mod_wndproc);
    RECT r;
    GetClientRect(found, &r);
    log_line("hooked window %p client %ldx%ld", (void *)found, r.right, r.bottom);
    return 1;
}

static void register_raw_mouse(void) {
    enum { GENERIC_DESKTOP = 1, MOUSE = 2 };
    RAWINPUTDEVICE devices[16];
    UINT count = ARRAY_SIZE(devices);
    UINT registered = GetRegisteredRawInputDevices(devices, &count, sizeof devices[0]);
    if (registered != (UINT)-1) {
        for (UINT i = 0; i < registered; i++)
            if (devices[i].usUsagePage == GENERIC_DESKTOP && devices[i].usUsage == MOUSE) return;
    }
    RAWINPUTDEVICE mouse = {GENERIC_DESKTOP, MOUSE, 0, window};
    log_line("register raw mouse: %d", RegisterRawInputDevices(&mouse, 1, sizeof mouse));
}

void input_update(void) {
    static DWORD last_check;
    DWORD now = GetTickCount();
    if (now - last_check < 500) return;
    last_check = now;

    if (!hook_window() || !window_focused()) return;
    register_raw_mouse();
    if (state.paused) return;

    RECT r;
    GetClientRect(window, &r);
    MapWindowPoints(window, NULL, (POINT *)&r, 2);
    ClipCursor(&r);
}

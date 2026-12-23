#include "openvr.h"
#include "common.h"
#include "config.h"
#include "display.h"
#include "game.h"
#include "input.h"
#include "language.h"
#include "overlay.h"
#include "player.h"

#define EXPORT __declspec(dllexport)
#define SELF void *self

typedef struct {
    float m[4][4];
} Matrix44;
typedef struct {
    const float *vertices;
    uint32_t triangle_count;
} HiddenAreaMesh;

static Matrix34 *identity(Matrix34 *out) {
    *out = (Matrix34){{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    return out;
}

static void set_error(int *error, int value) {
    if (error) *error = value;
}

static void do_nothing(SELF) {}
static uint8_t return_true(SELF) { return 1; }
static uint8_t return_false(SELF) { return 0; }
static const char *return_name(SELF, int value) { return "wd-courage"; }

static void get_render_size(SELF, uint32_t *width, uint32_t *height) {
    int w, h;
    render_size(&w, &h);
    *width = w;
    *height = h;
}

static Matrix44 *get_projection_matrix(SELF, Matrix44 *out, int eye, float near_z, float far_z) {
    float x, y;
    projection_extent(&x, &y);
    float depth = far_z - near_z;
    *out = (Matrix44){
        {{1 / x, 0, 0, 0}, {0, 1 / y, 0, 0}, {0, 0, -far_z / depth, -far_z * near_z / depth}, {0, 0, -1, 0}}};
    return out;
}

static void get_projection_raw(SELF, int eye, float *left, float *right, float *top, float *bottom) {
    float x, y;
    projection_extent(&x, &y);
    *left = -x;
    *right = x;
    *top = -y;
    *bottom = y;
}

static uint8_t compute_distortion(SELF, int eye, float u, float v, float *out) {
    for (int colour = 0; colour < 3; colour++) {
        out[colour * 2] = u;
        out[colour * 2 + 1] = v;
    }
    return 1;
}

static Matrix34 *get_eye_to_head(SELF, Matrix34 *out, int eye) { return identity(out); }

static uint8_t get_time_since_vsync(SELF, float *seconds, uint64_t *frame) {
    if (seconds) *seconds = 0;
    if (frame) *frame = 0;
    return 1;
}

static int32_t get_d3d9_adapter(SELF) { return 0; }

static void get_dxgi_output(SELF, int32_t *adapter) {
    if (adapter) *adapter = 0;
}

static void get_output_device(SELF, uint64_t *device, int api, void *instance) {
    if (device) *device = 0;
}

static HiddenAreaMesh *get_hidden_area_mesh(SELF, HiddenAreaMesh *out, int eye, int type) {
    enum { HIDDEN_AREA = 0, RIGHT_EYE = 1 };
    static const float everything[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1}, nothing[6] = {0};
    *out = (HiddenAreaMesh){0};
    if (config.mask_right_eye && type == HIDDEN_AREA) {
        out->vertices = eye == RIGHT_EYE ? everything : nothing;
        out->triangle_count = eye == RIGHT_EYE ? 2 : 1;
    }
    return out;
}

enum { CLASS_INVALID = 0, CLASS_HEADSET = 1, CLASS_CONTROLLER = 2, CLASS_TRACKER = 3 };
enum { ROLE_INVALID = 0, ROLE_LEFT_HAND = 1, ROLE_RIGHT_HAND = 2 };

static void get_device_poses(SELF, int origin, float seconds_ahead, DevicePose *poses, uint32_t count) {
    lock_state();
    player_update();
    player_get_poses(poses, count);
    unlock_state();
}

static Matrix34 *get_zero_pose(SELF, Matrix34 *out) { return identity(out); }

static int get_device_class(SELF, uint32_t device) {
    if (device == DEVICE_HEAD) return CLASS_HEADSET;
    if (device == DEVICE_LEFT_HAND || device == DEVICE_RIGHT_HAND) return CLASS_CONTROLLER;
    return device < DEVICE_COUNT ? CLASS_TRACKER : CLASS_INVALID;
}

static uint32_t get_devices_of_class(SELF, int class, uint32_t *devices, uint32_t capacity, uint32_t relative_to) {
    uint32_t count = 0;
    for (uint32_t i = 0; i < DEVICE_COUNT; i++) {
        if (get_device_class(self, i) != class) continue;
        if (devices && count < capacity) devices[count] = i;
        count++;
    }
    return count;
}

static int get_activity_level(SELF, uint32_t device) {
    enum { ACTIVITY_UNKNOWN = -1, ACTIVITY_IN_USE = 1 };
    return device < DEVICE_COUNT ? ACTIVITY_IN_USE : ACTIVITY_UNKNOWN;
}

static void apply_transform(SELF, DevicePose *out, const DevicePose *pose, const Matrix34 *transform) {
    if (out && pose) *out = *pose;
}

static uint32_t get_device_for_role(SELF, int role) {
    if (role == ROLE_LEFT_HAND) return DEVICE_LEFT_HAND;
    if (role == ROLE_RIGHT_HAND) return DEVICE_RIGHT_HAND;
    return 0xffffffffu;
}

static int get_role_of_device(SELF, uint32_t device) {
    if (device == DEVICE_LEFT_HAND) return ROLE_LEFT_HAND;
    if (device == DEVICE_RIGHT_HAND) return ROLE_RIGHT_HAND;
    return ROLE_INVALID;
}

static uint8_t is_device_connected(SELF, uint32_t device) { return device < DEVICE_COUNT; }

enum {
    PROP_TRACKING_SYSTEM = 1000,
    PROP_MODEL_NUMBER = 1001,
    PROP_SERIAL_NUMBER = 1002,
    PROP_RENDER_MODEL = 1003,
    PROP_MANUFACTURER = 1005,
    PROP_BATTERY = 1012,
    PROP_DEVICE_CLASS = 1029,
    PROP_VSYNC_TO_PHOTONS = 2001,
    PROP_REFRESH_RATE = 2002,
    PROP_SUPPORTED_BUTTONS = 3001,
    PROP_AXIS_0_TYPE = 3002,
    PROP_AXIS_1_TYPE = 3003,
    PROP_ROLE_HINT = 3007,
};

enum { ERROR_NONE = 0, ERROR_WRONG_DEVICE = 1, ERROR_VALUE_NOT_PROVIDED = 2, ERROR_BUFFER_TOO_SMALL = 3 };

static uint8_t get_bool_property(SELF, uint32_t device, int property, int *error) {
    set_error(error, device < DEVICE_COUNT ? ERROR_NONE : ERROR_WRONG_DEVICE);
    return 0;
}

static float get_float_property(SELF, uint32_t device, int property, int *error) {
    set_error(error, ERROR_NONE);
    switch (property) {
    case PROP_VSYNC_TO_PHOTONS: return 0.011f;
    case PROP_REFRESH_RATE: return refresh_rate();
    case PROP_BATTERY: return 1;
    default: return 0;
    }
}

static int32_t get_int_property(SELF, uint32_t device, int property, int *error) {
    enum { AXIS_IS_TOUCHPAD = 1, AXIS_IS_TRIGGER = 3 };
    set_error(error, ERROR_NONE);
    switch (property) {
    case PROP_DEVICE_CLASS: return get_device_class(self, device);
    case PROP_AXIS_0_TYPE: return AXIS_IS_TOUCHPAD;
    case PROP_AXIS_1_TYPE: return AXIS_IS_TRIGGER;
    case PROP_ROLE_HINT: return device;
    default: return 0;
    }
}

static uint64_t get_uint64_property(SELF, uint32_t device, int property, int *error) {
    enum { MENU = 1, GRIP = 2, TOUCHPAD = 32, TRIGGER = 33 };
    set_error(error, ERROR_NONE);
    return property == PROP_SUPPORTED_BUTTONS ? 1ull << MENU | 1ull << GRIP | 1ull << TOUCHPAD | 1ull << TRIGGER : 0;
}

static Matrix34 *get_matrix_property(SELF, Matrix34 *out, uint32_t device, int property, int *error) {
    set_error(error, ERROR_NONE);
    return identity(out);
}

static const struct {
    const char *model, *serial, *render_model;
} device_names[DEVICE_COUNT] = {
    [DEVICE_HEAD] = {"Vive MV", "WDC-HMD", "generic_hmd"},
    [DEVICE_LEFT_HAND] = {"Vive Controller MV", "WDC-L", "vr_controller_vive_1_5"},
    [DEVICE_RIGHT_HAND] = {"Vive Controller MV", "WDC-R", "vr_controller_vive_1_5"},
    [DEVICE_LEFT_FOOT] = {"VIVE Tracker Pro MV", "WDC-T1", "vr_controller_vive_1_5"},
    [DEVICE_RIGHT_FOOT] = {"VIVE Tracker Pro MV", "WDC-T2", "vr_controller_vive_1_5"},
};

static const char *string_property(uint32_t device, int property) {
    switch (property) {
    case PROP_TRACKING_SYSTEM: return "lighthouse";
    case PROP_MODEL_NUMBER: return device_names[device].model;
    case PROP_SERIAL_NUMBER: return device_names[device].serial;
    case PROP_RENDER_MODEL: return device_names[device].render_model;
    case PROP_MANUFACTURER: return "HTC";
    default: return "";
    }
}

static uint32_t get_string_property(SELF, uint32_t device, int property, char *out, uint32_t capacity, int *error) {
    if (device >= DEVICE_COUNT) {
        set_error(error, ERROR_VALUE_NOT_PROVIDED);
        if (out && capacity) *out = 0;
        return 0;
    }
    const char *value = string_property(device, property);
    uint32_t size = (uint32_t)strlen(value) + 1;
    if (!out || capacity < size) {
        set_error(error, ERROR_BUFFER_TOO_SMALL);
        return size;
    }
    memcpy(out, value, size);
    set_error(error, ERROR_NONE);
    return size;
}

static uint8_t poll_event(SELF, void *event, uint32_t size) { return 0; }
static uint8_t poll_event_with_pose(SELF, int origin, void *event, uint32_t size, void *pose) { return 0; }

static uint8_t get_controller_state(SELF, uint32_t device, ControllerState *out, uint32_t size) {
    if ((device != DEVICE_LEFT_HAND && device != DEVICE_RIGHT_HAND) || !out) return 0;
    if (device == DEVICE_LEFT_HAND) game_update();
    lock_state();
    player_update();
    memcpy(out, player_controller(device), min(size, sizeof *out));
    unlock_state();
    return 1;
}

static uint8_t get_controller_state_with_pose(SELF, int origin, uint32_t device, ControllerState *out, uint32_t size,
                                              DevicePose *pose) {
    if (!get_controller_state(self, device, out, size)) return 0;
    if (pose) {
        DevicePose poses[DEVICE_COUNT];
        lock_state();
        player_get_poses(poses, DEVICE_COUNT);
        unlock_state();
        *pose = poses[device];
    }
    return 1;
}

static void trigger_haptic_pulse(SELF, uint32_t device, uint32_t axis, unsigned short microseconds) {}

static int tracking_space = 1;
static void set_tracking_space(SELF, int space) { tracking_space = space; }
static int get_tracking_space(SELF) { return tracking_space; }

static void log_frame_rate(void) {
    static int64_t start;
    static int frames;
    int64_t now = clock_now();
    if (!start) start = now;
    frames++;
    double seconds = (double)(now - start) / clock_rate();
    if (seconds < 10) return;
    log_line("%.1f fps", frames / seconds);
    start = now;
    frames = 0;
}

static int wait_get_poses(SELF, DevicePose *render, uint32_t render_count, DevicePose *game, uint32_t game_count) {
    input_update();
    wait_for_next_frame();
    lock_state();
    log_frame_rate();
    player_update();
    player_get_poses(render, render_count);
    player_get_poses(game, game_count);
    unlock_state();
    return 0;
}

static int get_last_poses(SELF, DevicePose *render, uint32_t render_count, DevicePose *game, uint32_t game_count) {
    lock_state();
    player_get_poses(render, render_count);
    player_get_poses(game, game_count);
    unlock_state();
    return 0;
}

static int submit(SELF, int eye, const void *texture, const void *bounds, int flags) {
    enum { TEXTURE_DIRECTX = 0 };
    const struct {
        ID3D11Texture2D *handle;
        int type, colour_space;
    } *t = texture;
    if (t && t->type == TEXTURE_DIRECTX) overlay_hook(t->handle);
    return 0;
}

static float get_frame_time_remaining(SELF) { return 0.005f; }
static uint32_t set_skybox(SELF) { return 0; }

static int get_calibration_state(SELF) { return 1; }

static uint8_t get_play_area_size(SELF, float *x, float *z) {
    *x = *z = 2;
    return 1;
}

static uint8_t get_play_area_rect(SELF, float *corners) {
    static const float rect[12] = {1, 0, 1, -1, 0, 1, -1, 0, -1, 1, 0, -1};
    memcpy(corners, rect, sizeof rect);
    return 1;
}

static void get_bounds_colour(SELF, float *colours, int count, float fade_distance, float *camera_colour) {
    const size_t COLOUR_SIZE = 4 * sizeof(float);
    if (colours) memset(colours, 0, count * COLOUR_SIZE);
    if (camera_colour) memset(camera_colour, 0, COLOUR_SIZE);
}

static void get_window_bounds(SELF, int32_t *x, int32_t *y, uint32_t *width, uint32_t *height) {
    int w, h;
    render_size(&w, &h);
    *x = *y = 0;
    *width = w * 2;
    *height = h;
}

static void get_eye_viewport(SELF, int eye, uint32_t *x, uint32_t *y, uint32_t *width, uint32_t *height) {
    int w, h;
    render_size(&w, &h);
    *x = eye ? w : 0;
    *y = 0;
    *width = w;
    *height = h;
}

static void get_extended_dxgi_output(SELF, int32_t *adapter, int32_t *output) {
    if (adapter) *adapter = 0;
    if (output) *output = 0;
}

enum { SLOT_COUNT = 60 };

// clang-format off
#define FOR_TEN(M, t, tens) \
    M(t, tens##0) M(t, tens##1) M(t, tens##2) M(t, tens##3) M(t, tens##4) \
    M(t, tens##5) M(t, tens##6) M(t, tens##7) M(t, tens##8) M(t, tens##9)
#define FOR_EACH_SLOT(M, t) \
    FOR_TEN(M, t, ) FOR_TEN(M, t, 1) FOR_TEN(M, t, 2) FOR_TEN(M, t, 3) FOR_TEN(M, t, 4) FOR_TEN(M, t, 5)
// clang-format on

static uint64_t log_missing(const char *interface_name, int slot, uint8_t *logged) {
    if (!*logged) log_line("unimplemented %s slot %d", interface_name, slot);
    *logged = 1;
    return 0;
}

#define MISSING(table, slot)                                                                                           \
    static uint64_t missing_##table##_##slot(void) {                                                                   \
        static uint8_t logged;                                                                                         \
        return log_missing(#table, slot, &logged);                                                                     \
    }
#define MISSING_NAME(table, slot) (void *)missing_##table##_##slot,

FOR_EACH_SLOT(MISSING, system)
FOR_EACH_SLOT(MISSING, compositor)
FOR_EACH_SLOT(MISSING, chaperone)
FOR_EACH_SLOT(MISSING, other)

static void *system_methods[SLOT_COUNT] = {FOR_EACH_SLOT(MISSING_NAME, system)};
static void *compositor_methods[SLOT_COUNT] = {FOR_EACH_SLOT(MISSING_NAME, compositor)};
static void *chaperone_methods[SLOT_COUNT] = {FOR_EACH_SLOT(MISSING_NAME, chaperone)};
static void *other_methods[SLOT_COUNT] = {FOR_EACH_SLOT(MISSING_NAME, other)};
static void *extended_display_methods[] = {get_window_bounds, get_eye_viewport, get_extended_dxgi_output};

static void implement(void **table, void *const *methods, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (methods[i]) table[i] = methods[i];
}

void openvr_init(void) {
    // clang-format off
    static void *const system[] = {
        [0] = get_render_size,
        [1] = get_projection_matrix,
        [2] = get_projection_raw,
        [3] = compute_distortion,
        [4] = get_eye_to_head,
        [5] = get_time_since_vsync,
        [6] = get_d3d9_adapter,
        [7] = get_dxgi_output,
        [8] = get_output_device,
        [9] = return_false,
        [10] = return_false,
        [11] = get_device_poses,
        [12] = do_nothing,
        [13] = get_zero_pose,
        [14] = get_zero_pose,
        [15] = get_devices_of_class,
        [16] = get_activity_level,
        [17] = apply_transform,
        [18] = get_device_for_role,
        [19] = get_role_of_device,
        [20] = get_device_class,
        [21] = is_device_connected,
        [22] = get_bool_property,
        [23] = get_float_property,
        [24] = get_int_property,
        [25] = get_uint64_property,
        [26] = get_matrix_property,
        [27] = get_string_property,
        [28] = return_name,
        [29] = poll_event,
        [30] = poll_event_with_pose,
        [31] = return_name,
        [32] = get_hidden_area_mesh,
        [33] = get_controller_state,
        [34] = get_controller_state_with_pose,
        [35] = trigger_haptic_pulse,
        [36] = return_name,
        [37] = return_name,
        [38] = return_true,
        [39] = do_nothing,
        [40] = return_false,
    };
    static void *const compositor[] = {
        [0] = set_tracking_space,
        [1] = get_tracking_space,
        [2] = wait_get_poses,
        [3] = get_last_poses,
        [5] = submit,
        [6] = do_nothing,
        [7] = do_nothing,
        [8] = return_false,
        [10] = get_frame_time_remaining,
        [12] = do_nothing,
        [14] = do_nothing,
        [16] = set_skybox,
        [17] = do_nothing,
        [24] = return_true,
        [29] = return_false,
    };
    static void *const chaperone[] = {
        [0] = get_calibration_state,
        [1] = get_play_area_size,
        [2] = get_play_area_rect,
        [3] = do_nothing,
        [4] = do_nothing,
        [5] = get_bounds_colour,
        [6] = return_false,
        [7] = do_nothing,
    };
    // clang-format on
    implement(system_methods, system, ARRAY_SIZE(system));
    implement(compositor_methods, compositor, ARRAY_SIZE(compositor));
    implement(chaperone_methods, chaperone, ARRAY_SIZE(chaperone));
}

EXPORT uint32_t VR_InitInternal(int *error, int application_type) {
    enum { APPLICATION_SCENE = 1 };
    int is_game = application_type == APPLICATION_SCENE;
    log_line("wd-courage, VR_InitInternal type %d", application_type);
    set_error(error, 0);
#ifdef DEBUG
    if (!is_game && config.no_probe) return 1;
    if (is_game) Sleep(config.startup_delay);
#endif

    unreal_init();
    language_pin_text();
    if (unreal_known_version()) window_mode_at_start();
    if (is_game) language_init();
    return 1;
}

EXPORT uint32_t VR_InitInternal2(int *error, int application_type, const char *startup_info) {
    return VR_InitInternal(error, application_type);
}

EXPORT void VR_ShutdownInternal(void) {
    log_line("shutdown");
    ClipCursor(NULL);
}

EXPORT uint8_t VR_IsHmdPresent(void) { return 1; }
EXPORT uint8_t VR_IsRuntimeInstalled(void) { return 1; }
EXPORT const char *VR_RuntimePath(void) { return "C:\\"; }
EXPORT uint32_t VR_GetInitToken(void) { return 1; }
EXPORT const char *VR_GetVRInitErrorAsSymbol(int error) { return error ? "VRInitError" : "VRInitError_None"; }
EXPORT const char *VR_GetVRInitErrorAsEnglishDescription(int error) { return error ? "error" : "No Error"; }
EXPORT const char *VR_GetStringForHmdError(int error) { return VR_GetVRInitErrorAsEnglishDescription(error); }
EXPORT uint8_t VR_IsInterfaceVersionValid(const char *version) { return version && !strncmp(version, "IVR", 3); }

EXPORT void *VR_GetGenericInterface(const char *version, int *error) {
    enum { ERROR_INTERFACE_NOT_FOUND = 105 };
    static const struct {
        const char *version;
        void **methods;
    } interfaces[] = {
        {"IVRSystem_017", system_methods},       {"IVRCompositor_021", compositor_methods},
        {"IVRChaperone_003", chaperone_methods}, {"IVRExtendedDisplay_001", extended_display_methods},
        {"IVROverlay", other_methods},           {"IVRRenderModels", other_methods},
        {"IVRSettings", other_methods},
    };
    for (size_t i = 0; i < ARRAY_SIZE(interfaces); i++) {
        if (strncmp(version, interfaces[i].version, strlen(interfaces[i].version))) continue;
        set_error(error, 0);
        return (void *)&interfaces[i].methods;
    }
    log_line("unknown interface %s", version);
    set_error(error, ERROR_INTERFACE_NOT_FOUND);
    return NULL;
}

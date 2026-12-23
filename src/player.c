#include "player.h"
#include "config.h"
#include "display.h"
#include "input.h"
#include "state.h"

_Static_assert(sizeof(DevicePose) == 80, "TrackedDevicePose_t layout");
_Static_assert(sizeof(ControllerState) == 64, "VRControllerState_t layout");

static float yaw, pitch, height, lean;
static float pitch_before_pause;
static float watch_raised, list_raised;
static int running;

static Matrix34 device_matrix[DEVICE_COUNT];
static ControllerState controllers[2];

void player_look_level(void) {
    lock_state();
    pitch = pitch_before_pause = 0;
    unlock_state();
}

void player_turn(float angle) {
    lock_state();
    yaw = remainderf(yaw + angle, TWO_PI);
    unlock_state();
}

float player_watch_raised(void) { return watch_raised; }
float player_list_raised(void) { return list_raised; }
int player_is_running(void) { return running; }

static float approach(float value, float target, float k) { return value + (target - value) * fminf(k, 1); }

static float raise(float value, int up, float step) { return clampf(up ? value + step : value - step, 0, 1); }
static float ease(float k) { return k * k * (3 - 2 * k); }

typedef struct {
    Vec3 position, direction, up;
} HandPose;

static void raise_watch(HandPose *hand, Vec3 head, const Axes *view, float k) {
    Vec3 dial = offset(head, view, 0, -0.015f, 0.27f);
    Axes watch = {.right = view->right, .forward = normalise(add_scaled(view->up, view->forward, 0.12f))};
    watch.up = cross(watch.forward, watch.right);
    Vec3 raised = offset(dial, &watch, 0.209f, 0.032f, 0.015f);

    float turn = k * HALF_PI, roll = 2 * turn;
    Vec3 zero = {0};
    Vec3 direction = normalise(add_scaled(add_scaled(zero, hand->direction, cosf(turn)), view->right, sinf(turn)));
    Vec3 side = normalise(cross(direction, add_scaled(view->up, view->forward, 0.12f * k)));
    Vec3 up = cross(side, direction);

    hand->position = lerp(hand->position, raised, k);
    hand->direction = direction;
    hand->up = add_scaled(add_scaled(zero, up, cosf(roll)), side, sinf(roll));
}

static void raise_list(HandPose *hand, Vec3 head, const Axes *view, float k) {
    float extent_x, extent_y;
    view_extent(&extent_x, &extent_y);
    float distance = fmaxf(0.40f, 0.195f / extent_y);
    Vec3 centre = offset(head, view, 0, -0.02f - 0.45f * (1 - k), distance);

    Axes board = {.right = view->right, .up = normalise(add_scaled(view->up, view->forward, 0.2f))};
    board.forward = cross(board.right, board.up);

    Vec3 zero = {0};
    Axes grip = {
        .right = offset(zero, &board, 0.975f, 0.204f, -0.089f),
        .up = offset(zero, &board, 0.014f, 0.345f, 0.938f),
        .forward = offset(zero, &board, -0.223f, 0.916f, -0.334f),
    };
    hand->position = offset(centre, &grip, 0.116f, -0.083f, -0.018f);
    hand->direction = grip.forward;
    hand->up = grip.up;
}

static Vec3 mouse_direction(const Axes *view) {
    int width, height;
    POINT p;
    if (!window_size(&width, &height) || !mouse_position(&p)) return view->forward;
    float extent_x, extent_y;
    view_extent(&extent_x, &extent_y);
    Vec3 zero = {0};
    return normalise(offset(zero, view, (2.f * p.x / width - 1) * extent_x, (1 - 2.f * p.y / height) * extent_y, 1));
}

static void point_at_menu(HandPose *hand, Vec3 head, const Axes *view) {
    Axes pointer = {.forward = mouse_direction(view)};
    pointer.right = normalise(cross(pointer.forward, view->up));
    pointer.up = cross(pointer.right, pointer.forward);
    hand->position = offset(head, &pointer, -0.0087f, -0.03f, 0.257f);
    hand->direction = pointer.forward;
    hand->up = view->up;
}

static void place_hand(int device, const HandPose *hand) {
    Axes axes = {.forward = hand->direction, .right = normalise(cross(hand->direction, hand->up))};
    axes.up = cross(axes.right, axes.forward);
    device_matrix[device] = pose_matrix(&axes, hand->position);
}

static void update_hands(Vec3 head, const Axes *view) {
    float target = state.target, distance = (target > 0 ? target - 0.045f : 0.40f) + 0.095f;
    Vec3 on_target = offset(head, view, 0, 0, distance);
    Vec3 left_rest = offset(head, view, -0.14f, -0.30f, 0.08f);

    HandPose left = {left_rest, direction(left_rest, offset(head, view, 0, 0, 4)), view->up};
    HandPose right = {on_target, view->forward, view->up};

    if (state.aim_with_left) {
        left.position = on_target;
        left.direction = view->forward;
        right.position = offset(head, view, 0.20f, -0.35f, 0.08f);
    }
    if (list_raised > 0) {
        float k = ease(list_raised);
        raise_list(&right, head, view, k);
        Vec3 to_list = direction(left_rest, offset(head, view, 0, 0, 0.40f));
        left.direction = normalise(lerp(left.direction, to_list, 0.45f * k));
    }
    if (watch_raised > 0) raise_watch(&left, head, view, ease(watch_raised));
    if (state.paused) point_at_menu(&left, head, view);

    place_hand(DEVICE_LEFT_HAND, &left);
    place_hand(DEVICE_RIGHT_HAND, &right);
}

static void update_feet(Vec3 head, float walk_yaw) {
    Axes feet = {
        .right = vec(cosf(walk_yaw), 0, -sinf(walk_yaw)),
        .up = vec(0, 1, 0),
        .forward = vec(-sinf(walk_yaw), 0, -cosf(walk_yaw)),
    };
    Vec3 floor = vec(head.x, 0.08f, head.z);
    device_matrix[DEVICE_LEFT_FOOT] = pose_matrix(&feet, offset(floor, &feet, -0.1f, 0, 0));
    device_matrix[DEVICE_RIGHT_FOOT] = pose_matrix(&feet, offset(floor, &feet, 0.1f, 0, 0));
}

enum { BUTTON_MENU = 1, BUTTON_TOUCHPAD = 32, BUTTON_TRIGGER = 33 };
enum { AXIS_TOUCHPAD = 0, AXIS_TRIGGER = 1 };

static void press(ControllerState *controller, int button) { controller->pressed |= 1ull << button; }

static void pull_trigger(ControllerState *controller) {
    press(controller, BUTTON_TRIGGER);
    controller->axis[AXIS_TRIGGER].x = 1;
}

static void press_touchpad(ControllerState *controller, float y) {
    press(controller, BUTTON_TOUCHPAD);
    controller->axis[AXIS_TOUCHPAD].y = y;
}

static void update_buttons(int walking, int show_list) {
    ControllerState next[2];
    memset(next, 0, sizeof next);
    ControllerState *left = &next[0], *right = &next[1];

    if (window_focused()) {
        if (state.trigger_left) pull_trigger(left);
        if (state.trigger_right) pull_trigger(right);
        if (walking) press_touchpad(left, 1);
        if (show_list) press_touchpad(right, -1);
        if (key_down(VK_ESCAPE) || key_down(VK_TAB)) press(left, BUTTON_MENU);
    }

    for (int i = 0; i < 2; i++) {
        next[i].touched = next[i].pressed;
        next[i].packet = controllers[i].packet;
        if (!memcmp(&next[i], &controllers[i], sizeof next[i])) continue;
        next[i].packet++;
        controllers[i] = next[i];
    }
}

static float time_step(void) {
    static int64_t last;
    int64_t now = clock_now();
    float elapsed = last ? (float)((double)(now - last) / clock_rate()) : 0.002f;
    if (elapsed < 0.002f) return 0;
    last = now;
    return fminf(elapsed, 0.1f);
}

static void update_view_angles(float dt) {
    float dx, dy;
    take_mouse_movement(&dx, &dy);
    if (!window_focused()) dx = dy = 0;

    static int was_paused;
    if (state.paused != was_paused) {
        was_paused = state.paused;
        if (was_paused) {
            pitch_before_pause = pitch;
            centre_mouse();
        } else {
            pitch = pitch_before_pause;
        }
    }

    if (state.at_title) {
        pitch = pitch_before_pause = 0;
    } else if (state.paused) {
        pitch = approach(pitch, 0, dt * 14);
    } else {
        float turn = config.sensitivity * DEG_TO_RAD;
        yaw = remainderf(yaw - dx * turn, TWO_PI);
        pitch = clampf(pitch + (config.invert_y ? dy : -dy) * turn, -1.5f, 1.5f);
    }
}

void player_update(void) {
    float dt = time_step();
    if (!dt) return;
    update_view_angles(dt);

    int in_control = window_focused() && !state.paused && !state.at_title;
    int show_watch = in_control && state.test_running && (key_down('T') || key_down(VK_RBUTTON));
    int show_list = in_control && state.has_list && key_down('R');
    int side = in_control ? key_down('D') - key_down('A') : 0;
    int ahead = in_control ? key_down('W') - key_down('S') : 0;
    int walking = side || ahead;
    running = walking && key_down(VK_SHIFT);

    if (!height) height = config.stand_height;
    height = approach(height, in_control && key_down(VK_CONTROL) ? config.crouch_height : config.stand_height, dt * 8);
    lean = approach(lean, in_control ? (key_down('E') - key_down('Q')) * config.lean_distance : 0, dt * 8);

#ifdef DEBUG
    dt /= config.slow_hands;
#endif
    list_raised = state.has_list ? raise(list_raised, show_list, dt * 4) : 0;
    watch_raised = raise(watch_raised, show_watch, dt * 3.5f);

    Axes view = {
        .right = vec(cosf(yaw), 0, -sinf(yaw)),
        .forward = vec(-sinf(yaw) * cosf(pitch), sinf(pitch), -cosf(yaw) * cosf(pitch)),
    };
    view.up = cross(view.right, view.forward);
    Vec3 head = offset(vec(0, height, 0), &view, lean, 0, 0);

    device_matrix[DEVICE_HEAD] = pose_matrix(&view, head);
    update_hands(head, &view);
    update_feet(head, yaw + (walking ? atan2f(-side, ahead) : 0));
    update_buttons(walking, show_list || list_raised > 0.1f);
}

void player_get_poses(DevicePose *poses, uint32_t count) {
    enum { TRACKING_OK = 200 };
    if (!poses) return;
    memset(poses, 0, count * sizeof *poses);
    for (uint32_t i = 0; i < count && i < DEVICE_COUNT; i++) {
        poses[i].matrix = device_matrix[i];
        poses[i].tracking_result = TRACKING_OK;
        poses[i].is_valid = poses[i].is_connected = 1;
    }
}

const ControllerState *player_controller(int device) { return &controllers[device - DEVICE_LEFT_HAND]; }

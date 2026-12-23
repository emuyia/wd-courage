#pragma once
#include "common.h"
#include "vec.h"

enum { DEVICE_HEAD, DEVICE_LEFT_HAND, DEVICE_RIGHT_HAND, DEVICE_LEFT_FOOT, DEVICE_RIGHT_FOOT, DEVICE_COUNT };

typedef struct {
    Matrix34 matrix;
    float velocity[3], angular_velocity[3];
    int32_t tracking_result;
    uint8_t is_valid, is_connected;
} DevicePose;

typedef struct {
    uint32_t packet;
    uint64_t pressed, touched;
    struct {
        float x, y;
    } axis[5];
} ControllerState;

void player_update(void);
void player_get_poses(DevicePose *poses, uint32_t count);
const ControllerState *player_controller(int device);

void player_look_level(void);
void player_turn(float angle);

float player_watch_raised(void);
float player_list_raised(void);
int player_is_running(void);

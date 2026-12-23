#pragma once

typedef struct {
    int paused;
    int playing;
    int at_title;
    int test_running;
    int has_list;
    int left_hand_full;
    int aim_with_left;
    float target;
    int trigger_left, trigger_right;
} GameState;

extern volatile GameState state;

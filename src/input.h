#pragma once
#include "common.h"

void input_update(void);

HWND game_window(void);
int window_focused(void);
int window_size(int *width, int *height);

int key_down(int virtual_key);

void take_mouse_movement(float *dx, float *dy);
int mouse_position(POINT *point);
void centre_mouse(void);

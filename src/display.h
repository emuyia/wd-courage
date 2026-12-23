#pragma once

void render_size(int *width, int *height);

void projection_extent(float *x, float *y);
void view_extent(float *x, float *y);

float refresh_rate(void);
void wait_for_next_frame(void);

void window_mode_at_start(void);
void window_mode_update(void);

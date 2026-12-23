#pragma once
#include "unreal.h"

typedef struct {
    Object world, pawn, left_hand, right_hand, camera, game_instance;
    Object interaction_class;
    int frame;
} Scene;

extern Scene scene;

enum { STAGE_TITLE = 0, STAGE_TEST = 3 };
enum { MAP_STORAGE_ROOM = 2 };

void game_update(void);

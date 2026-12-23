#pragma once
#include "common.h"
#include <d3d11.h>

enum { POINTER_NONE, POINTER_DOT, POINTER_RING, POINTER_MOUSE };

void overlay_hook(ID3D11Texture2D *texture);

void overlay_set_pointer(int pointer);
void overlay_set_subtitle(const wchar_t *text);

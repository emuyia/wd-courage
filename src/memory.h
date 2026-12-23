#pragma once
#include <stddef.h>

int patch_memory(void *address, const void *expected, size_t expected_size, const void *patch, size_t patch_size);

void *replace_method(void **slot, void *method);

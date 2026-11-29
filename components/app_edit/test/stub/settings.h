#pragma once
#include <stdint.h>
int32_t settings_get(const char *key, int32_t def);
void settings_set(const char *key, int32_t value);

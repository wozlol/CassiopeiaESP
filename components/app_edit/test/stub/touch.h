#pragma once
#include <stdint.h>
typedef enum { TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP } touch_type_t;
typedef struct { touch_type_t type; int16_t x, y; } touch_event_t;

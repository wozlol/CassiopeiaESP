#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct { int seconds; bool paused; int64_t next_us; } app_slideshow_t;
static inline void app_slideshow_start(app_slideshow_t *s, int seconds, int64_t now) {
    if (seconds < 1) seconds = 1;
    if (seconds > 86400) seconds = 86400;
    s->seconds = seconds; s->paused = false;
    s->next_us = now + (int64_t)seconds * 1000000;
}
static inline bool app_slideshow_pause(app_slideshow_t *s, int64_t now) {
    if (!s->seconds) return false;
    s->paused = !s->paused;
    if (!s->paused) s->next_us = now + (int64_t)s->seconds * 1000000;
    return true;
}
static inline bool app_slideshow_due(const app_slideshow_t *s, int64_t now) {
    return s->seconds > 0 && !s->paused && now >= s->next_us;
}

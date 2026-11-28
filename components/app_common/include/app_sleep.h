#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
// Sleep after a while of no keys and no touch. The setting is a step, and each step is a number of minutes, step 0 is never.
#define APP_SLEEP_STEPS 8
int app_sleep_minutes(int step);
bool app_on_usb_power(void);   // a computer on the USB port is certain, a wall charger is only a guess from the battery voltage rising
// Starts the watcher. When the idle time of the setting has gone by, and the handheld is not on USB power with that switch on, it sends the Off key
// into the key queue, so whatever program is running goes to sleep the way it does when Off is pressed.
void app_idle_start(QueueHandle_t keys, const char *setting_key, int default_step);
// Anything that keeps the screen or the speaker busy without keys, like a sound playing or a slide show, calls this now and then.
void app_activity(void);

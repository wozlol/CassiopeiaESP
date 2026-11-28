#include "a11_keys.h"
#include "app_sleep.h"
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"
#include "status_led.h"
#include "touch.h"

static const int MINUTES[APP_SLEEP_STEPS] = {0, 1, 2, 5, 10, 15, 30, 60};
int app_sleep_minutes(int step) { return step >= 0 && step < APP_SLEEP_STEPS ? MINUTES[step] : 0; }

bool app_on_usb_power(void) {
    int mv, pct;
    return usb_serial_jtag_is_connected() || status_led_charging() || !status_led_battery(&mv, &pct);
}

static volatile int64_t activity_us;
void app_activity(void) { activity_us = esp_timer_get_time(); }

static QueueHandle_t keys_q;
static const char *step_key;
static int step_default;
static void idle_task(void *arg) {
    uint32_t last_k = a11_keys_event_count(), last_t = touch_event_count();
    int64_t last_act = esp_timer_get_time(), last_pulse = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        int64_t now = esp_timer_get_time();
        uint32_t k = a11_keys_event_count(), t = touch_event_count();
        if (k != last_k || t != last_t || activity_us != last_pulse) { last_k = k; last_t = t; last_pulse = activity_us; last_act = now; continue; }
        int mins = app_sleep_minutes(settings_get(step_key, step_default));
        if (!mins || now - last_act < mins * 60000000LL) continue;
        if (settings_get("nosleepusb", 1) && app_on_usb_power()) continue;
        a11_event_t ev = {.code = A11_KEY_OFF, .down = true};
        xQueueSend(keys_q, &ev, 0);   // the same as pressing Off
        last_act = now;
    }
}
void app_idle_start(QueueHandle_t keys, const char *setting_key, int default_step) {
    keys_q = keys; step_key = setting_key; step_default = default_step;
    xTaskCreate(idle_task, "idle", 3072, NULL, 2, NULL);
}

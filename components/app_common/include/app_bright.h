// The brightness button, the same in every program. It steps through six levels and one more step below the dimmest where the screen backlight is off
// and the status LED stays at its dimmest level. The off step is not saved, a restart comes back at the saved level.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define APP_BRIGHT_N 6
int app_bright_percent(int idx);                   // the screen percent of a level 0 to 5
void app_bright_apply(int idx);                    // shows level idx, the LED follows, and keeps it as the saved level
void app_bright_button(int *idx, bool dimmer);     // one press: brighter, or dimmer with dimmer set. Loops round through the backlight off step
bool app_bright_dark(void);                        // true while the backlight is off
// With the backlight off the first key only turns it on again at the dimmest level. True when the key was used for that and must not be handled further.
// The brightness button, On and Off are never used up here.
bool app_bright_wake(int *idx, uint16_t code);

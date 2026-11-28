#pragma once
#include <stdbool.h>
#include <stddef.h>
// The camera shortcut. Hold Ctrl and press On, from whichever program the handheld was turned off in, and it starts in the Library with the
// Camera Folder of the card open as thumbnails.
#define CAMERA_FOLDER_DEFAULT "/DCIM/100CANON"   // a place on the card, the name of the card itself is not part of it
bool app_camera_wake(void);             // woken from Off by On with Ctrl held and nothing else. Call it after a11_keys_start.
void app_camera_request(void);          // leaves a note and restarts into the Library. It comes back only when no Library is installed.
bool app_camera_take_request(void);     // true once, in the Library, after a note was left
void app_camera_folder(char *out, size_t cap);   // the Camera Folder, from the setting or the default
void app_camera_set_folder(const char *path);

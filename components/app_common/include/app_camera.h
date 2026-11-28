#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// The camera shortcut. Hold Ctrl and press On, from whichever program the handheld was turned off in, and it starts in the Library with the
// Camera Folder of the card open as thumbnails.
#define CAMERA_FOLDER_DEFAULT "/DCIM/100CANON"   // a place on the card, the name of the card itself is not part of it
bool app_camera_wake(void);             // woken from Off by On with Ctrl held and nothing else. Call it after a11_keys_start.
void app_camera_request(void);          // leaves a note and restarts into the Library. It comes back only when no Library is installed.
bool app_camera_take_request(void);     // true once, in the Library, after a note was left
void app_camera_folder(char *out, size_t cap);   // the Camera Folder, from the setting or the default
void app_camera_set_folder(const char *path);
// Where the person was in the Camera Folder, so the next On comes back to the same picture. file is the picture that was selected, NULL when the person
// was somewhere else. sleeping: Off was pressed there, so the next start by the On key returns to it.
void app_camera_remember(const char *file, const char *folder, uint32_t card, bool sleeping);
bool app_camera_resume(void);   // true once, when this start is the On key after Off in the Camera Folder
bool app_camera_last(char *file, size_t cap, const char *folder, uint32_t card);   // the picture last looked at in that folder on that card

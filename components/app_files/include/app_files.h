#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "app_exit.h"
// File manager for the SD card. Browse, delete, cut and paste (move), new folder. Runs until the person leaves it.
app_exit_t files_app(QueueHandle_t keys, QueueHandle_t touch);
// A program can hand the file manager a way to open sound files. It is given the full path and returns when the person is done with it.
void files_set_sound_handler(void (*handler)(const char *path));
// A text, Markdown or HTML file the person opened. The file manager returns, and this gives the path once so the reader can show it. NULL when there is none.
const char *files_take_doc(void);
// The next run of the file manager opens this folder (a full path on the card), as thumbnails when asked, with that picture selected. Used once.
void files_open_at(const char *dir, bool thumbs, const char *select);   // select: the name of the picture to start on, or NULL
void files_open_vault(void);   // the next run of the file manager starts at the password of the vault
void files_set_receive_handler(const char *(*handler)(bool on));   // only in the program that has Wi-Fi: starts or stops receiving, returns the address to open
void files_set_menu_handler(app_exit_t (*handler)(void));   // GUI on its own runs this, it shows the GUI menu and returns APP_NONE or where to go

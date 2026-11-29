#pragma once
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "app_exit.h"
// Runs the reference reader on the screen until the person leaves it. Keys and touch come from the two queues.
app_exit_t reader_app(QueueHandle_t keys, QueueHandle_t touch);
// When set, the top of the library list has a Files row under Search. The handler runs the file manager and returns when the person leaves it.
void reader_set_files_handler(const char *(*handler)(void));   // returns the path of a document to show, or NULL
// A row under Files for the Camera Folder. text() writes what the row says, open() makes the file manager start in that folder.
void reader_set_camera_row(void (*text)(char *out, size_t cap), void (*open)(void));
// A row for Share hearts. open() is called when it is chosen, it hands over to the program that has Wi-Fi.
void reader_set_share_row(void (*open)(void));
void reader_start_camera(void);   // the next run of the reader begins in the Camera Folder
void reader_set_vault_handler(void (*handler)(void));
app_exit_t reader_menu_modal(QueueHandle_t keys, QueueHandle_t touch);   // runs just the GUI menu, for the file manager

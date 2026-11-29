// Screen link without a bus hold, see queued_io.c.
#pragma once
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
esp_err_t a11_queued_io_new(spi_host_device_t host, int cs, int dc, int pclk_hz, esp_lcd_panel_io_color_trans_done_cb_t done_cb, void *ctx, esp_lcd_panel_io_handle_t *out);

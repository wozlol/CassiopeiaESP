// Screen link that sends everything through the SPI queue and never holds the bus.
// The stock esp_lcd SPI link takes the bus for each send. A program that repaints the whole screen all the time (Asciiroids III)
// lost the SPI interrupt after a while and the screen task waited forever, the SPI registers showed the transfer finished and
// its interrupt pending but never served. This is the method of Espressif's own spi_master lcd example, one queue, no bus hold.
// Only used when the program is built with A11_DISPLAY_QUEUED_IO, see display_init().
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_io_interface.h"
#include "esp_log.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"
#include "queued_io.h"

#define POOL 4
#define LVL_DATA 1u
#define LVL_LAST 2u   // the last piece of a color send, its completion calls the done callback

typedef struct {
    esp_lcd_panel_io_t base;
    spi_device_handle_t dev;
    int dc;
    size_t max_bytes;
    esp_lcd_panel_io_color_trans_done_cb_t done_cb;
    void *ctx;
    int inflight;
    spi_transaction_t pool[POOL];
} qio_t;

// The transaction's user field holds the io and the flags in two words, kept in a small side table per pool slot.
typedef struct { qio_t *io; uint32_t flags; } side_t;
static side_t side[POOL + 1];

IRAM_ATTR static void dc_cb(spi_transaction_t *t) {
    side_t *s = (side_t *)t->user;
    gpio_ll_set_level(&GPIO, s->io->dc, (s->flags & LVL_DATA) ? 1 : 0);
}

static void post_cb(spi_transaction_t *t) {
    side_t *s = (side_t *)t->user;
    if ((s->flags & LVL_LAST) && s->io->done_cb) s->io->done_cb(&s->io->base, NULL, s->io->ctx);
}

static esp_err_t drain(qio_t *q) {
    while (q->inflight > 0) {
        spi_transaction_t *r;
        esp_err_t e = spi_device_get_trans_result(q->dev, &r, portMAX_DELAY);
        if (e != ESP_OK) return e;
        q->inflight--;
    }
    return ESP_OK;
}

// One small piece sent and waited for. The pool is idle here, slot POOL is the spare used for these.
static esp_err_t send_small(qio_t *q, uint32_t flags, const void *data, size_t n, uint32_t spi_flags) {
    spi_transaction_t t;
    memset(&t, 0, sizeof t);
    side[POOL].io = q;
    side[POOL].flags = flags;
    t.user = &side[POOL];
    t.length = n * 8;
    t.flags = spi_flags;
    if (n <= 4) { t.flags |= SPI_TRANS_USE_TXDATA; memcpy(t.tx_data, data, n); }
    else t.tx_buffer = data;
    esp_err_t e = spi_device_queue_trans(q->dev, &t, portMAX_DELAY);
    if (e != ESP_OK) return e;
    spi_transaction_t *r;
    return spi_device_get_trans_result(q->dev, &r, portMAX_DELAY);
}

static esp_err_t tx_cmd(qio_t *q, int cmd, bool more) {
    uint8_t c = (uint8_t)cmd;
    (void)more;   // chip select is not held between pieces, IDF 6 refuses a held select unless the bus was acquired, and the panel goes by the DC line
    return send_small(q, 0, &c, 1, 0);
}

static esp_err_t qio_tx_param(esp_lcd_panel_io_t *io, int cmd, const void *param, size_t size) {
    qio_t *q = (qio_t *)io;
    esp_err_t e = drain(q);
    if (e != ESP_OK) return e;
    if (cmd >= 0) { e = tx_cmd(q, cmd, size > 0); if (e != ESP_OK) return e; }
    if (size > 0) e = send_small(q, LVL_DATA, param, size, 0);
    return e;
}

static esp_err_t qio_tx_color(esp_lcd_panel_io_t *io, int cmd, const void *color, size_t size) {
    qio_t *q = (qio_t *)io;
    esp_err_t e = drain(q);
    if (e != ESP_OK) return e;
    if (cmd >= 0) { e = tx_cmd(q, cmd, size > 0); if (e != ESP_OK) return e; }
    static int next;
    while (size > 0) {
        size_t chunk = size > q->max_bytes ? q->max_bytes : size;
        bool last = chunk == size;
        if (q->inflight >= POOL) {   // pool used up, recycle one
            spi_transaction_t *r;
            e = spi_device_get_trans_result(q->dev, &r, portMAX_DELAY);
            if (e != ESP_OK) return e;
            q->inflight--;
        }
        // the queue is first in first out, so the slot after the newest one is the oldest and it is finished by now
        int idx = next;
        next = (next + 1) % POOL;
        spi_transaction_t *t = &q->pool[idx];
        memset(t, 0, sizeof *t);
        side[idx].io = q;
        side[idx].flags = LVL_DATA | (last ? LVL_LAST : 0);
        t->user = &side[idx];
        t->length = chunk * 8;
        t->tx_buffer = color;
        e = spi_device_queue_trans(q->dev, t, portMAX_DELAY);
        if (e != ESP_OK) return e;
        q->inflight++;
        color = (const uint8_t *)color + chunk;
        size -= chunk;
    }
    return ESP_OK;
}

static esp_err_t qio_rx_param(esp_lcd_panel_io_t *io, int cmd, void *param, size_t size) { return ESP_ERR_NOT_SUPPORTED; }
static esp_err_t qio_register(esp_lcd_panel_io_t *io, const esp_lcd_panel_io_callbacks_t *cbs, void *ctx) {
    qio_t *q = (qio_t *)io;
    q->done_cb = cbs->on_color_trans_done;
    q->ctx = ctx;
    return ESP_OK;
}
static esp_err_t qio_del(esp_lcd_panel_io_t *io) {
    qio_t *q = (qio_t *)io;
    drain(q);
    spi_bus_remove_device(q->dev);
    free(q);
    return ESP_OK;
}

esp_err_t a11_queued_io_new(spi_host_device_t host, int cs, int dc, int pclk_hz, esp_lcd_panel_io_color_trans_done_cb_t done_cb, void *ctx, esp_lcd_panel_io_handle_t *out) {
    qio_t *q = calloc(1, sizeof *q);
    if (!q) return ESP_ERR_NO_MEM;
    spi_device_interface_config_t dev = {
        .clock_speed_hz = pclk_hz,
        .mode = 0,
        .spics_io_num = cs,
        .queue_size = POOL + 1,
        .flags = SPI_DEVICE_HALFDUPLEX,
        .pre_cb = dc_cb,
        .post_cb = post_cb,
    };
    esp_err_t e = spi_bus_add_device(host, &dev, &q->dev);
    if (e != ESP_OK) { free(q); return e; }
    size_t mx = 0;
    spi_bus_get_max_transaction_len(host, &mx);
    q->max_bytes = mx ? mx : 4092;
    q->dc = dc;
    q->done_cb = done_cb;
    q->ctx = ctx;
    gpio_set_level(dc, 0);
    gpio_output_enable(dc);
    q->base.rx_param = qio_rx_param;
    q->base.tx_param = qio_tx_param;
    q->base.tx_color = qio_tx_color;
    q->base.del = qio_del;
    q->base.register_event_callbacks = qio_register;
    *out = &q->base;
    return ESP_OK;
}

/*
 * SH1107 128x128 OLED status display - see oled_status.h.
 *
 * The controller setup is the same as Mega-DOS's driver
 * (src/mega-dos/devices/sh1107.c), so the card behaves the same here as on
 * SBC-3.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/i2c_master.h"
#include "esp_log.h"

#include "oled_status.h"
#include "hd63484_text.h"       /* font format, from src/mega-dos/devices */

extern const hd63484_font_t megamono_8x16;

static const char *TAG = "oled";

#define WIDTH       128
#define HEIGHT      128
#define PAGES       (HEIGHT / 8)
#define I2C_HZ      400000
#define REFRESH_MS  200

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev;
static SemaphoreHandle_t lock;
static bool present;

static char lines[OLED_LINES][OLED_COLUMNS + 1];
static bool inverse[OLED_LINES];
static bool dirty;

static uint8_t fb[PAGES][WIDTH];        /* what we want shown */
static uint8_t shown[PAGES][WIDTH];     /* what the display has */

/* ---- SH1107 ----------------------------------------------------------- */

/* Commands go as one transfer: control byte 0x00, then the command bytes */
static esp_err_t send_commands(const uint8_t *cmds, size_t n)
{
    uint8_t buf[32];

    buf[0] = 0x00;
    memcpy(&buf[1], cmds, n);
    return i2c_master_transmit(dev, buf, n + 1, 100);
}

static esp_err_t send_page(int page)
{
    static uint8_t buf[1 + WIDTH];
    uint8_t col = OLED_COLUMN_OFFSET;
    const uint8_t addr[] = {
        (uint8_t)(0xB0 | page),                 /* page address */
        (uint8_t)(0x00 | (col & 0x0F)),         /* column, low nibble */
        (uint8_t)(0x10 | ((col >> 4) & 0x0F)),  /* column, high nibble */
    };

    esp_err_t err = send_commands(addr, sizeof(addr));
    if (err != ESP_OK) {
        return err;
    }

    buf[0] = 0x40;                              /* data follows */
    memcpy(&buf[1], fb[page], WIDTH);
    return i2c_master_transmit(dev, buf, sizeof(buf), 100);
}

static esp_err_t sh1107_init(void)
{
    static const uint8_t init[] = {
        0xAE,                       /* display off */
        0xDC, 0x00,                 /* display start line */
        0x81, 0x2F,                 /* contrast */
        0x20,                       /* page addressing mode */
        0xA0,                       /* segment remap: normal */
        0xC0,                       /* COM scan direction: normal */
        0xA8, HEIGHT - 1,           /* multiplex ratio */
        0xD3, OLED_DISPLAY_OFFSET,  /* display offset */
        0xD5, 0x51,                 /* clock divide */
        0xD9, 0x22,                 /* pre-charge period */
        0xDB, 0x35,                 /* VCOM deselect level */
        0xAD, 0x8A,                 /* DC-DC */
        0xA6,                       /* not inverted */
        0xA4,                       /* show RAM contents */
    };
    static const uint8_t on[] = { 0xAF };

    esp_err_t err = send_commands(init, sizeof(init));
    if (err != ESP_OK) {
        return err;
    }

    /* Clear the panel's RAM before turning it on */
    memset(fb, 0, sizeof(fb));
    for (int p = 0; p < PAGES; p++) {
        if ((err = send_page(p)) != ESP_OK) {
            return err;
        }
    }
    memset(shown, 0, sizeof(shown));

    return send_commands(on, sizeof(on));
}

/* ---- Drawing ---------------------------------------------------------- */

static void draw_char(int x, int y, unsigned char c, bool inv)
{
    const hd63484_font_t *f = &megamono_8x16;

    if (c < f->first || c > f->last) {
        c = '?';
    }
    const uint8_t *glyph = &f->data[(c - f->first) * f->height];

    for (int row = 0; row < f->height; row++) {
        uint8_t bits = glyph[row];
        int py = y + row;
        uint8_t mask = (uint8_t)(1 << (py & 7));

        for (int col = 0; col < f->width; col++) {
            bool on = ((bits & (0x80 >> col)) != 0) != inv;
            if (on) {
                fb[py >> 3][x + col] |= mask;
            } else {
                fb[py >> 3][x + col] &= (uint8_t)~mask;
            }
        }
    }
}

/* Called with the lock held */
static void render(void)
{
    for (int l = 0; l < OLED_LINES; l++) {
        const char *s = lines[l];
        for (int c = 0; c < OLED_COLUMNS; c++) {
            unsigned char ch = *s ? (unsigned char)*s++ : ' ';
            draw_char(c * 8, l * 16, ch, inverse[l]);
        }
    }
}

static void refresh_task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(REFRESH_MS));

        xSemaphoreTake(lock, portMAX_DELAY);
        bool redraw = dirty;
        dirty = false;
        if (redraw) {
            render();
        }
        xSemaphoreGive(lock);

        if (!redraw) {
            continue;
        }

        /* Only send the pages that changed. fb is only written by this
         * task, so it's safe to read without the lock. */
        for (int p = 0; p < PAGES; p++) {
            if (memcmp(fb[p], shown[p], WIDTH) == 0) {
                continue;
            }
            if (send_page(p) == ESP_OK) {
                memcpy(shown[p], fb[p], WIDTH);
            } else {
                xSemaphoreTake(lock, portMAX_DELAY);
                dirty = true;           /* try again next time */
                xSemaphoreGive(lock);
                break;
            }
        }
    }
}

/* ---- API -------------------------------------------------------------- */

esp_err_t oled_status_init(int sda_gpio, int scl_gpio)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = -1,                         /* any free controller */
        .sda_io_num = sda_gpio,
        .scl_io_num = scl_gpio,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,   /* most cards have their own too */
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C setup failed: %s", esp_err_to_name(err));
        return err;
    }

    if (i2c_master_probe(bus, OLED_I2C_ADDR, 100) != ESP_OK) {
        ESP_LOGW(TAG, "no display at 0x%02X on SDA=IO%d SCL=IO%d - carrying on without it",
                 OLED_I2C_ADDR, sda_gpio, scl_gpio);
        i2c_del_master_bus(bus);
        return ESP_ERR_NOT_FOUND;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_I2C_ADDR,
        .scl_speed_hz = I2C_HZ,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev_cfg, &dev));

    if ((err = sh1107_init()) != ESP_OK) {
        ESP_LOGE(TAG, "display didn't initialise: %s", esp_err_to_name(err));
        return err;
    }

    lock = xSemaphoreCreateMutex();
    present = true;
    dirty = true;                               /* show anything set already */
    xTaskCreate(refresh_task, "oled", 3072, NULL, 2, NULL);

    ESP_LOGI(TAG, "SH1107 display at 0x%02X", OLED_I2C_ADDR);
    return ESP_OK;
}

void oled_status_line(int line, const char *fmt, ...)
{
    char buf[OLED_COLUMNS + 1];
    va_list ap;

    if (!present || line < 0 || line >= OLED_LINES) {
        return;
    }

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);       /* cuts it at 16 characters */
    va_end(ap);

    xSemaphoreTake(lock, portMAX_DELAY);
    if (strcmp(lines[line], buf) != 0) {
        strcpy(lines[line], buf);
        dirty = true;
    }
    xSemaphoreGive(lock);
}

void oled_status_blank(int line)
{
    oled_status_line(line, "%s", "");
}

void oled_status_inverse(int line, bool inv)
{
    if (!present || line < 0 || line >= OLED_LINES) {
        return;
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    if (inverse[line] != inv) {
        inverse[line] = inv;
        dirty = true;
    }
    xSemaphoreGive(lock);
}

void oled_status_clear(void)
{
    if (!present) {
        return;
    }

    xSemaphoreTake(lock, portMAX_DELAY);
    memset(lines, 0, sizeof(lines));
    memset(inverse, 0, sizeof(inverse));
    dirty = true;
    xSemaphoreGive(lock);
}

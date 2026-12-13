#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/timers.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "audio_player";

// --- ESP32-S3-DevKitC-1 N16R8 SAFE PIN ASSIGNMENTS ---
// Note: Avoid GPIO 26-32 (Flash), GPIO 33-37 (Octal PSRAM), GPIO 19-20 (USB), GPIO 43-44 (UART0)
#define DFPLAYER_RX_PIN     16   // Connects to MP3-TF-16P TX
#define DFPLAYER_TX_PIN     17   // Connects to MP3-TF-16P RX (through resistor)
#define BTN_LEFT_PIN        4    // Left push button (to GND)
#define BTN_MID_PIN         5    // Middle push button (to GND)
#define BTN_RIGHT_PIN       6    // Right push button (to GND)
#define OLED_SDA_PIN        8    // SSD1306 SDA
#define OLED_SCL_PIN        9    // SSD1306 SCL

// --- OLED I2C CONFIG ---
#define I2C_MASTER_NUM      I2C_NUM_0
#define I2C_MASTER_FREQ_HZ  100000
#define OLED_ADDR           0x3C

// --- DFPLAYER UART CONFIG & COMMANDS ---
#define DFPLAYER_UART_NUM   UART_NUM_2
#define CMD_PLAY_NEXT       0x01
#define CMD_PLAY_PREV       0x02
#define CMD_PLAY_TRACK_IDX  0x03 // Plays by FAT32 copy order
#define CMD_SET_VOLUME      0x06 // Volume range: 0 to 30
#define CMD_RESUME          0x0D
#define CMD_PAUSE           0x0E
#define CMD_PLAY_MP3_FOLDER 0x12 // Plays /mp3/0001.mp3 .. /mp3/2999.mp3

// --- EVENTS ---
typedef enum {
    EV_LEFT_CLICK,
    EV_RIGHT_CLICK,
    EV_MID_CLICK,
    EV_MID_DCLICK
} app_event_t;

static QueueHandle_t event_queue = NULL;
static TimerHandle_t mid_click_timer = NULL;

// --- PLAYLIST STATE ---
static const char *const TRACKS[] = {
    "Weng Weng",
    "Closer",
    "Diwata",
    "Pajama Party"
};

#define NUM_TRACKS ((int)(sizeof(TRACKS) / sizeof(TRACKS[0])))

static int s_pos = 0;
static bool s_playlist_mode = true;
static bool s_playing = false;
static bool s_paused = false;
static bool s_muted = false;
static int s_volume = 12;
static int s_saved_volume = 12;

// ================= OLED FRAMEBUFFER & DRAWING =================
static uint8_t framebuffer[1024];

static void oled_init(void) {
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = OLED_SDA_PIN,
        .scl_io_num = OLED_SCL_PIN,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };

    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_NUM, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_NUM, conf.mode, 0, 0, 0));

    // Standard SSD1306 128x64 initialization sequence
    static const uint8_t init_cmds[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
        0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    for (size_t i = 0; i < sizeof(init_cmds); i++) {
        uint8_t buf[2] = {0x00, init_cmds[i]};
        i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, buf, sizeof(buf), pdMS_TO_TICKS(20));
    }
}

static void oled_flush(void) {
    uint8_t cmd[3] = {0x00, 0x21, 0x00};
    i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, cmd, 3, pdMS_TO_TICKS(20));
    cmd[1] = 0x7F;
    i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, cmd, 3, pdMS_TO_TICKS(20));
    cmd[1] = 0x22;
    cmd[2] = 0x00;
    i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, cmd, 3, pdMS_TO_TICKS(20));
    cmd[1] = 0x07;
    i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, cmd, 3, pdMS_TO_TICKS(20));

    uint8_t data_buf[129];
    data_buf[0] = 0x40; // Control byte: following bytes are display RAM data
    for (int i = 0; i < 1024; i += 128) {
        memcpy(&data_buf[1], &framebuffer[i], 128);
        i2c_master_write_to_device(I2C_MASTER_NUM, OLED_ADDR, data_buf, sizeof(data_buf), pdMS_TO_TICKS(30));
    }
}

static void fb_clear(void) {
    memset(framebuffer, 0, sizeof(framebuffer));
}

static void fb_set_pixel(int x, int y, bool color) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) {
        return;
    }
    if (color) {
        framebuffer[x + (y / 8) * 128] |= (uint8_t)(1U << (y % 8));
    } else {
        framebuffer[x + (y / 8) * 128] &= (uint8_t)~(1U << (y % 8));
    }
}

static void fb_draw_hline(int x, int y, int w) {
    for (int i = 0; i < w; i++) {
        fb_set_pixel(x + i, y, true);
    }
}

static void fb_draw_rect(int x, int y, int w, int h) {
    for (int i = 0; i < w; i++) {
        fb_set_pixel(x + i, y, true);
        fb_set_pixel(x + i, y + h - 1, true);
    }
    for (int i = 0; i < h; i++) {
        fb_set_pixel(x, y + i, true);
        fb_set_pixel(x + w - 1, y + i, true);
    }
}

static void fb_fill_rect(int x, int y, int w, int h) {
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            fb_set_pixel(x + i, y + j, true);
        }
    }
}

// 8x8 ASCII font covering characters 32 (' ') to 122 ('z')
static const uint8_t font8x8[][8] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x00, 0x00, 0x00, 0x4F, 0x00, 0x00, 0x00, 0x00},
    {0x00, 0x07, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00}, {0x14, 0x7F, 0x14, 0x7F, 0x14, 0x00, 0x00, 0x00},
    {0x24, 0x2A, 0x7F, 0x2A, 0x12, 0x00, 0x00, 0x00}, {0x23, 0x13, 0x08, 0x64, 0x62, 0x00, 0x00, 0x00},
    {0x36, 0x49, 0x55, 0x22, 0x50, 0x00, 0x00, 0x00}, {0x00, 0x05, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x00, 0x1C, 0x22, 0x41, 0x00, 0x00, 0x00, 0x00}, {0x00, 0x41, 0x22, 0x1C, 0x00, 0x00, 0x00, 0x00},
    {0x14, 0x08, 0x3E, 0x08, 0x14, 0x00, 0x00, 0x00}, {0x08, 0x08, 0x3E, 0x08, 0x08, 0x00, 0x00, 0x00},
    {0x00, 0x50, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x08, 0x08, 0x08, 0x08, 0x08, 0x00, 0x00, 0x00},
    {0x00, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x20, 0x10, 0x08, 0x04, 0x02, 0x00, 0x00, 0x00},
    {0x3E, 0x51, 0x49, 0x45, 0x3E, 0x00, 0x00, 0x00}, {0x00, 0x42, 0x7F, 0x40, 0x00, 0x00, 0x00, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46, 0x00, 0x00, 0x00}, {0x21, 0x41, 0x45, 0x4B, 0x31, 0x00, 0x00, 0x00},
    {0x18, 0x14, 0x12, 0x7F, 0x10, 0x00, 0x00, 0x00}, {0x27, 0x45, 0x45, 0x45, 0x39, 0x00, 0x00, 0x00},
    {0x3C, 0x4A, 0x49, 0x49, 0x30, 0x00, 0x00, 0x00}, {0x01, 0x71, 0x09, 0x05, 0x03, 0x00, 0x00, 0x00},
    {0x36, 0x49, 0x49, 0x49, 0x36, 0x00, 0x00, 0x00}, {0x06, 0x49, 0x49, 0x29, 0x1E, 0x00, 0x00, 0x00},
    {0x00, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00}, {0x00, 0x56, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x08, 0x14, 0x22, 0x41, 0x00, 0x00, 0x00, 0x00}, {0x14, 0x14, 0x14, 0x14, 0x14, 0x00, 0x00, 0x00},
    {0x00, 0x41, 0x22, 0x14, 0x08, 0x00, 0x00, 0x00}, {0x02, 0x01, 0x51, 0x09, 0x06, 0x00, 0x00, 0x00},
    {0x32, 0x49, 0x79, 0x41, 0x3E, 0x00, 0x00, 0x00}, {0x7E, 0x11, 0x11, 0x11, 0x7E, 0x00, 0x00, 0x00},
    {0x7F, 0x49, 0x49, 0x49, 0x36, 0x00, 0x00, 0x00}, {0x3E, 0x41, 0x41, 0x41, 0x22, 0x00, 0x00, 0x00},
    {0x7F, 0x41, 0x41, 0x22, 0x1C, 0x00, 0x00, 0x00}, {0x7F, 0x49, 0x49, 0x49, 0x41, 0x00, 0x00, 0x00},
    {0x7F, 0x09, 0x09, 0x09, 0x01, 0x00, 0x00, 0x00}, {0x3E, 0x41, 0x49, 0x49, 0x7A, 0x00, 0x00, 0x00},
    {0x7F, 0x08, 0x08, 0x08, 0x7F, 0x00, 0x00, 0x00}, {0x00, 0x41, 0x7F, 0x41, 0x00, 0x00, 0x00, 0x00},
    {0x20, 0x40, 0x41, 0x3F, 0x01, 0x00, 0x00, 0x00}, {0x7F, 0x08, 0x14, 0x22, 0x41, 0x00, 0x00, 0x00},
    {0x7F, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00, 0x00}, {0x7F, 0x02, 0x0C, 0x02, 0x7F, 0x00, 0x00, 0x00},
    {0x7F, 0x04, 0x08, 0x10, 0x7F, 0x00, 0x00, 0x00}, {0x3E, 0x41, 0x41, 0x41, 0x3E, 0x00, 0x00, 0x00},
    {0x7F, 0x09, 0x09, 0x09, 0x06, 0x00, 0x00, 0x00}, {0x3E, 0x41, 0x51, 0x21, 0x5E, 0x00, 0x00, 0x00},
    {0x7F, 0x09, 0x19, 0x29, 0x46, 0x00, 0x00, 0x00}, {0x46, 0x49, 0x49, 0x49, 0x31, 0x00, 0x00, 0x00},
    {0x01, 0x01, 0x7F, 0x01, 0x01, 0x00, 0x00, 0x00}, {0x3F, 0x40, 0x40, 0x40, 0x3F, 0x00, 0x00, 0x00},
    {0x1F, 0x20, 0x40, 0x20, 0x1F, 0x00, 0x00, 0x00}, {0x3F, 0x40, 0x38, 0x40, 0x3F, 0x00, 0x00, 0x00},
    {0x63, 0x14, 0x08, 0x14, 0x63, 0x00, 0x00, 0x00}, {0x07, 0x08, 0x70, 0x08, 0x07, 0x00, 0x00, 0x00},
    {0x61, 0x51, 0x49, 0x45, 0x43, 0x00, 0x00, 0x00}, {0x00, 0x7F, 0x41, 0x41, 0x00, 0x00, 0x00, 0x00},
    {0x02, 0x04, 0x08, 0x10, 0x20, 0x00, 0x00, 0x00}, {0x00, 0x41, 0x41, 0x7F, 0x00, 0x00, 0x00, 0x00},
    {0x04, 0x02, 0x01, 0x02, 0x04, 0x00, 0x00, 0x00}, {0x40, 0x40, 0x40, 0x40, 0x40, 0x00, 0x00, 0x00},
    {0x00, 0x01, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00}, {0x20, 0x54, 0x54, 0x54, 0x78, 0x00, 0x00, 0x00},
    {0x7F, 0x48, 0x44, 0x44, 0x38, 0x00, 0x00, 0x00}, {0x38, 0x44, 0x44, 0x44, 0x20, 0x00, 0x00, 0x00},
    {0x38, 0x44, 0x44, 0x48, 0x7F, 0x00, 0x00, 0x00}, {0x38, 0x54, 0x54, 0x54, 0x18, 0x00, 0x00, 0x00},
    {0x08, 0x7E, 0x09, 0x01, 0x02, 0x00, 0x00, 0x00}, {0x0C, 0x52, 0x52, 0x52, 0x3E, 0x00, 0x00, 0x00},
    {0x7F, 0x08, 0x04, 0x04, 0x78, 0x00, 0x00, 0x00}, {0x00, 0x44, 0x7D, 0x40, 0x00, 0x00, 0x00, 0x00},
    {0x20, 0x40, 0x44, 0x3D, 0x00, 0x00, 0x00, 0x00}, {0x7F, 0x10, 0x28, 0x44, 0x00, 0x00, 0x00, 0x00},
    {0x00, 0x41, 0x7F, 0x40, 0x00, 0x00, 0x00, 0x00}, {0x7C, 0x04, 0x18, 0x04, 0x78, 0x00, 0x00, 0x00},
    {0x7C, 0x08, 0x04, 0x04, 0x78, 0x00, 0x00, 0x00}, {0x38, 0x44, 0x44, 0x44, 0x38, 0x00, 0x00, 0x00},
    {0x7C, 0x14, 0x14, 0x14, 0x08, 0x00, 0x00, 0x00}, {0x08, 0x14, 0x14, 0x18, 0x7C, 0x00, 0x00, 0x00},
    {0x7C, 0x08, 0x04, 0x04, 0x08, 0x00, 0x00, 0x00}, {0x48, 0x54, 0x54, 0x54, 0x20, 0x00, 0x00, 0x00},
    {0x04, 0x3F, 0x44, 0x40, 0x20, 0x00, 0x00, 0x00}, {0x3C, 0x40, 0x40, 0x20, 0x7C, 0x00, 0x00, 0x00},
    {0x1C, 0x20, 0x40, 0x20, 0x1C, 0x00, 0x00, 0x00}, {0x3C, 0x40, 0x30, 0x40, 0x3C, 0x00, 0x00, 0x00},
    {0x44, 0x28, 0x10, 0x28, 0x44, 0x00, 0x00, 0x00}, {0x0C, 0x50, 0x50, 0x50, 0x3C, 0x00, 0x00, 0x00},
    {0x44, 0x64, 0x54, 0x4C, 0x44, 0x00, 0x00, 0x00},
};

static void fb_draw_text(int x, int y, const char *text, int scale) {
    while (*text) {
        char c = *text++;
        if (c < 32 || c > 122) {
            c = 32;
        }
        int idx = c - 32;
        for (int i = 0; i < 8; i++) {
            uint8_t col = font8x8[idx][i];
            for (int j = 0; j < 8; j++) {
                if (col & (1U << j)) {
                    for (int sx = 0; sx < scale; sx++) {
                        for (int sy = 0; sy < scale; sy++) {
                            fb_set_pixel(x + (i * scale) + sx, y + (j * scale) + sy, true);
                        }
                    }
                }
            }
        }
        x += 8 * scale;
    }
}

static void draw_ui(void) {
    fb_clear();
    fb_draw_text(0, 0, s_playlist_mode ? "MODE: [PLAYLIST]" : "MODE: [VOLUME]", 1);
    fb_draw_hline(0, 9, 128);

    int name_len = (int)strlen(TRACKS[s_pos]);
    int name_scale = (name_len <= 8) ? 2 : 1;
    int name_x = (128 - (name_len * 8 * name_scale)) / 2;
    if (name_x < 0) {
        name_x = 0;
    }
    fb_draw_text(name_x, 20, TRACKS[s_pos], name_scale);

    char status_buf[32];
    snprintf(status_buf, sizeof(status_buf), "Status: %s", s_playing ? "Playing" : "Paused");
    fb_draw_text(0, 40, status_buf, 1);

    fb_draw_text(0, 56, "Vol:", 1);
    fb_draw_rect(24, 56, 72, 8);
    int fill_width = (s_muted ? 0 : s_volume) * 70 / 30;
    if (fill_width > 0) {
        fb_fill_rect(25, 57, fill_width, 6);
    }

    if (s_muted) {
        fb_draw_text(100, 56, "MUTE", 1);
    } else {
        snprintf(status_buf, sizeof(status_buf), "%d", s_volume);
        fb_draw_text(104, 56, status_buf, 1);
    }
    oled_flush();
}

// ================= DFPLAYER (UART) =================
static void dfplayer_init(void) {
    uart_config_t uart_config = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(DFPLAYER_UART_NUM, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(DFPLAYER_UART_NUM, DFPLAYER_TX_PIN, DFPLAYER_RX_PIN,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(DFPLAYER_UART_NUM, 256, 0, 0, NULL, 0));

    // Wait for MP3-TF-16P V3.0 to finish mounting the SD card after power-on
    vTaskDelay(pdMS_TO_TICKS(3000));
}

static void dfplayer_cmd(uint8_t cmd, uint16_t param) {
    uint8_t buf[10] = {
        0x7E, 0xFF, 0x06, cmd, 0x00,
        (uint8_t)(param >> 8), (uint8_t)(param & 0xFF),
        0x00, 0x00, 0xEF
    };
    uint16_t sum = 0;
    for (int i = 1; i < 7; i++) {
        sum += buf[i];
    }
    uint16_t chk = (uint16_t)(0 - sum);
    buf[7] = (uint8_t)(chk >> 8);
    buf[8] = (uint8_t)(chk & 0xFF);

    uart_write_bytes(DFPLAYER_UART_NUM, (const char *)buf, sizeof(buf));
    vTaskDelay(pdMS_TO_TICKS(40)); // Give the module time to process the packet
}

// ================= BUTTONS & TIMERS =================
static void mid_click_timer_cb(TimerHandle_t xTimer) {
    (void)xTimer;
    app_event_t ev = EV_MID_CLICK;
    xQueueSend(event_queue, &ev, 0);
}

static void IRAM_ATTR btn_isr_handler(void *arg) {
    static int64_t last_us[GPIO_NUM_MAX] = {0};
    uint32_t gpio_num = (uint32_t)(uintptr_t)arg;
    if (gpio_num >= GPIO_NUM_MAX) {
        return;
    }

    int64_t now = esp_timer_get_time();
    if (now - last_us[gpio_num] < 50000) { // 50 ms software debounce
        return;
    }
    last_us[gpio_num] = now;

    app_event_t ev;
    if (gpio_num == BTN_LEFT_PIN) {
        ev = EV_LEFT_CLICK;
        xQueueSendFromISR(event_queue, &ev, NULL);
    } else if (gpio_num == BTN_RIGHT_PIN) {
        ev = EV_RIGHT_CLICK;
        xQueueSendFromISR(event_queue, &ev, NULL);
    } else if (gpio_num == BTN_MID_PIN) {
        if (xTimerIsTimerActive(mid_click_timer) != pdFALSE) {
            xTimerStopFromISR(mid_click_timer, NULL);
            ev = EV_MID_DCLICK;
            xQueueSendFromISR(event_queue, &ev, NULL);
        } else {
            xTimerChangePeriodFromISR(mid_click_timer, pdMS_TO_TICKS(350), NULL);
            xTimerStartFromISR(mid_click_timer, NULL);
        }
    }
}

static void buttons_init(void) {
    mid_click_timer = xTimerCreate("mid_click", pdMS_TO_TICKS(350), pdFALSE, NULL, mid_click_timer_cb);

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BTN_LEFT_PIN) | (1ULL << BTN_MID_PIN) | (1ULL << BTN_RIGHT_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BTN_LEFT_PIN, btn_isr_handler, (void *)(uintptr_t)BTN_LEFT_PIN));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BTN_MID_PIN, btn_isr_handler, (void *)(uintptr_t)BTN_MID_PIN));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BTN_RIGHT_PIN, btn_isr_handler, (void *)(uintptr_t)BTN_RIGHT_PIN));
}

// ================= MAIN APP =================
void app_main(void) {
    ESP_LOGI(TAG, "Starting Lab 4 Audio Player on ESP32-S3...");
    event_queue = xQueueCreate(10, sizeof(app_event_t));

    oled_init();
    buttons_init();
    dfplayer_init();

    dfplayer_cmd(CMD_SET_VOLUME, (uint16_t)s_volume);
    draw_ui();
    ESP_LOGI(TAG, "Ready! Mode: PLAYLIST | Track 1: %s | Vol: %d", TRACKS[s_pos], s_volume);

    while (true) {
        app_event_t ev;
        if (xQueueReceive(event_queue, &ev, portMAX_DELAY) == pdTRUE) {
            if (ev == EV_MID_DCLICK) {
                s_playlist_mode = !s_playlist_mode;
                ESP_LOGI(TAG, "Switched mode -> %s", s_playlist_mode ? "PLAYLIST" : "VOLUME");
            } else if (ev == EV_MID_CLICK) {
                if (s_playlist_mode) {
                    if (s_playing) {
                        dfplayer_cmd(CMD_PAUSE, 0);
                        s_playing = false;
                        s_paused = true;
                        ESP_LOGI(TAG, "Paused: %s", TRACKS[s_pos]);
                    } else if (s_paused) {
                        dfplayer_cmd(CMD_RESUME, 0);
                        s_playing = true;
                        s_paused = false;
                        ESP_LOGI(TAG, "Resumed: %s", TRACKS[s_pos]);
                    } else {
                        dfplayer_cmd(CMD_PLAY_MP3_FOLDER, (uint16_t)(s_pos + 1));
                        s_playing = true;
                        s_paused = false;
                        ESP_LOGI(TAG, "Playing track %d: %s", s_pos + 1, TRACKS[s_pos]);
                    }
                } else {
                    s_muted = !s_muted;
                    if (s_muted) {
                        s_saved_volume = s_volume;
                        dfplayer_cmd(CMD_SET_VOLUME, 0);
                        ESP_LOGI(TAG, "Muted");
                    } else {
                        s_volume = s_saved_volume;
                        dfplayer_cmd(CMD_SET_VOLUME, (uint16_t)s_volume);
                        ESP_LOGI(TAG, "Unmuted -> Vol: %d", s_volume);
                    }
                }
            } else if (ev == EV_LEFT_CLICK) {
                if (s_playlist_mode) {
                    s_pos = (s_pos + NUM_TRACKS - 1) % NUM_TRACKS;
                    dfplayer_cmd(CMD_PLAY_MP3_FOLDER, (uint16_t)(s_pos + 1));
                    s_playing = true;
                    s_paused = false;
                    ESP_LOGI(TAG, "Previous track %d: %s", s_pos + 1, TRACKS[s_pos]);
                } else {
                    if (s_muted) {
                        s_muted = false;
                        s_volume = s_saved_volume;
                    }
                    s_volume = (s_volume >= 3) ? (s_volume - 3) : 0;
                    dfplayer_cmd(CMD_SET_VOLUME, (uint16_t)s_volume);
                    ESP_LOGI(TAG, "Volume Down -> %d", s_volume);
                }
            } else if (ev == EV_RIGHT_CLICK) {
                if (s_playlist_mode) {
                    s_pos = (s_pos + 1) % NUM_TRACKS;
                    dfplayer_cmd(CMD_PLAY_MP3_FOLDER, (uint16_t)(s_pos + 1));
                    s_playing = true;
                    s_paused = false;
                    ESP_LOGI(TAG, "Next track %d: %s", s_pos + 1, TRACKS[s_pos]);
                } else {
                    if (s_muted) {
                        s_muted = false;
                        s_volume = s_saved_volume;
                    }
                    s_volume = (s_volume <= 27) ? (s_volume + 3) : 30;
                    dfplayer_cmd(CMD_SET_VOLUME, (uint16_t)s_volume);
                    ESP_LOGI(TAG, "Volume Up -> %d", s_volume);
                }
            }

            draw_ui();
        }
    }
}
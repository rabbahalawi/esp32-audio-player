#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "driver/uart.h"
#include "driver/i2c.h"

// --- ESP32-S3-DevKitC-1 N16R8 Safe Pin Assignments ---
#define DFPLAYER_RX_PIN         16
#define DFPLAYER_TX_PIN         17
#define BTN_LEFT_PIN            4
#define BTN_MID_PIN             5
#define BTN_RIGHT_PIN           6
#define OLED_SDA_PIN            8
#define OLED_SCL_PIN            9

// --- DFPlayer UART Configuration ---
#define DFPLAYER_UART_NUM       UART_NUM_2
#define DFPLAYER_BAUD_RATE      9600
#define DFPLAYER_BOOT_DELAY_MS  3000
#define DFPLAYER_CMD_GAP_MS     40

// --- SSD1306 OLED I2C Configuration ---
#define OLED_I2C_PORT           I2C_NUM_0
#define OLED_I2C_FREQ_HZ        100000
#define OLED_I2C_ADDR           0x3C

// --- Button & Queue Timing ---
#define BTN_DEBOUNCE_US         50000
#define BTN_DCLICK_MS           350
#define EVENT_QUEUE_LEN         10

// --- Audio Defaults ---
#define VOLUME_DEFAULT          12
#define VOLUME_MIN              0
#define VOLUME_MAX              30
#define VOLUME_STEP             3

#endif // APP_CONFIG_H
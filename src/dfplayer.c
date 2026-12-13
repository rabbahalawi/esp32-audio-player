#include "dfplayer.h"
#include "app_config.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define CMD_SET_VOLUME      0x06
#define CMD_RESUME          0x0D
#define CMD_PAUSE           0x0E
#define CMD_PLAY_MP3_FOLDER 0x12 // Plays /mp3/0001.mp3 .. /mp3/2999.mp3

static void dfplayer_send_cmd(uint8_t cmd, uint16_t param) {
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
    vTaskDelay(pdMS_TO_TICKS(DFPLAYER_CMD_GAP_MS));
}

void dfplayer_init(void) {
    uart_config_t uart_config = {
        .baud_rate = DFPLAYER_BAUD_RATE,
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

    // Wait for MP3-TF-16P V3.0 to mount the SD card after power-on
    vTaskDelay(pdMS_TO_TICKS(DFPLAYER_BOOT_DELAY_MS));
}

void dfplayer_play_track(uint16_t track_num) {
    dfplayer_send_cmd(CMD_PLAY_MP3_FOLDER, track_num);
}

void dfplayer_pause(void) {
    dfplayer_send_cmd(CMD_PAUSE, 0);
}

void dfplayer_resume(void) {
    dfplayer_send_cmd(CMD_RESUME, 0);
}

void dfplayer_set_volume(uint8_t volume) {
    dfplayer_send_cmd(CMD_SET_VOLUME, volume);
}
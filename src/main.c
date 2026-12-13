#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "app_config.h"
#include "app_types.h"
#include "oled_ssd1306.h"
#include "dfplayer.h"
#include "buttons.h"
#include "player.h"

static const char *TAG = "main";

void app_main(void) {
    ESP_LOGI(TAG, "Starting Lab 4 Audio Player on ESP32-S3...");

    QueueHandle_t event_queue = xQueueCreate(EVENT_QUEUE_LEN, sizeof(app_event_t));

    oled_init();
    buttons_init(event_queue);
    dfplayer_init();
    player_init();

    oled_draw_ui(player_get_state());

    app_event_t ev;
    while (true) {
        if (xQueueReceive(event_queue, &ev, portMAX_DELAY) == pdTRUE) {
            player_handle_event(ev);
            oled_draw_ui(player_get_state());
        }
    }
}
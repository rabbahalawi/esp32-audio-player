#include "buttons.h"
#include "app_config.h"
#include "app_types.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "freertos/timers.h"
#include <stdint.h>

static QueueHandle_t s_event_queue = NULL;
static TimerHandle_t s_mid_click_timer = NULL;

static void mid_click_timer_cb(TimerHandle_t xTimer) {
    (void)xTimer;
    if (s_event_queue != NULL) {
        app_event_t ev = EV_MID_CLICK;
        xQueueSend(s_event_queue, &ev, 0);
    }
}

static void IRAM_ATTR btn_isr_handler(void *arg) {
    static int64_t last_us[GPIO_NUM_MAX] = {0};
    uint32_t gpio_num = (uint32_t)(uintptr_t)arg;
    if (gpio_num >= GPIO_NUM_MAX || s_event_queue == NULL) {
        return;
    }

    int64_t now = esp_timer_get_time();
    if (now - last_us[gpio_num] < BTN_DEBOUNCE_US) {
        return;
    }
    last_us[gpio_num] = now;

    app_event_t ev;
    if (gpio_num == BTN_LEFT_PIN) {
        ev = EV_LEFT_CLICK;
        xQueueSendFromISR(s_event_queue, &ev, NULL);
    } else if (gpio_num == BTN_RIGHT_PIN) {
        ev = EV_RIGHT_CLICK;
        xQueueSendFromISR(s_event_queue, &ev, NULL);
    } else if (gpio_num == BTN_MID_PIN) {
        if (xTimerIsTimerActive(s_mid_click_timer) != pdFALSE) {
            xTimerStopFromISR(s_mid_click_timer, NULL);
            ev = EV_MID_DCLICK;
            xQueueSendFromISR(s_event_queue, &ev, NULL);
        } else {
            xTimerChangePeriodFromISR(s_mid_click_timer, pdMS_TO_TICKS(BTN_DCLICK_MS), NULL);
            xTimerStartFromISR(s_mid_click_timer, NULL);
        }
    }
}

void buttons_init(QueueHandle_t queue) {
    s_event_queue = queue;
    s_mid_click_timer = xTimerCreate("mid_click", pdMS_TO_TICKS(BTN_DCLICK_MS),
                                     pdFALSE, NULL, mid_click_timer_cb);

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
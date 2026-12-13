#ifndef BUTTONS_H
#define BUTTONS_H

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

void buttons_init(QueueHandle_t queue);

#endif // BUTTONS_H
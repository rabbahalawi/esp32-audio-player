#ifndef OLED_SSD1306_H
#define OLED_SSD1306_H

#include "app_types.h"

void oled_init(void);
void oled_draw_ui(const player_state_t *state);

#endif // OLED_SSD1306_H
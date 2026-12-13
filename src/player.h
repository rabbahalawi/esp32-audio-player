#ifndef PLAYER_H
#define PLAYER_H

#include "app_types.h"

void player_init(void);
void player_handle_event(app_event_t ev);
const player_state_t *player_get_state(void);

#endif // PLAYER_H
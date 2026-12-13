#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdbool.h>

typedef enum {
    EV_LEFT_CLICK,
    EV_RIGHT_CLICK,
    EV_MID_CLICK,
    EV_MID_DCLICK
} app_event_t;

typedef struct {
    int track_index;
    const char *track_name;
    bool playlist_mode;
    bool playing;
    bool paused;
    bool muted;
    int volume;
    int saved_volume;
} player_state_t;

#endif // APP_TYPES_H
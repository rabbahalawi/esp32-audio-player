#include "player.h"
#include "app_config.h"
#include "dfplayer.h"
#include "esp_log.h"
#include <stddef.h>

static const char *TAG = "player";

static const char *const TRACKS[] = {
    "Weng Weng",
    "Closer",
    "Diwata",
    "Pajama Party"
};

#define NUM_TRACKS ((int)(sizeof(TRACKS) / sizeof(TRACKS[0])))

static player_state_t s_state;

void player_init(void) {
    s_state.track_index = 0;
    s_state.track_name = TRACKS[0];
    s_state.playlist_mode = true;
    s_state.playing = false;
    s_state.paused = false;
    s_state.muted = false;
    s_state.volume = VOLUME_DEFAULT;
    s_state.saved_volume = VOLUME_DEFAULT;

    dfplayer_set_volume((uint8_t)s_state.volume);
    ESP_LOGI(TAG, "Ready! Mode: PLAYLIST | Track 1: %s | Vol: %d",
             s_state.track_name, s_state.volume);
}

void player_handle_event(app_event_t ev) {
    if (ev == EV_MID_DCLICK) {
        s_state.playlist_mode = !s_state.playlist_mode;
        ESP_LOGI(TAG, "Switched mode -> %s", s_state.playlist_mode ? "PLAYLIST" : "VOLUME");
    } else if (ev == EV_MID_CLICK) {
        if (s_state.playlist_mode) {
            if (s_state.playing) {
                dfplayer_pause();
                s_state.playing = false;
                s_state.paused = true;
                ESP_LOGI(TAG, "Paused: %s", s_state.track_name);
            } else if (s_state.paused) {
                dfplayer_resume();
                s_state.playing = true;
                s_state.paused = false;
                ESP_LOGI(TAG, "Resumed: %s", s_state.track_name);
            } else {
                dfplayer_play_track((uint16_t)(s_state.track_index + 1));
                s_state.playing = true;
                s_state.paused = false;
                ESP_LOGI(TAG, "Playing track %d: %s", s_state.track_index + 1, s_state.track_name);
            }
        } else {
            s_state.muted = !s_state.muted;
            if (s_state.muted) {
                s_state.saved_volume = s_state.volume;
                dfplayer_set_volume(0);
                ESP_LOGI(TAG, "Muted");
            } else {
                s_state.volume = s_state.saved_volume;
                dfplayer_set_volume((uint8_t)s_state.volume);
                ESP_LOGI(TAG, "Unmuted -> Vol: %d", s_state.volume);
            }
        }
    } else if (ev == EV_LEFT_CLICK) {
        if (s_state.playlist_mode) {
            s_state.track_index = (s_state.track_index + NUM_TRACKS - 1) % NUM_TRACKS;
            s_state.track_name = TRACKS[s_state.track_index];
            dfplayer_play_track((uint16_t)(s_state.track_index + 1));
            s_state.playing = true;
            s_state.paused = false;
            ESP_LOGI(TAG, "Previous track %d: %s", s_state.track_index + 1, s_state.track_name);
        } else {
            if (s_state.muted) {
                s_state.muted = false;
                s_state.volume = s_state.saved_volume;
            }
            s_state.volume = (s_state.volume >= VOLUME_STEP) ? (s_state.volume - VOLUME_STEP) : VOLUME_MIN;
            dfplayer_set_volume((uint8_t)s_state.volume);
            ESP_LOGI(TAG, "Volume Down -> %d", s_state.volume);
        }
    } else if (ev == EV_RIGHT_CLICK) {
        if (s_state.playlist_mode) {
            s_state.track_index = (s_state.track_index + 1) % NUM_TRACKS;
            s_state.track_name = TRACKS[s_state.track_index];
            dfplayer_play_track((uint16_t)(s_state.track_index + 1));
            s_state.playing = true;
            s_state.paused = false;
            ESP_LOGI(TAG, "Next track %d: %s", s_state.track_index + 1, s_state.track_name);
        } else {
            if (s_state.muted) {
                s_state.muted = false;
                s_state.volume = s_state.saved_volume;
            }
            s_state.volume = (s_state.volume <= (VOLUME_MAX - VOLUME_STEP))
                                 ? (s_state.volume + VOLUME_STEP)
                                 : VOLUME_MAX;
            dfplayer_set_volume((uint8_t)s_state.volume);
            ESP_LOGI(TAG, "Volume Up -> %d", s_state.volume);
        }
    }
}

const player_state_t *player_get_state(void) {
    return &s_state;
}
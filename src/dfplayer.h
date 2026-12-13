#ifndef DFPLAYER_H
#define DFPLAYER_H

#include <stdint.h>

void dfplayer_init(void);
void dfplayer_play_track(uint16_t track_num);
void dfplayer_pause(void);
void dfplayer_resume(void);
void dfplayer_set_volume(uint8_t volume);

#endif // DFPLAYER_H
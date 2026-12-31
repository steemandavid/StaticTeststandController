#pragma once
/* Status LED and buzzer (FSD 4.1, 4.7) */
typedef enum { SOUND_READY, SOUND_LOST, SOUND_SAVED, SOUND_SD } sound_t;
void indicator_start(void);
void indicator_sound(sound_t s);

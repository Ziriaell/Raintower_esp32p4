#ifndef SPEAKER_H
#define SPEAKER_H

void speaker_Init();
void speaker_Play(bool state);
void speaker_SetVolume(uint8_t volume);
uint8_t speaker_GetVolume();

#endif
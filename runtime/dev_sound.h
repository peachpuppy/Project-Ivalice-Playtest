#ifndef IVALICE_DEV_SOUND_H
#define IVALICE_DEV_SOUND_H
#include <stdint.h>
typedef struct DevSound {uint32_t registers[72],power;} DevSound;
typedef enum DevSoundResult {DEV_SOUND_OK,DEV_SOUND_ACCESS} DevSoundResult;
void dev_sound_reset(DevSound*);
int dev_sound_address(uint32_t);
DevSoundResult dev_sound_read(const DevSound*,unsigned,uint32_t,unsigned,uint32_t*);
DevSoundResult dev_sound_write(DevSound*,unsigned,uint32_t,unsigned,uint32_t);
/* Masked register shadow; the separate audio adapter provides live execution. */
#endif

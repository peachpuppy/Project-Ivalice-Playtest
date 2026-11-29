#ifndef IVALICE_DEV_AUDIO_H
#define IVALICE_DEV_AUDIO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void dev_audio_reset(void);
int dev_audio_read(unsigned,uint32_t,unsigned,uint32_t*);
int dev_audio_write(unsigned,uint32_t,unsigned,uint32_t);
void dev_audio_time(uint64_t);
uint64_t dev_audio_frames(void);
unsigned dev_audio_output(int16_t*,unsigned);
typedef struct DevAudioLevels {
    unsigned frames,nonzero[2],peak[2],changes;
} DevAudioLevels;
/* Consumes at most the retained 8192 stereo frames. Single headless observer. */
DevAudioLevels dev_audio_read_levels(void);
/* Device bus uses DevBoot CPU0/1, bypassing CPU-only TCM and preserving the
 * running CPU context. The upstream adapter converts ARM7/9 explicitly. */
uint32_t dev_boot_device_read32(unsigned,uint32_t);
void dev_boot_device_write32(unsigned,uint32_t,uint32_t);
#ifdef __cplusplus
}
#endif
#endif

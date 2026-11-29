#ifndef IVALICE_DEV_BIOS_SOUND_H
#define IVALICE_DEV_BIOS_SOUND_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Original functional models, not copied BIOS tables. Volume index0..723.
 * Attenuation uses tenths of dB and hardware dividers1/2/4/16. Firmware-table
 * bit exactness and instruction-level BIOS timing are not claimed. */
int dev_bios_sound_volume(uint32_t index,uint32_t* result);
/* Pitch index0..767: fractional octave,64 fine steps per semitone, Q16 delta. */
int dev_bios_sound_pitch(uint32_t index,uint32_t* result);
#ifdef __cplusplus
}
#endif
#endif

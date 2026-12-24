#ifndef IVALICE_DEV_SAVE_H
#define IVALICE_DEV_SAVE_H
#include "dev_card.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct DevSave DevSave;
/* Declared virtual64KiB EEPROM, initially erased. */
DevSave* dev_save_create_blank(void);
/* UTF8 path, exclusive fresh file. Fails if it already exists. */
DevSave* dev_save_create_file(const char*);
/* Exact64KiB source opened read-only; destination must be an exclusive new file.
 * No file format/header inference and no in-place existing-save writes. */
DevSave* dev_save_create_file_from(const char* source,const char* destination);
/* IVALICE_DEV_SAVE_FILE, optionally IVALICE_DEV_SAVE_SOURCE, from supervisor. */
DevSave* dev_save_create_run(void);
DevCardSerial dev_save_interface(DevSave*);
void dev_save_destroy(DevSave*);
/* Has the save file refused a write since the last call? The game goes on, and the next write brings the whole save. */
int dev_save_take_failure(DevSave*);
/* Developer snapshots: nonzero when the serial device is a DevSave (dev_snapshot.h). */
int dev_save_owns(DevCardSerial);
#ifdef __cplusplus
}
#endif
#endif

#ifndef IVALICE_DEV_FLASH_H
#define IVALICE_DEV_FLASH_H
#ifdef __cplusplus
extern "C" {
#endif
struct DevSpi;
int dev_flash_enable_radio(struct DevSpi*);
#ifdef __cplusplus
}
#endif
#endif

#ifndef IVALICE_DEV_CP15_H
#define IVALICE_DEV_CP15_H
#include <stddef.h>
#include <stdint.h>
typedef enum DevAccess {DEV_FETCH,DEV_DATA_READ,DEV_DATA_WRITE} DevAccess;
typedef struct DevCp15 {
    uint32_t control,region[2],cacheable[2],bufferable,permission[2],mpu[8],lockdown[2];
    uint8_t itcm[32768],dtcm[16384];
} DevCp15;
typedef enum DevCp15Result {DEV_CP15_OK,DEV_CP15_UNKNOWN,DEV_CP15_CONTROL,DEV_CP15_REGION,DEV_CP15_WFI} DevCp15Result;
/* Chosen BIOS-free development inputs, not recovered BIOS state. */
void dev_cp15_reset(DevCp15*);
DevCp15Result dev_cp15_read(DevCp15*,unsigned cpu,uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2,uint32_t*);
DevCp15Result dev_cp15_write(DevCp15*,unsigned cpu,uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2,uint32_t);
/* NULL means use ordinary memory. Length stops at window/mirror boundaries. */
uint8_t* dev_cp15_resolve(DevCp15*,unsigned cpu,uint32_t address,DevAccess,size_t* contiguous);
#endif

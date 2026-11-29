#ifndef IVALICE_DEV_WIFI_H
#define IVALICE_DEV_WIFI_H
#include <stdint.h>
#include <stddef.h>
/* Original offline DS Lite controller initialization model. No packet transport.
 * Serial completion/power transitions use coarse shared-system-clock deadlines. */
typedef struct DevWifi {
    uint16_t io[384];
    uint8_t ram[8192],bb[256],rf[64];
    uint64_t time,bb_due,rf_due,wake_due,us_fraction;
    uint16_t bb_command,bb_data,rf_command,rf_data,random;
    unsigned powered,irq_line,irq_pending;
} DevWifi;
typedef enum DevWifiResult {DEV_WIFI_OK,DEV_WIFI_ACCESS,DEV_WIFI_BUSY,DEV_WIFI_COMMAND,DEV_WIFI_PACKET,DEV_WIFI_CLOCK} DevWifiResult;
void dev_wifi_reset(DevWifi*);
int dev_wifi_address(uint32_t);
int dev_wifi_seed(DevWifi*,const uint8_t*,size_t);
void dev_wifi_power(DevWifi*,unsigned);
DevWifiResult dev_wifi_advance(DevWifi*,uint64_t);
DevWifiResult dev_wifi_read(DevWifi*,unsigned,uint32_t,unsigned,uint32_t*);
DevWifiResult dev_wifi_write(DevWifi*,unsigned,uint32_t,unsigned,uint32_t);
uint32_t dev_wifi_take_irq(DevWifi*);
/* Earliest tick at which an advance could change state beyond the clocks. */
uint64_t dev_wifi_next_event(const DevWifi*);
#endif

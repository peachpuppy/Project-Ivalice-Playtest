#ifndef IVALICE_DEV_RTC_H
#define IVALICE_DEV_RTC_H
#include <stdint.h>
typedef struct DevRtc {
    uint16_t port;
    uint8_t status1,status2,alarm[2][3],adjust,free_value;
    uint8_t date[7],packet[7],phase,bit,index,length,command,accumulator;
    uint64_t time,next_clock_edge;
} DevRtc;
typedef enum DevRtcResult {DEV_RTC_OK,DEV_RTC_ACCESS,DEV_RTC_COMMAND,DEV_RTC_DIRECTION,DEV_RTC_DATA,DEV_RTC_LENGTH,DEV_RTC_ALARM,DEV_RTC_TEST,DEV_RTC_CLOCK} DevRtcResult;
void dev_rtc_reset(DevRtc*);
int dev_rtc_address(uint32_t);
int dev_rtc_seed(DevRtc*,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned,unsigned);
int dev_rtc_seed_host(DevRtc*);
DevRtcResult dev_rtc_read(const DevRtc*,unsigned,uint32_t,unsigned,uint32_t*);
DevRtcResult dev_rtc_write(DevRtc*,unsigned,uint32_t,unsigned,uint32_t);
DevRtcResult dev_rtc_advance(DevRtc*,uint64_t,uint16_t,uint32_t*);
int dev_rtc_irq_low(const DevRtc*);
#endif

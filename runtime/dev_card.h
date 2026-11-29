#ifndef IVALICE_DEV_CARD_H
#define IVALICE_DEV_CARD_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*DevCardRead)(void*,uint64_t,uint8_t*,size_t);
typedef struct DevCardSource {DevCardRead read;void* context;uint64_t size,capacity;} DevCardSource;
typedef enum DevCardResult {DEV_CARD_OK,DEV_CARD_ACCESS,DEV_CARD_SOURCE,DEV_CARD_COMMAND,DEV_CARD_BUSY,DEV_CARD_MODE,DEV_CARD_CLOCK,DEV_CARD_SAVE_COMMAND} DevCardResult;
typedef struct DevCardSerial {
    void* context;
    DevCardResult (*advance)(void*,uint64_t);
    DevCardResult (*transfer)(void*,uint8_t,int,uint8_t*);
    DevCardResult (*release)(void*);
} DevCardSerial;
typedef struct DevCard {
    DevCardSource source;
    DevCardSerial serial;
    uint64_t time,deadline;
    uint64_t serial_deadline,serial_bytes;
    uint64_t transfers,words,rom_words;
    uint32_t control,latch,position,length,irq[2],chip_id;
    uint16_t auxiliary;
    unsigned owner,transfer_cpu,ready,busy;
    unsigned serial_busy,serial_last;
    uint8_t serial_tx,serial_rx;
    /* Native mode (opt-in, set after dev_card_reset): a backup-chip SPI byte is
     * exchanged in the same AUXSPIDATA write that starts it, at the card's
     * current time, so the busy bit (AUXSPICNT bit 7) is never seen set. The
     * chip receives the same bytes in the same order; only timing changes. */
    unsigned serial_immediate;
    uint8_t command[8],seeds[12],response[16384];
} DevCard;
void dev_card_reset(DevCard*);
DevCardResult dev_card_bind(DevCard*,DevCardSource);
DevCardResult dev_card_bind_serial(DevCard*,DevCardSerial);
int dev_card_address(uint32_t);
DevCardResult dev_card_owner(DevCard*,unsigned);
DevCardResult dev_card_advance(DevCard*,uint64_t);
uint32_t dev_card_irq(DevCard*,unsigned);
int dev_card_ready(const DevCard*,unsigned);
DevCardResult dev_card_read(DevCard*,unsigned,uint32_t,unsigned,uint32_t*);
DevCardResult dev_card_write(DevCard*,unsigned,uint32_t,unsigned,uint32_t);
#ifdef __cplusplus
}
#endif
#endif

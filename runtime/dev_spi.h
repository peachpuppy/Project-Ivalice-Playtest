#ifndef IVALICE_DEV_SPI_H
#define IVALICE_DEV_SPI_H
#include <stdint.h>
#include "dev_input.h"
typedef enum DevSpiResult {
    DEV_SPI_OK,DEV_SPI_ACCESS,DEV_SPI_BUSY,DEV_SPI_WIDTH,DEV_SPI_CLOCK,
    DEV_SPI_FIRMWARE,DEV_SPI_TOUCH,DEV_SPI_RESERVED,DEV_SPI_REGISTER,DEV_SPI_POWER_OFF,DEV_SPI_FIRMWARE_DATA
} DevSpiResult;
typedef struct DevSpi {
    uint16_t control;uint8_t data,power[5],phase,index,reading;
    unsigned busy,hold,irq;uint8_t tx;uint64_t time,deadline;
    uint32_t flash_address;uint8_t flash_command;
    uint16_t touch_shift;uint8_t touch_command;
    DevTouch touch;
    unsigned virtual_settings,radio_valid;uint8_t user[256],radio[0x1d6];
} DevSpi;
void dev_spi_reset(DevSpi*);
/* DS Lite pen signal between serial conversions. */
int dev_spi_pen_irq_low(const DevSpi*);
/* Original sparse configuration data only; no firmware code/image. */
void dev_spi_enable_virtual_settings(DevSpi*);
int dev_spi_set_radio_data(DevSpi*,const uint8_t*,unsigned);
int dev_spi_address(uint32_t);
DevSpiResult dev_spi_read(const DevSpi*,unsigned,uint32_t,unsigned,uint32_t*);
DevSpiResult dev_spi_write(DevSpi*,unsigned,uint32_t,unsigned,uint32_t);
DevSpiResult dev_spi_advance(DevSpi*,uint64_t,uint32_t*);
#endif

/* Original bounded data adapter to the external MIT nonbootable-data generator.
 * Only header calibration bytes2A..1FF survive; no executable firmware range,
 * access-point credentials or upstream user-settings data is exposed. */
#include "dev_flash.h"
extern "C" {
#include "dev_spi.h"
}
#include "generated_firmware.h"
int dev_flash_enable_radio(DevSpi* spi){
    if(!spi)return 0;
    const uint8_t identity[]={0x02,0x49,0x56,0x41,0x4c,0x01};
    const auto generated=nds_generate_firmware(identity);
    return generated.size()>=0x200 && dev_spi_set_radio_data(spi,generated.data()+0x2a,0x1d6);
}

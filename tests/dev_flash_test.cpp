#include "dev_flash.h"
extern "C" {
#include "dev_spi.h"
}
#include <cstdio>
#include <cstdlib>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"radio data check failed line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
static DevSpi s;
static uint8_t transfer(uint8_t byte){uint32_t irq=0,value=0;
    CHECK(dev_spi_write(&s,1,0x040001c2,1,byte)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,s.time+64,&irq)==DEV_SPI_OK);
    CHECK(dev_spi_read(&s,1,0x040001c2,1,&value)==DEV_SPI_OK);return static_cast<uint8_t>(value);
}
int main(){
    dev_spi_reset(&s);CHECK(dev_flash_enable_radio(&s));CHECK(s.radio_valid && !s.virtual_settings);
    dev_spi_enable_virtual_settings(&s);
    auto field=[](unsigned a){return s.radio[a-0x2a];};
    CHECK(field(0x2c)==0x38 && field(0x2d)==1 && field(0x40)==3);
    static const uint8_t mac[]={2,0x49,0x56,0x41,0x4c,1};for(unsigned i=0;i<6;++i)CHECK(field(0x36+i)==mac[i]);
    CHECK(field(0x3c)==0xfe && field(0x3d)==0x3f);
    uint32_t crc=0;for(unsigned a=0x2c;a<0x164;++a){crc^=field(a);for(unsigned b=0;b<8;++b)crc=(crc>>1)^((crc&1u)?0xa001u:0u);}
    CHECK((field(0x2a)|(uint32_t(field(0x2b))<<8))==crc);
    CHECK(dev_spi_write(&s,1,0x040001c0,2,0x8900)==DEV_SPI_OK);
    transfer(3);transfer(0);transfer(0);transfer(0x2a);
    for(unsigned a=0x2a;a<0x200;++a)CHECK(transfer(0)==field(a));
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_OK);uint32_t irq;
    CHECK(dev_spi_advance(&s,s.time+64,&irq)==DEV_SPI_FIRMWARE_DATA && s.flash_address==0x200);
    CHECK(s.user[6]=='I' && s.user[0x1a]==7 && s.user[0x72]==5 && s.user[0x73]==0x78);
    CHECK(!dev_spi_set_radio_data(&s,nullptr,0x1d6));CHECK(!dev_spi_set_radio_data(&s,s.radio,1));
    dev_spi_reset(&s);CHECK(!s.radio_valid);CHECK(!dev_flash_enable_radio(nullptr));
    std::printf("PASS: %u authored radio-data checks\n",checks);return 0;
}

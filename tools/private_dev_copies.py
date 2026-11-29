"""Small host glue for explicit private copied-code diagnostics and bank linking."""
from private_overlay_source import MAX_OVERLAY_BYTES
def copied_target_allowed(cpu,start,pc,size,overlay=False):
    end=start+size
    main_overlay=overlay and cpu==0 and 0x02000000<=start<0x02400000
    if not 8<=size<=(MAX_OVERLAY_BYTES if main_overlay else 32768 if overlay else 16384):return False
    return ((cpu==0 and any(lo<=start<=pc<end<=hi for lo,hi in ((0,0x02000000),(0x02000000,0x02400000)))) or
            (cpu==1 and any(lo<=start<=pc<end<=hi for lo,hi in ((0x02000000,0x03000000),(0x03000000,0x04000000)))))

def copied_config_sources(package,extra,cpu,source_start,runtime_start,image_load,initial_bytes):
    """Deduplicate the same initial-image source mapping, never other overlays."""
    delta=source_start-runtime_start
    result=[package/('cpu%d.toml'%cpu)] if not delta else []
    for bank in extra:
        if bank['cpu']!=cpu or bank.get('source_kind') not in (None,'loader_image_copy','resident_initial_image'):continue
        if bank['source_start']-bank['runtime_start']!=delta:continue
        offset=bank['source_start']-image_load;size=bank['size']
        if offset<0 or size<=0 or offset+size>len(initial_bytes):raise ValueError('previous copied compiler source outside initial CPU image')
        if (package/(bank['id']+'.bin')).read_bytes()!=initial_bytes[offset:offset+size]:raise ValueError('previous copied compiler source differs from initial CPU image')
        result.append(package/(bank['id']+'.toml'))
    return result

def enable_copy_diagnostic(main):
    if '#include "dev_frontier.h"' not in main:main=main.replace('#include "dev_boot.h"','#include "dev_boot.h"\n#include "dev_frontier.h"\n#include <stdlib.h>')
    if 'static void private_copy_diagnostic(' not in main:
        callback='''static void private_copy_diagnostic(unsigned cpu,uint32_t pc,unsigned thumb,uint32_t runtime,uint32_t source,size_t size){
 if(!dev_copy_write_requested(cpu,pc,thumb,runtime,source,size)){fprintf(stderr,"Private copy diagnostic failed\\n");exit(86);}
}
'''
        main=main.replace('static DevBootProfile p;',callback+'static DevBootProfile p;')
    if 'p.missing_copy=' not in main:main=main.replace('p.name=','p.missing_copy=dev_copy_requested()?private_copy_diagnostic:NULL;p.name=',1)
    if 'p.cycle_scheduler=' not in main:main=main.replace('p.name=','p.cycle_scheduler=1;p.name=',1)
    if 'p.empty_gba_slot=' not in main:main=main.replace('p.name=','p.empty_gba_slot=1;p.name=',1)
    if 'p.native_irq=' not in main:main=main.replace('p.name=','p.native_irq=1;p.name=',1)
    if 'p.copy_source_image[' not in main:main=main.replace('p.name=','p.copy_source_image[0]=1;p.copy_source_image[1]=2;p.name=',1)
    if 'p.virtual_spi_settings=' not in main:main=main.replace('p.name=','p.virtual_spi_settings=1;p.name=',1)
    return main.replace('{0x03000000,0x8000,3,3}','{0x03000000,0x8000,3,7}')

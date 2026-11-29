"""Conservative register load/store copy evidence, independent of byte matches.

Only a word loaded from the immutable main snapshot and stored from an unchanged
data register receives a mapping. Pointer arithmetic may intervene. No ownership claim.
"""
import struct
from arm9_init_reference import condition


def copied_word_sources(events,image,base):
    current=None;pending=None;load_register=None;origins={};mapping={};values={}
    for event in events:
        kind=event['kind']
        if kind=='instruction':
            current=event;word=event['raw'];pending=None;load_register=None
            if 'flags' not in event:origins.clear();continue
            if not condition(word>>28,event['flags']):continue
            if word&0x0fff0fff in (0x010f0000,0x014f0000):origins.pop((word>>12)&15,None)
            elif word&0x0fb0fff0==0x0120f000 or word&0x0fb0f000==0x0320f000:
                if (word>>16)&1:
                    for register in range(8,15):origins.pop(register,None)
            elif word&0x0e500000 in (0x04000000,0x04100000):
                rd=(word>>12)&15;rn=(word>>16)&15
                if word&(1<<20):origins.pop(rd,None);load_register=rd
                elif rd in origins:pending=(*origins[rd],event['pc'])
                if word&(1<<21) or not word&(1<<24):
                    origins.pop(rn,None)
                    if rn==load_register:load_register=None
            elif word&0x0c000000==0 and (word&(1<<25) or word&0x90!=0x90):
                if (word>>21)&15 not in (8,9,10,11):origins.pop((word>>12)&15,None)
            elif word&0x0e000000==0x0a000000:
                if word&(1<<24):origins.pop(14,None)
            else:origins.clear()
        elif kind=='read' and current:
            a=event['address']
            if load_register is not None and event['width']==4 and base<=a<=base+len(image)-4 and not any(a+i in values for i in range(4)) and struct.unpack_from('<I',image,a-base)[0]==event['value']:
                origins[load_register]=(a,event['value'],current['pc'])
        elif kind=='write':
            a=event['address'];width=event['width'];v=event['value']
            # Any store invalidates earlier provenance for the overwritten bytes.
            for i in range(width):mapping.pop(a+i,None);values[a+i]=(v>>(8*i))&255
            if pending is not None and width==4 and pending[1]==(v&0xffffffff):
                for i in range(4):mapping[a+i]={'source':pending[0]+i,'load_pc':pending[2],'store_pc':pending[3]}
            pending=None
    return mapping,values

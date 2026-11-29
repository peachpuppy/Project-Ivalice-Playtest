"""ARMv4T operand/flow admission metadata, never instruction execution.

Used only after independently establishing a path and its runtime bytes.
No decoder/finder result establishes function ownership or boot reachability.
"""
from arm7_admission_rules import ALL,C,CONDITION


def metadata(word):
    if type(word) is not int or not 0<=word<=0xffffffff or word>>28==15:
        raise ValueError('unsupported ARM encoding')
    reads=writes=0;kind='data';need=CONDITION[word>>28];memory=0;registers=0
    def source(r):
        nonlocal reads
        if r!=15:reads|=1<<r # PC is checked independently at every entry.
    def op2():
        nonlocal need
        if not word&(1<<25):
            source(word&15)
            if word&(1<<4):
                if word&(1<<7):raise ValueError('unsupported operand encoding')
                source((word>>8)&15)
            if word&0xff0==0x60:need|=C
    if word&0x0fbf0fff==0x010f0000:
        if word&(1<<22):raise ValueError('saved status unsupported')
        need|=ALL;writes=1<<((word>>12)&15);kind='mrs'
    elif word&0x0fb0fff0==0x0120f000 or word&0x0fb0f000==0x0320f000:
        if word&(1<<22) or (word>>16)&15 not in (1,9,15):raise ValueError('unsupported status write')
        op2();kind='msr'
    elif word&0x0e000000==0x0a000000:
        kind='call' if word&(1<<24) else 'branch'
        if kind=='call':source(13);writes=1<<14
    elif word&0x0ffffff0==0x012fff10:
        source(word&15);kind='return' if word&15==14 else 'tail';source(13)
    elif word&0x0fb00ff0==0x01000090:
        rn=(word>>16)&15;rd=(word>>12)&15;rm=word&15
        if max(rn,rd,rm)>=13 or rn in (rd,rm):raise ValueError('unsupported exchange register combination')
        source(rn);source(rm);writes=1<<rd;kind='exchange';memory=1 if word&(1<<22) else 4
    elif word&0x0e000000==0x08000000:
        rn=(word>>16)&15;registers=word&0xffff;source(rn)
        if not registers or word&(1<<22) or word&(1<<21) and registers&(1<<rn):
            raise ValueError('unsupported block encoding')
        if word&(1<<20):
            writes=registers;kind='return' if registers&0x8000 else 'load_block'
        else:
            if registers&0x8000:raise ValueError('stored PC unsupported')
            # Unknown values may only be preserved by a checked SP save.
            if rn!=13:reads|=registers
            kind='save_block' if rn==13 else 'store_block'
        if word&(1<<21):writes|=1<<rn
        if kind=='return' and rn!=13:raise ValueError('nonstack block return')
        memory=4
    elif word&0x0e0000f0==0x000000b0:
        rn=(word>>16)&15;rd=(word>>12)&15;source(rn)
        if not word&(1<<22):source(word&15)
        if word&(1<<20):writes|=1<<rd;kind='load'
        else:source(rd);kind='store'
        if word&(1<<21) or not word&(1<<24):writes|=1<<rn
        memory=2
    elif word&0x0c000000==0x04000000:
        rn=(word>>16)&15;rd=(word>>12)&15;source(rn)
        if rd==15:raise ValueError('single memory PC unsupported')
        if word&(1<<25):
            source(word&15)
            if word&(1<<4):raise ValueError('register shifted memory unsupported')
            if word&0xff0==0x60:need|=C
        if word&(1<<20):writes|=1<<rd;kind='load'
        else:source(rd);kind='store'
        if word&(1<<21) or not word&(1<<24):writes|=1<<rn
        memory=1 if word&(1<<22) else 4
    elif word&0x0fc000f0==0x00000090:
        if word&(1<<20):raise ValueError('flag-setting multiply unsupported')
        source(word&15);source((word>>8)&15)
        if word&(1<<21):source((word>>12)&15)
        writes=1<<((word>>16)&15)
    elif word&0x0c000000==0 and (word&(1<<25) or word&0x90!=0x90):
        opcode=(word>>21)&15
        if opcode in (8,9,10,11) and not word&(1<<20):raise ValueError('unsupported status encoding')
        if opcode not in (13,15):source((word>>16)&15)
        if opcode in (5,6,7):need|=C
        op2()
        if opcode not in (8,9,10,11):writes=1<<((word>>12)&15)
    else:raise ValueError('unsupported ARM operation/service')
    if writes&0x8000 and kind!='return':raise ValueError('computed PC unsupported')
    return {'reads':reads,'writes':writes&0x7fff,'flags_required':need,
            'kind':kind,'memory_width':memory,'register_list':registers}


def require_inputs(word,known,flags_known):
    m=metadata(word)
    if m['flags_required']&~flags_known:raise ValueError('unknown predicate/carry/status')
    if m['reads']&~known:raise ValueError('unknown instruction input')
    return m

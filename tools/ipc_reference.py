"""Independent list-based IPC expectation builder; not a native runtime.

Starting queues, controls and pending flags are explicit test parameters. No
firmware/default state or peer response is inferred from them.
"""
from copy import deepcopy


class IpcReference:
    def __init__(self,seed):
        self.validate(seed)
        self.s=deepcopy(seed);self.trace=[]
        self.queues=[[seed['queue'][c][(seed['head'][c]+i)%16] for i in range(seed['count'][c])] for c in range(2)]
    @staticmethod
    def validate(s):
        if s.get('known')!=0x49504331:raise ValueError('unknown IPC state')
        for key in ('queue','count','head','last_received','control','sync','interrupt_flags','interrupt_enable','master_enable'):
            if not isinstance(s.get(key),list) or len(s[key])!=2:raise ValueError('invalid IPC state shape')
        for c in range(2):
            if not isinstance(s['queue'][c],list) or len(s['queue'][c])!=16:raise ValueError('invalid IPC queue shape')
            values=s['queue'][c]+[s[k][c] for k in ('count','head','last_received','control','sync','interrupt_flags','interrupt_enable','master_enable')]
            if any(type(v) is not int or not 0<=v<=0xffffffff for v in values):raise ValueError('invalid IPC state value')
            if s['count'][c]>16 or s['head'][c]>=16 or s['control'][c]&~0xc404 or s['sync'][c]&~0x4f00 or s['master_enable'][c]>1:raise ValueError('invalid IPC state')
        if any(type(s.get(k)) is not int or not 0<=s[k]<=0xffffffff for k in ('events','event_limit')) or not s['event_limit'] or s['events']>s['event_limit']:raise ValueError('invalid IPC budget')
    def conditions(self):
        return [(bool(self.s['control'][c]&4) and not self.queues[c],bool(self.s['control'][c]&0x400) and bool(self.queues[c^1])) for c in range(2)]
    def access(self,c,a,w,value=None):
        self.validate(self.s);s=self.s;writing=value is not None
        if type(c) is not int or c not in (0,1):raise ValueError('unsupported IPC CPU')
        valid=((a in (0x04000180,0x04000184) and w==2) or (a==0x04000208 and w in (2,4)) or
            (a in (0x04000210,0x04000214) and w==4) or (a==(0x04000188 if writing else 0x04100000) and w==4))
        if not valid:raise ValueError('unsupported IPC port/width')
        if writing and (type(value) is not int or not 0<=value<=0xffffffff):raise ValueError('invalid IPC value')
        if writing and ((a==0x04000184 and value&~0xc70f) or (a==0x04000180 and value&~0x6f0f) or (a==0x04000208 and value not in (0,1))):raise ValueError('unsupported IPC value')
        if s['events']>=s['event_limit']:raise ValueError('IPC event limit')
        before=self.conditions();peer=c^1
        if a in (0x04000180,0x04000184) and w!=2:raise ValueError('unsupported IPC width')
        if a==0x04000208 and w not in (2,4):raise ValueError('unsupported IME width')
        if a in (0x04000210,0x04000214,0x04000188,0x04100000) and w!=4:raise ValueError('unsupported IPC width')
        if writing:
            if a==0x04000184:
                if value&~0xc70f:raise ValueError('unsupported FIFO control')
                if value&8:self.queues[c]=[];s['head'][c]=0;s['last_received'][peer]=0
                s['control'][c]=(value&0x8404)|((s['control'][c]&0x4000) if not value&0x4000 else 0)
            elif a==0x04000208:
                if value not in (0,1):raise ValueError('unsupported IME value')
                s['master_enable'][c]=value
            elif a==0x04000210:s['interrupt_enable'][c]=value
            elif a==0x04000214:s['interrupt_flags'][c]&=~value
            elif a==0x04000180:
                if value&~0x6f0f:raise ValueError('unsupported sync request')
                s['sync'][c]=value&0x4f00
                if value&0x2000 and s['sync'][peer]&0x4000:s['interrupt_flags'][peer]|=1<<16
            elif a==0x04000188:
                if s['control'][c]&0x8000:
                    if len(self.queues[c])==16:s['control'][c]|=0x4000
                    else:
                        s['queue'][c][(s['head'][c]+len(self.queues[c]))%16]=value
                        self.queues[c].append(value)
            else:raise ValueError('unsupported IO write')
        else:
            if a==0x04000184:value=s['control'][c]|(int(not self.queues[c]))|(int(len(self.queues[c])==16)<<1)|(int(not self.queues[peer])<<8)|(int(len(self.queues[peer])==16)<<9)
            elif a==0x04000208:value=s['master_enable'][c]
            elif a==0x04000210:value=s['interrupt_enable'][c]
            elif a==0x04000214:value=s['interrupt_flags'][c]
            elif a==0x04000180:value=s['sync'][c]|((s['sync'][peer]>>8)&15)
            elif a==0x04100000:
                if self.queues[peer]:
                    value=self.queues[peer][0];s['last_received'][c]=value
                    if s['control'][c]&0x8000:self.queues[peer].pop(0);s['head'][peer]=(s['head'][peer]+1)%16
                else:value=s['last_received'][c];s['control'][c]|=0x4000
            else:raise ValueError('unsupported IO read')
        after=self.conditions()
        for cpu in range(2):
            for i,bit in enumerate((17,18)):
                if after[cpu][i] and not before[cpu][i]:s['interrupt_flags'][cpu]|=1<<bit
            s['count'][cpu]=len(self.queues[cpu])
        s['events']+=1
        self.trace.append([int(writing),c,a,w,value]);return value


def parameter_seed(index):
    """Deliberately nonempty queues and nonzero pending flags; authored values."""
    return dict(known=0x49504331,queue=[[0xa1000000+16*index+i for i in range(16)],[0xb2000000+16*index+i for i in range(16)]],
        count=[16 if index==0 else 3,1 if index==0 else 16],head=[3,5],last_received=[0x12121212,0x34343434],
        control=[0x4000 if index==0 else 0xc404,0x8004],sync=[0,0],
        interrupt_flags=[0x100 if index==0 else 0x60080,0x8000],interrupt_enable=[0x12345678,0x40000],master_enable=[0,0],events=0,event_limit=256)

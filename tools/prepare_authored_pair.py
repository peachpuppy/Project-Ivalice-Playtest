"""Write authored-only C fixtures/expectations; safe for hosted CMake checks."""
import argparse
import json
from pathlib import Path
from arm9_pair_reference import evaluate,input_cases,STACK_BASE,STACK_SIZE,STACK_TOP,RETURN_PC
from probe_arm9_function import abi_globals

CALLER_ADDRESS=0x02010000
CALLEE_ADDRESS=0x02010040
CALLER=[0xE92D4010,0xE1A04000,0xEB00000C,0xE0800004,0xE8BD8010]
CALLEE=[0xE0800001,0xE12FFF1E]


def vector(values):return '{'+','.join('0x{:08X}u'.format(v) for v in values)+'}'


def prepare(folder,runtime_header,caller,callee,caller_address,callee_address):
    """Caller must enforce private path policy before using original inputs."""
    folder.mkdir(parents=True,exist_ok=True)
    cases=[];lines=[]
    for inputs,flags in input_cases():
        result=evaluate(caller,callee,caller_address,callee_address,inputs,flags)
        if len(result['events'])!=3:raise ValueError('Only a single-call pair admitted by this harness')
        events=['{'+','.join([str(e['kind'])+'u',str(e['target'])+'u',str(e['depth'])+'u',vector(e['registers']),str(e['flags'])+'u'])+'}' for e in result['events']]
        fields=[vector(inputs),str(flags)+'u',vector(result['registers']),vector(result['stack']),
                '{'+','.join(events)+'}',str(len(events))+'u',str(result['reads'])+'u',str(result['writes'])+'u',str(result['instructions'])+'u']
        lines.append('{'+','.join(fields)+'},')
        cases.append({'inputs':inputs,'flags':flags,'expected':result})
    return_pc=caller_address+4*(next(i for i,w in enumerate(caller) if w&0x0f000000==0x0b000000)+1)
    (folder/'pair_cases.inc').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    (folder/'reference-cases.json').write_text(json.dumps(cases,indent=2)+'\n',encoding='utf-8')
    (folder/'abi_globals.inc').write_text(abi_globals(runtime_header.read_text(encoding='utf-8')),encoding='utf-8')
    definitions={'PAIR_CALLER':caller_address,'PAIR_CALLEE':callee_address,'PAIR_CALL_RETURN':return_pc,
                 'PAIR_RETURN':RETURN_PC,'PAIR_STACK_BASE':STACK_BASE,'PAIR_STACK_SIZE':STACK_SIZE,'PAIR_STACK_TOP':STACK_TOP}
    (folder/'probe_config.h').write_text('#pragma once\nextern const NdsDispatchEntry g_dispatch_native_arm9_pair[];\nextern const unsigned g_dispatch_native_arm9_pair_len;\n'+''.join('#define {} {}u\n'.format(k,v) for k,v in definitions.items()),encoding='utf-8')
    return cases


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime-header',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    prepare(args.out,args.runtime_header,CALLER,CALLEE,CALLER_ADDRESS,CALLEE_ADDRESS)


if __name__=='__main__':main()

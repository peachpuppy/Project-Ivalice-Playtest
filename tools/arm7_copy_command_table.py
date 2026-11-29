"""Bind the observed ARM7 indexed call to its bounded, source-traced handler table."""
import hashlib
import json
import re
import struct

from entry_copy_contract import arm7_main_ram_address
from retain_private_dev_boot import checked


# These identify the reviewed ARM7 queue consumer and all its original native
# registrations. No code or table bytes are supplied by the fingerprints.
REVIEWED = {
    '.c': '8409712be06e1ef7bd89d9d3ee3ea8cbb002f4b007f35a3ae9336b4fcea1e369',
    '_dispatch.c': '65cab2dae5df8a63e335ab6da46fd77c97326c411d09132027d1e41af80f9cd3',
    '.bin': '9a8ed9b288b60d20301e8949b2a11929160935bd28865aca6880a1285837a2a3',
}
TRACE_STOP = re.compile(r'^DEV_BOOT_STOP reason=missing native code cpu=1 pc=([0-9a-f]{8}) mode=ARM instructions=\d+$', re.M)
RECENT_ARM7 = re.compile(r'^  recent cpu=1 pc=([0-9a-f]{8}) mode=(ARM|Thumb)$', re.M)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def range_origins(mapping, image, load, address, size, mirrors):
    if type(address) is not int or type(size) is not int or not 1 <= size <= 16384 or not 0 <= address <= 0x100000000-size:
        raise ValueError('bounded copied source range required')
    start = arm7_main_ram_address(address,size) if mirrors else address
    first = mapping.get(start,{}).get('source')
    if type(first) is not int or not load <= first <= load+len(image)-size:
        raise ValueError('complete image-derived range required')
    if any(mapping.get(start+i,{}).get('source') != first+i for i in range(size)):
        raise ValueError('copied source range has a gap or changed origin')
    return first, image[first-load:first-load+size]


def decode_table(read, branch, observed):
    """The register/width checks precede any use of table data as a root."""
    if type(branch) is not int or branch%4 or not 0x78<=branch<=0xffffffcf:
        raise ValueError('aligned bounded ARM dispatcher required')
    def word(pc):
        return int.from_bytes(read(pc,4),'little')
    # R5 is loaded from a PC literal before the queue loop. R10 is the event
    # halfword with its completion bit cleared. The unsigned guard skips the
    # call on out-of-range input. The native handler receives the message in R0.
    literal = word(branch-0x64)
    if literal & 0xff7ff000 != 0xe51f5000:
        raise ValueError('indexed handler table base must come from a PC literal')
    slot = branch-0x64+8 + (literal&4095)*(1 if literal & 0x800000 else -1)
    guard = word(branch-0x1c)
    if guard & 0xffffff00 != 0xe35a0000 or not 1 <= (count:=guard&255) <= 64:
        raise ValueError('small unsigned command bound required')
    required = {-0x30:0xe1d0a0b0, -0x2c:0xe31a0902, -0x28:0x13ca0902,
                -0x24:0x11a00800, -0x20:0x11a0a820, -0x18:0x2a000006,
                -0x14:0xe5896004, -0x10:0xe1c9a0b2, -0xc:0xe59d0000,
                -8:0xe795110a, -4:0xe1a0e00f, 0:0xe12fff11}
    if any(word(branch+offset)!=op for offset,op in required.items()):
        raise ValueError('reviewed indexed call shape differs')
    if slot%4:
        raise ValueError('unaligned table literal')
    table = word(slot)
    if table%4 or table > 0x100000000-count*4:
        raise ValueError('unaligned or wrapping command table')
    raw = read(table,4*count)
    targets = [target for target, in struct.iter_unpack('<I',raw)]
    if len(targets)!=count or any(target%4 for target in targets) or targets.count(observed)!=1:
        raise ValueError('one observed aligned ARM destination must corroborate the table')
    return dict(branch=branch,literal_slot=slot,table=table,table_sha256=digest(raw),
                indexed_targets=targets,observed_target=observed,observed_index=targets.index(observed))


def bind(package, run, mapping, image, load, mirrors, copies):
    run = checked(run,package)
    if run.parent != package or not re.fullmatch(r'run-[0-9]+',run.name):
        raise ValueError('a completed run of the exact input package is required')
    inputs = {name:checked(run/name,run).read_bytes() for name in ('process.json','stderr.log','native-copy.json')}
    process = json.loads(inputs['process.json'])
    stop_log = inputs['stderr.log'].decode('utf-8').replace('\r\n','\n')
    stops, recent = TRACE_STOP.findall(stop_log), RECENT_ARM7.findall(stop_log)
    if (process.get('status')!='RETURNED' or process.get('exit')!=86 or len(stops)!=1
            or not recent or recent[-1][1]!='ARM'):
        raise ValueError('completed missing ARM7 stop and last ARM caller required')
    target,branch = int(stops[0],16),int(recent[-1][0],16)
    witness = json.loads(inputs['native-copy.json'])
    if (witness.get('cpu'),witness.get('thumb'),witness.get('runtime_start'),witness.get('pc')) != (1,0,target,target):
        raise ValueError('retained live copy and actual stopped target disagree')
    size = witness.get('size')
    if type(size) is not int or not 8<=size<=16384 or size%4:
        raise ValueError('live ARM7 copy size invalid')
    origin,_ = range_origins(mapping,image,load,target,size,mirrors)
    if origin != witness.get('source_start'):
        raise ValueError('observed copy differs from traced source origin')
    owners = [b for b,_,keys in copies if all((pc,'arm') in keys for pc in range(branch-0x78,branch+0x20,4))
              and digest(checked(package/(b['id']+'.bin'),package).read_bytes())==REVIEWED['.bin']]
    owners = [b for b in owners if all(digest(checked(package/(b['id']+suffix),package).read_bytes())==value
                                      for suffix,value in REVIEWED.items())]
    if len(owners)!=1:
        raise ValueError('one reviewed emitted dispatcher and dispatch table must own the caller')
    def read(address,width):
        return range_origins(mapping,image,load,address,width,mirrors)[1]
    report = decode_table(read,branch,target)
    for address in report['indexed_targets']:
        read(address,4)
    report.update(dispatch_bank=owners[0]['id'],bank_sha256=REVIEWED,
                  run=str(run),evidence_sha256={key:digest(value) for key,value in inputs.items()},
                  live_validation_required=True)
    return report

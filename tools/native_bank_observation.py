"""Optional one-bank first-dispatch evidence; compiler-mirror bytes only."""
import hashlib
import json
import re

OBSERVATION_MIGRATION = 'native_bank_first_entry_v1'
_BANK = re.compile(r'(?:copy|wram)_cpu([01])_[0-9]+')
_ROW = re.compile(rb'([ \t]*\{0x[0-9A-Fa-f]+u,\s*[01]u,\s*)([A-Za-z_][A-Za-z_0-9]*)(,\s*&g_validation_[A-Za-z_0-9]+\},[ \t]*)')


def observe_bank(prepared, manifest, bank):
    match = _BANK.fullmatch(bank)
    if not match:
        raise ValueError('observation requires one exact copy/wram CPU bank identifier')
    cpu = int(match[1])
    banks = manifest.get('extra_banks') if isinstance(manifest, dict) else None
    if not isinstance(banks, list) or any(not isinstance(entry, dict) for entry in banks):
        raise ValueError('prepared bank metadata required for observation')
    records = [entry for entry in banks if entry.get('id') == bank]
    if len(records) != 1 or type(records[0].get('cpu')) is not int or records[0]['cpu'] != cpu:
        raise ValueError('observed bank must be uniquely registered for its matching CPU')
    names = [bank+suffix for suffix in ('.c', '_dispatch.c', '.h', '_identity.c')]
    if any(name not in prepared for name in names):
        raise ValueError('complete original generated bank inputs required')
    for name in (names[0], names[1], names[3]):
        if ('"${CMAKE_CURRENT_LIST_DIR}/'+name+'"').encode() not in prepared.get('profile.cmake', b''):
            raise ValueError('observed bank must appear in the prepared compile profile')
    source = prepared[names[1]]
    if b'DEV_NATIVE_BANK_ENTERED' in source:
        raise ValueError('observation expects original uninstrumented dispatch source')
    table = re.search(rb'(const NdsDispatchEntry g_dispatch_'+bank.encode()+rb'\[\] = \{\r?\n)(.*?)(\r?\n\};\r?\nconst unsigned g_dispatch_'+bank.encode()+rb'_len = )(\d+)u;',source,re.S)
    if not table:
        raise ValueError('known generated dispatch table grammar required')
    rows = table[2].splitlines()
    parsed = [_ROW.fullmatch(line) for line in rows]
    if not rows or any(row is None for row in parsed) or len(rows) != int(table[4]):
        raise ValueError('complete validated generated dispatch rows required')
    functions = sorted({row[2] for row in parsed})
    if any(not function.startswith(bank.encode()+b'_') for function in functions):
        raise ValueError('dispatch function must belong to the exact observed bank namespace')
    inputs = {name:hashlib.sha256(prepared[name]).hexdigest() for name in names}
    version = hashlib.sha256(json.dumps(inputs,sort_keys=True,separators=(',',':')).encode()).hexdigest()
    newline = b'\r\n' if b'\r\n' in table[1] else b'\n'
    wrappers = {function:('ivalice_observe_'+bank+'_'+str(i)).encode() for i,function in enumerate(functions)}
    added = [b'#include <stdio.h>',b'#ifndef NDS_STATIC_CPU',b'#error Native bank observation requires the existing per-CPU build identity',b'#endif',
             b'static unsigned ivalice_observe_seen;']
    for function in functions:
        added += [b'static void '+wrappers[function]+b'(void){',
                  b'    if(!ivalice_observe_seen){ivalice_observe_seen=1;',
                  ('        fprintf(stderr,"DEV_NATIVE_BANK_ENTERED bank='+bank+' version='+version+' cpu=%u pc=%08x thumb=%u\\n",(unsigned)NDS_STATIC_CPU,g_cpu.R[15],(unsigned)((g_cpu.cpsr>>5)&1u));').encode(),
                  b'        fflush(stderr);}',b'    '+function+b'();',b'}']
    replacement = newline.join(row[1]+wrappers[row[2]]+row[3] for row in parsed)
    output = source[:table.start()]+newline.join(added)+newline+table[1]+replacement+table[3]+table[4]+b'u;'+source[table.end():]
    details = dict(bank=bank,cpu=cpu,version_sha256=version,original_source_sha256=inputs,
                   dispatch_rows=len(rows),wrapped_functions=len(functions),evidence='first native dispatch-wrapper entry only')
    return output, details

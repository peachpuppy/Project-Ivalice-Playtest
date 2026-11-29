"""Closed source-shape checks for the bounded IRQ helper return; no evaluation.

Inputs are independently pinned retained facts, not an execution manifest.
This module checks encodings/topology and emits metadata only. It does not
interpret instructions or manufacture a guest state.
"""
import re
from native_arm_admission import metadata

COUNT = 25
SCOPE = {'schedules': 48, 'old_checkpoint': 188, 'additional_steps': 25,
         'additional_data': 16, 'additional_events': 5, 'local': [64, 32, 8],
         'origin': 4096, 'journal': 512, 'batch': 256, 'process_seconds': 40,
         'peer_retirements': 0, 'new_io': 0, 'idle': 0,
         'caller_instruction_after_return': False}


def check_status_emission(text, pc):
    marker = '/* %08X ' % pc
    # Generator prints uppercase source addresses in instruction comments.
    matches = list(re.finditer(re.escape(marker), text, re.I))
    if len(matches) != 1:
        raise ValueError('one source-bound MSR emission required')
    body = text[matches[0].start():].split('runtime_tick(', 1)[0]
    name = '_msrv_%08X' % pc
    start = 'uint32_t '+name+';'
    # Variable and numeric spelling are pinned to the installed emitter format.
    if start not in body:
        name = name.lower(); start = 'uint32_t '+name+';'
    prefix = '''/* COMMENTPC COMMENTPC A msr cpsr_c,r1 */
g_cpu.R[15] = CURRENT;
if (runtime_should_yield()) return;
++g_insn_count[g_nds_active];
if (g_insn_hook_armed) runtime_insn_slow();
uint32_t _cyc_TAG = 1u;
uint32_t _code_TAG = nds_code_numc(CURRENT, NDS_ARM9_CODE_K(CURRENT, 0));
uint32_t _data_TAG = 0u;
uint32_t _int_TAG = 0u;
_cyc_TAG = 1u;
_int_TAG = 0u;
'''.replace('COMMENTPC', '%08X' % pc).replace('CURRENT', '0x%08Xu' % pc).replace('TAG', name.rsplit('_', 1)[1])
    expected = prefix+'''uint32_t NAME;
NAME = g_cpu.R[1];
if ((g_cpu.cpsr & 0x1Fu) != 0x10u && ((g_cpu.cpsr ^ NAME) & 0x1Fu) == 0u) {
g_cpu.cpsr = (g_cpu.cpsr & ~0x000000FFu) | (NAME & 0x000000FFu);
} else { runtime_msr_cpsr(NAME, 1u); }
g_cpu.R[15] = NEXT;'''.replace('NAME', name).replace('NEXT', '0x%08Xu' % (pc+4))
    def compact(value):
        # Hex literal/comment letter case may vary; C identifiers remain exact.
        value = re.sub(r'0x([0-9a-fA-F]+)', lambda m: '0x'+m[1].upper(), value)
        value = re.sub(r'/\*.*?\*/', lambda m: m[0].upper(), value, flags=re.S)
        return re.sub(r'\s+', '', value)
    if body.count(start) != 1 or compact(body) != compact(expected):
        raise ValueError('unfamiliar status emission; exact inline mask255/guard/fallback required')
    return 255


def branch(pc, destination, condition=14, link=False):
    delta = destination-pc-8
    if delta % 4 or not -33554432 <= delta <= 33554428:
        raise ValueError('bounded aligned ARM branch required')
    return condition << 28 | 0x0a000000 | int(link) << 24 | (delta//4 & 0xffffff)


def literal(pc, address, register):
    delta = address-pc-8
    if not -4095 <= delta <= 4095:
        raise ValueError('bounded ARM literal required')
    return (0xe59f0000 if delta >= 0 else 0xe51f0000) | register << 12 | abs(delta)


def immediate(encoded):
    if type(encoded) is not int or not 0 <= encoded <= 4095:
        raise ValueError('ARM immediate encoding required')
    shift = 2*(encoded >> 8)
    byte = encoded & 255
    return ((byte >> shift) | (byte << ((32-shift) % 32))) & 0xffffffff


def copies(rows, saved, status):
    pairs = [((r['raw'] >> 12) & 15, r['raw'] & 15) for r in rows]
    if sorted(source for _, source in pairs) != list(range(4)):
        raise ValueError('each source argument must be copied once')
    if len({destination for destination, _ in pairs}) != 4:
        raise ValueError('distinct saved destinations required')
    for row, (destination, source) in zip(rows, pairs):
        if destination not in range(4, 12) or not saved & (1 << destination):
            raise ValueError('saved callee destination required')
        expected = (0xe1b00000 if status and source == 3 else 0xe1a00000)
        if row['raw'] != expected | destination << 12 | source:
            raise ValueError('exact unshifted argument copy/MOVS source required')
    return [list(pair) for pair in pairs]


def derive(rows, literals, stop_words, peer_pc):
    if len(rows) != COUNT or len(literals) != 2:
        raise ValueError('exact retained 25-word/two-literal route required')
    pc = [r['pc'] for r in rows]
    if any(type(x) is not int or x & 3 or not 0 <= x <= 0xfffffff7 for x in pc):
        raise ValueError('aligned bounded source PCs required')
    if len(set(pc)) != COUNT:
        raise ValueError('unique route PCs required')
    starts = (0, 4, 7, 13, 19, 20)
    if any(i not in starts and pc[i] != pc[i-1]+4 for i in range(1, COUNT)):
        raise ValueError('fixed contiguous source blocks required')
    returns = [pc[i]+4 for i in (3, 12, 19)]
    if len(set(returns)) != 3 or set(returns) & set(pc) or set(stop_words) != set(returns):
        raise ValueError('exact distinct unexecuted return sites required')
    addresses = [r['address'] for r in literals]
    if len(set(addresses)) != 2 or set(addresses) & (set(pc) | set(returns)):
        raise ValueError('separate literal locations required')
    if any(type(x) is not int or x & 3 or not 0 <= x <= 0xfffffffb for x in addresses):
        raise ValueError('aligned literal locations required')
    values = [r['source_word'] for r in literals]
    if any(type(x) is not int or not 0 <= x <= 0xffffffff for x in values) or values[1] != pc[7]:
        raise ValueError('source-bound literal veneer target required')
    words = [r['raw'] for r in rows]
    outer, nested = words[7] & 0xffff, words[13] & 0xffff
    if outer & ~0x4ff0 or not outer & 0x4000 or bin(outer).count('1') != 6:
        raise ValueError('outer LR/five-callee-register save required')
    if nested & ~0x4ff8 or nested & 0x4008 != 0x4008 or bin(nested).count('1') != 8 or nested & outer != outer:
        raise ValueError('nested LR/R3/six-callee-register save required')
    body = copies(rows[8:12], outer, False)
    child = copies(rows[14:18], nested, True)
    expected = {0: literal(pc[0], addresses[0], 1), 2: 0xe3a02000,
                3: branch(pc[3], pc[4], link=True),
                4: literal(pc[4], addresses[1], 12), 5: 0xe3a03000,
                6: 0xe12fff1c, 7: 0xe92d0000 | outer,
                12: branch(pc[12], pc[13], link=True), 13: 0xe92d0000 | nested,
                18: branch(pc[18], pc[19], condition=0),
                19: branch(pc[19], pc[20], link=True), 20: 0xe10f0000,
                21: 0xe3801080, 22: 0xe121f001,
                23: 0xe2000080, 24: 0xe12fff1e}
    if words[1] & 0xfffff000 != 0xe3a00000:
        raise ValueError('fixed caller MOV R0 immediate required')
    if any(words[i] != word for i, word in expected.items()):
        raise ValueError('source route differs from fixed IRQ-return topology')
    if type(peer_pc) is not int or peer_pc & 1 or not 0 <= peer_pc <= 0xfffffffb:
        raise ValueError('bound pending peer PC required')
    # Stops are never dispatched. Bind their exact known words, not invented NOPs.
    if any(type(w) is not int or not 0 <= w <= 0xffffffff for w in stop_words.values()):
        raise ValueError('exact retained return-site words required')
    return {'version': 1, 'pc': pc, 'stop': returns,
            'stop_word': [stop_words[x] for x in returns],
            'literal_pc': addresses, 'literal_value': values, 'peer_pc': peer_pc,
            'outer_save': outer, 'nested_save': nested,
            'body_copy': body, 'nested_copy': child,
            'caller_immediate_encoding': words[1] & 4095,
            'caller_value': immediate(words[1] & 4095),
            'words': words, 'metadata': [metadata(word) for word in words],
            'next': pc[1:4]+[pc[4]]+pc[5:7]+[pc[7]]+pc[8:13]+[pc[13]]+
                    pc[14:19]+[pc[19], pc[20]]+pc[21:25]+[returns[2]],
            'event_offsets': [3, 6, 12, 19, 24],
            'data_per_step': [1, 0, 0, 0, 1, 0, 0, 6]+[0]*5+[8]+[0]*11}


def package_c(p, origin_targets, prefix, cpu0, cpu1, symbol):
    """Deterministic immutable C bindings from an independently derived profile."""
    def vector(values): return '{'+','.join(str(x)+'u' for x in values)+'}'
    functions = [prefix+'_instruction_%08x' % pc for pc in p['pc']]
    lines = ['#include "ivalice_native_status_return.h"',
             'unsigned '+cpu0+'(void);', 'unsigned '+cpu1+'(void);']
    lines += ['extern void '+fn+'(void);' for fn in functions]
    lines.append('static const IvnTarget status_origin_targets[]={'+
                 ','.join(vector(t) for t in origin_targets)+'};')
    fields = {'version': '1u', 'variant': 'SRD_RETURN25', 'pc': vector(p['pc']),
              'stop': vector(p['stop']+[p['stop'][2]]),
              'stop_word': vector(p['stop_word']+[p['stop_word'][2]]),
              'literal_pc': vector(p['literal_pc']), 'literal_value': vector(p['literal_value']),
              'peer_pc': str(p['peer_pc'])+'u',
              'caller_imm8': str(p['caller_immediate_encoding'] & 255)+'u',
              'caller_rotate4': str(p['caller_immediate_encoding'] >> 8)+'u',
              'caller_value': str(p['caller_value'])+'u',
              'outer_save': str(p['outer_save'])+'u', 'nested_save': str(p['nested_save'])+'u',
              'function': '{'+','.join(functions)+'}', 'compiled_cpu': '{'+cpu0+','+cpu1+'}'}
    for name in ('body', 'nested'):
        fields[name+'_source'] = vector([pair[1] for pair in p[name+'_copy']])
        fields[name+'_destination'] = vector([pair[0] for pair in p[name+'_copy']])
    lines.append('static const StatusRouteProfile status_profile={'+
                 ','.join('.'+name+'='+value for name, value in fields.items())+'};')
    records = []
    for pc, word, m, fn in zip(p['pc'], p['words'], p['metadata'], functions):
        records.append('{%du,%du,%du,%du,%du,IVNA_%s,%du,%s,0}' %
                       (pc, word, m['reads'], m['writes'], m['flags_required'],
                        m['kind'].upper(), m['register_list'], fn))
    records += ['{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}' % row for row in zip(p['stop'], p['stop_word'])]
    lines.append('static const IvnArmSite status_sites[]={'+','.join(records)+'};')
    lines.append('static const IvnArmEdge status_edges[]={'+
                 ','.join(vector(pair) for pair in zip(p['pc'], p['next']))+'};')
    lines.append('const IvnStatusReturnPackage '+symbol+'={&status_profile,{status_origin_targets,%du},'%len(origin_targets)+
                 '{{0,'+cpu0+',status_sites,28,status_edges,25},{1,'+cpu1+',NULL,0,NULL,0}}};')
    return '\n'.join(lines)+'\n'

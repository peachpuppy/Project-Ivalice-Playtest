"""Two fixed source operations/exit bindings; no instruction evaluator."""
import re
from native_arm_admission import metadata
from rendered_source import rendered_form

SCOPE = {'schedules':48, 'old_checkpoint':219, 'additional_steps':2,
    'additional_data':0, 'additional_events':0, 'local':[64,32,8], 'origin':4096,
    'journal':512, 'batch':256, 'process_seconds':40, 'peer_retirements':0,
    'new_io':0, 'idle':0, 'successor_instructions':False}


def derive(record):
    entry = record.get('entry'); words = record.get('words'); stops = record.get('stop')
    if type(entry) is not int or entry & 3 or not 0 <= entry <= 0xfffffff3 or \
            type(words) is not list or len(words) != 2 or \
            any(type(w) is not int or not 0 <= w <= 0xffffffff for w in words) or \
            type(stops) is not list or len(stops) != 2:
        raise ValueError('exact aligned bounded two-site source record required')
    destination = (words[0] >> 12) & 15
    if words[0] != (0xe1b00000 | destination << 12) or not 4 <= destination <= 11 or words[1] >> 24 != 0x1a:
        raise ValueError('fixed AL unshifted MOVS result;nonlinking NE branch required')
    delta = words[1] & 0xffffff
    delta -= 0x1000000 if delta & 0x800000 else 0
    target = entry + 12 + 4 * delta
    if not 0 <= target <= 0xfffffffc:
        raise ValueError('nonwrapping source-bound branch target required')
    expected = [entry + 8, target]
    if len(set([entry, entry + 4] + expected)) != 4:
        raise ValueError('two distinct unexecuted successor stops required')
    for row, pc in zip(stops, expected):
        if type(row) is not dict or row.get('pc') != pc or row.get('dispatched') is not False or \
                type(row.get('word')) is not int or not 0 <= row['word'] <= 0xffffffff:
            raise ValueError('exact source-bound DATA stop required')
    return {'version':1, 'entry':entry, 'pc':[entry, entry+4], 'destination':destination,
        'words':words, 'stop':expected, 'stop_word':[s['word'] for s in stops],
        'metadata':[metadata(w) for w in words], 'cycle_delta':[2,2],
        'path_vectors':[[seed, path_hash(seed, [entry,entry+4])] for seed in (0,0x12345678,0x87654321,0xffffffff)],
        'result_from':'fresh actual219.R0 only; no supplied expected value'}


def path_hash(seed, pcs):
    for pc in pcs:
        seed = ((seed ^ pc) * 16777619) & 0xffffffff
    return seed


def instruction_section(text, pc):
    """Exact rendered remainder of one ARM instruction's generated function.

    This admits the pinned emitter's narrow C subset, not arbitrary C syntax.
    Comments remain in the compared text. No literals, directives, line comments
    or backslash/splice grammar is needed by these fixed emitted functions.
    """
    text = rendered_form(text)
    if type(pc) is not int or not 0 <= pc <= 0xfffffffc or pc & 3:
        raise ValueError('one aligned ARM source site required')
    marker = '/* %08X '%pc
    if text.count(marker) != 1:
        raise ValueError('one exact generated instruction marker required')
    prefix, _ = text.split(marker)
    start = prefix.rfind('\nvoid ')
    head = re.match(r'\nvoid [A-Za-z_][A-Za-z_0-9]*\(void\) \{\n', text[start:]) if start >= 0 else None
    if not head: raise ValueError('exact generated function declaration required')
    opening = start + head.end() - 2
    depth = 0; index = opening; end = None
    while index < len(text):
        if text.startswith('/*', index):
            close = text.find('*/', index + 2)
            if close < 0 or '/*' in text[index+2:close]:
                raise ValueError('complete nonnested generated comment required')
            index = close + 2; continue
        if text.startswith('//', index) or text.startswith('*/', index) or text[index] in '\"\'\\#':
            raise ValueError('unsupported generated literal/directive/comment/splice grammar')
        if text[index] == '{': depth += 1
        if text[index] == '}':
            depth -= 1
            if depth == 0: end = index; break
        index += 1
    if end is not None:
        at = len(prefix)
        marker_end = text.find('*/', at + 2) + 2
        exact = re.fullmatch(r'/\* %08X  %08x A [^\n]* \*/'%(pc,pc), text[at:marker_end])
        if not exact or text[marker_end:marker_end+1] != '\n' or not opening < at < end or text[end:end+2] != '}\n':
            raise ValueError('exact single ARM marker/function boundary required')
        preamble = ("\n    if (g_cpu.R[15] != 0x%08Xu) {\n"
                    "        switch (g_cpu.R[15]) {\n"
                    "            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;\n"
                    "        }\n    }\nL_%08X:\n    ") % (pc,pc)
        if text[opening+1:at] != preamble:
            raise ValueError('exact single-site generated entry guard/label required')
        function = text[opening:end+1]
        if len(re.findall(r'/\* [0-9A-F]{8}  [0-9a-f]{8} [AT] ', function)) != 1:
            raise ValueError('one instruction per compared function required')
        body_start = marker_end  # Retain the first closing comment's immediate newline.
        return text[body_start:end+1]
    raise ValueError('complete generated function terminator required')


def replace_instruction_addresses(section, pairs):
    """Only the pinned emitter's declared PC literal/tag renderings may vary.

    Code literals have an uppercase eight-digit spelling and u suffix; emitter
    fall-through comments use uppercase without u; identifier tags use uppercase.
    Keep all other rendering exact, including operators and separators.
    """
    def literal(match):
        value = int(match[1], 16)
        if value not in pairs: return match[0]
        return ('0x%08Xu' if match[2] else '0x%08X') % pairs[value]
    section = re.sub(r'0x([0-9a-fA-F]{8})(u?)', literal, section)
    return re.sub(r'(?<=_)[0-9A-F]{8}(?![0-9a-fA-F])',
                  lambda m: '%08X'%pairs.get(int(m[0],16),int(m[0],16)), section)


def check_private_emission(body, reference, profile):
    if profile['stop'][1] <= profile['entry']:
        raise ValueError('current authenticated forward-edge emission template only')
    replacements = {0x1000:profile['entry'],0x1004:profile['entry']+4,
                    0x1008:profile['stop'][0],0x1040:profile['stop'][1]}
    for pc, ref in zip(profile['pc'], (0x1000,0x1004)):
        expected = instruction_section(reference, ref)
        expected = replace_instruction_addresses(expected, replacements)
        expected = expected.replace('g_cpu.R[6]', 'g_cpu.R[%d]'%profile['destination'])
        if instruction_section(body, pc) != expected:
            raise ValueError('private complete semantic/timing/branch body differs from checked authored form')


def package_c(p, origin, peer_names):
    vector = lambda values:'{'+','.join(str(x)+'u' for x in values)+'}'
    functions = ['result_classification_arm9_instruction_%08x'%pc for pc in p['pc']]
    lines = ['#include "ivalice_native_result_classification.h"',
             '#include "ivalice_native_caller_exchange.h"',
             'extern const IvnCallerExchangePackage ivn_caller_exchange_package;',
             'unsigned result_classification_arm9_static_cpu(void);']
    lines += ['unsigned '+n+'_static_cpu(void);' for n in peer_names]
    lines += ['extern void '+n+'(void);' for n in functions]
    lines += ['static unsigned classification_peer_cpu(void){return ('+
              '||'.join(n+'_static_cpu()!=1u' for n in peer_names)+')?2u:1u;}']
    lines += ['static const IvnTarget classification_origin[]={'+','.join(vector(t) for t in origin)+'};']
    lines += ['static const IvnResultClassificationProfile classification_profile={1,%du,%du,%s,%s,{%s},{result_classification_arm9_static_cpu,classification_peer_cpu}};'%
        (p['entry'],p['destination'],vector(p['stop']),vector(p['stop_word']),','.join(functions))]
    sites = ['{%du,%du,%du,%du,%du,IVNA_%s,0,%s,0}'%(pc,w,m['reads'],m['writes'],m['flags_required'],m['kind'].upper(),fn)
        for pc,w,m,fn in zip(p['pc'],p['words'],p['metadata'],functions)]
    sites += ['{%du,%du,0,0,0,IVNA_DATA,0,NULL,0}'%pair for pair in zip(p['stop'],p['stop_word'])]
    edges = [[p['entry'],p['entry']+4]]+[[p['entry']+4,pc] for pc in p['stop']]
    lines += ['static const IvnArmSite classification_sites[]={'+','.join(sites)+'};',
              'static const IvnArmEdge classification_edges[]={'+','.join(vector(t) for t in edges)+'};']
    for seed, expected in p['path_vectors']:
        lines += ['_Static_assert(((((%du^%du)*16777619u)^%du)*16777619u)==%du,"independent private path oracle");'%
                  (seed,p['entry'],p['entry']+4,expected)]
    lines += ['const IvnResultClassificationPackage ivn_result_classification_package={&classification_profile,classification_origin,%du,ivn_caller_exchange_package.bank,{{0,result_classification_arm9_static_cpu,classification_sites,4,classification_edges,3},{1,classification_peer_cpu,NULL,0,NULL,0}}};'%len(origin)]
    return '\n'.join(lines)+'\n'

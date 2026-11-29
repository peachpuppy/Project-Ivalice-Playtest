"""Verify one observed-overlay preparation step separating an actual stop from a new parent."""
from arm9_inline_switch_patterns import CALLBACK_PATTERNS
import json
import re

import private_overlay_source as overlay
from retain_private_dev_boot import checked


IDENTITY = ('overlay_table_index','overlay_id','file_id','overlay_sha256','runtime_start','size','source_rom_offset')


def bind_lineage(parent, origin, run, evidence, root, *, required=None):
    """Return a reproducible receipt. Retention supplies required() to keep the inputs."""
    def read(path):
        path = checked(path, root)
        return (required(path) if required else path).read_bytes()

    if (parent == origin or parent.parent != root or origin.parent != root
            or run.parent != origin or not re.fullmatch(r'run-[0-9]+', run.name)
            or evidence.parent != origin):
        raise ValueError('original run and observation sidecar in the immediate predecessor required')
    prior_bytes = read(origin/'preparation.json')
    selected_bytes = read(parent/'preparation.json')
    old, new = json.loads(prior_bytes), json.loads(selected_bytes)
    if not isinstance(old,dict) or not isinstance(new,dict):
        raise ValueError('retained preparation manifests must be objects')
    operation = new.get('current_preparation_operation')
    if operation == 'observed_overlay_cfg':
        sidecar = parent/'observed-overlay-root.json'
        status, schema = 'OBSERVED_OVERLAY_CFG_GENERATED_NOT_RUN', 'ivalice-observed-overlay-root-v1'
    elif operation == 'inline_switch_batch':
        sidecar = parent/'inline-switch-batch.json'
        status, schema = 'INLINE_SWITCH_BATCH_GENERATED_NOT_RUN', 'ivalice-inline-switch-batch-v1'
    else:
        raise ValueError('verified direct observed-overlay or inline-switch extension required')
    sidecar_bytes = read(sidecar)
    direct = json.loads(sidecar_bytes)
    previous_sha = overlay.sha256(prior_bytes)
    banks = new.get('extra_banks')
    prior_banks = old.get('extra_banks')
    if (not isinstance(direct,dict) or not isinstance(prior_banks,list) or not isinstance(banks,list)
            or new.get('status') != status or direct.get('schema') != schema
            or direct.get('parent') != str(origin) or direct != new.get(operation)):
        raise ValueError('verified direct observed-overlay or inline-switch extension required')
    if operation == 'inline_switch_batch':
        if direct.get('parent_preparation_sha256') != previous_sha:
            raise ValueError('direct inline-switch parent digest differs')
        groups = direct.get('groups')
        kind = ('static_field_callback_cfg_entry' if direct.get('case_pattern') in CALLBACK_PATTERNS
                else 'inline_switch_case_cfg_entry')
    else:
        if direct.get('parent_preparation_sha256', previous_sha) != previous_sha:
            raise ValueError('direct observed-overlay parent digest differs')
        groups = [direct]
        kind = 'observed_frontier_cfg_entry'
    additions = banks[len(prior_banks):]
    if not isinstance(groups,list) or not groups or len(groups) != len(additions):
        raise ValueError('direct extension appended bank count differs')
    for number,(appended,group) in enumerate(zip(additions,groups),len(prior_banks)):
        if not isinstance(appended,dict) or not isinstance(group,dict):
            raise ValueError('direct extension bank and group required')
        identity = group.get('identity')
        name = 'copy_cpu0_%d' % number
        if (not isinstance(identity,dict) or not all(k in identity for k in IDENTITY)
                or appended.get('root_evidence_kind') != kind or appended.get('cpu') != 0
                or appended.get('source_kind') != 'owned_rom_overlay' or appended.get('id') != name
                or (operation == 'inline_switch_batch' and group.get('id') != name)
                or appended.get('evidence') != str(sidecar)
                or any(appended.get(k) != identity[k] for k in IDENTITY)
                or appended.get('source_start') != identity['source_rom_offset']
                or type(appended.get('entry_count')) is not int or appended['entry_count'] <= 0
                or appended['entry_count'] != group.get('added_dispatch_entries')):
            raise ValueError('direct extension appended bank binding differs')
        added_payload = read(parent/(name+'.bin'))
        if len(added_payload) != identity['size'] or overlay.sha256(added_payload) != identity['overlay_sha256']:
            raise ValueError('direct extension bank payload differs')
    # Preserve every inherited field, including the entire ordered bank prefix.
    inherited = dict(new, extra_banks=banks[:len(prior_banks)])
    for field in ('status',operation,'current_preparation_operation'):
        if field in old:
            inherited[field] = old[field]
        else:
            inherited.pop(field, None)
    if json.dumps(inherited, sort_keys=True) != json.dumps(old, sort_keys=True):
        raise ValueError('direct extension changed retained preparation metadata or bank prefix')
    header, image = read(origin/'boot_header.bin'), read(origin/'image0.bin')
    if (old.get('ROM_sha256') != overlay.ROM_SHA256 or len(header) != 0x170
            or read(parent/'boot_header.bin') != header or read(parent/'image0.bin') != image
            or not isinstance(old.get('boot_header'),dict) or old['boot_header'].get('sha256') != overlay.sha256(header)
            or not image or len(image) != old['images'][0]['bytes']):
        raise ValueError('direct extension ROM, header or ARM9 image differs')
    observed = json.loads(read(evidence))
    if not isinstance(observed,dict) or observed.get('origin_run') != str(run) or not all(k in observed for k in IDENTITY):
        raise ValueError('original run and exact observed overlay identity required')
    # Keep and compare the banks that contribute to this particular registration
    # union. Legacy registrations without table indices undergo the ordinary
    # unique table binding in exact_overlay_keys().
    registrations = {}
    for index,bank in enumerate(banks):
        if (bank.get('cpu') != 0 or bank.get('source_kind') != 'owned_rom_overlay'
                or any(bank.get(k) != observed[k] for k in IDENTITY if k != 'overlay_table_index')
                or bank.get('overlay_table_index',observed['overlay_table_index']) != observed['overlay_table_index']):
            continue
        name = bank['id']
        if not re.fullmatch(r'copy_cpu0_[0-9]+', name):
            raise ValueError('unexpected ARM9 overlay bank identifier')
        raw = read(parent/(name+'.bin'))
        dispatch = read(parent/(name+'_dispatch.c'))
        if overlay.sha256(raw) != observed['overlay_sha256']:
            raise ValueError('registered overlay payload differs')
        if index < len(prior_banks) and (read(origin/(name+'.bin')) != raw
                                         or read(origin/(name+'_dispatch.c')) != dispatch):
            raise ValueError('retained predecessor overlay registration changed')
        registrations[name] = overlay.sha256(dispatch)
    files = [run/'process.json', run/'stderr.log', evidence]
    if (run/'native-copy.json').exists():
        files.append(run/'native-copy.json')
    return dict(observation_package=str(origin), observation_preparation_sha256=previous_sha,
                parent_preparation_sha256=overlay.sha256(selected_bytes),
                extension_sha256=overlay.sha256(sidecar_bytes), arm9_image_sha256=overlay.sha256(image),
                header_sha256=overlay.sha256(header), registration_sha256=registrations,
                evidence_sha256={str(path.relative_to(origin)):overlay.sha256(read(path)) for path in files})

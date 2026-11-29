"""Frozen keysets for the accepted 2026-11-02 post-sync evidence profile.

Independently enumerated from the public native source declarations and legacy
import graph, corroborated against the retained checkpoint. Never derive expected
sets from supplied evidence, today's enlarged closure, counts or hash values.
Hashes still come from the bound historical records and require actual bytes.
"""
from pathlib import Path
import re

PROFILE='retained-post-sync-20261102-04-v1'
PUBLIC=frozenset({
    'CMakeLists.txt','CMakePresets.json','tests/arm9_init_harness.c',
    'tests/native_sync_harness.c','tests/native_delay_harness.c','tests/native_protocol_harness.c',
    'runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
    'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h',
    'runtime/ivalice_native_schedule.c','runtime/ivalice_native_schedule.h',
    'runtime/ivalice_native_journal.c','runtime/ivalice_native_journal.h',
    'runtime/ivalice_native_handoff.h','runtime/ivalice_native_sync_case.h',
    'runtime/ivalice_native_delay_case.h','runtime/ivalice_native_protocol_case.h',
    'runtime/ivalice_ipc.c','runtime/ivalice_ipc.h','tools/prepare_authored_cpu_banks.py',
    'tools/run_native_protocol.py','runtime/ivalice_native_segment.c','runtime/ivalice_native_segment.h',
    'runtime/ivalice_native_post_sync_case.h','tests/native_post_sync_harness.c',
    'tests/native_port_delay_test.c','tools/prepare_native_post_sync.py','tools/run_native_post_sync.py'})
ANALYSIS=frozenset({
    'tools/arm7_admission_rules.py','tools/arm9_callback_analysis.py','tools/arm9_certificate_inputs.py',
    'tools/arm9_copy_reference.py','tools/arm9_init_reference.py','tools/arm9_loader_state.py',
    'tools/arm9_memory_probe.py','tools/arm9_pair_probe.py','tools/arm9_pair_reference.py',
    'tools/arm9_symbol_names.py','tools/audit_arm7_native_entry.py','tools/audit_arm7_sync_entry.py',
    'tools/audit_native_protocol.py','tools/audit_native_sync_order.py','tools/copied_word_provenance.py',
    'tools/entry_copy_contract.py','tools/find_arm9_leaf.py','tools/inspect_arm7_runtime_entry.py',
    'tools/inspect_following_sync.py','tools/inspect_post_sync.py','tools/ipc_reference.py',
    'tools/native_arm_admission.py','tools/native_delay_reference.py','tools/native_probe_paths.py',
    'tools/native_sync_verification.py','tools/post_sync_reference.py','tools/prepare_arm9_ipc.py',
    'tools/prepare_arm9_loader.py','tools/prepare_arm9_post_init.py','tools/prepare_authored_pair.py',
    'tools/prepare_native_delay.py','tools/prepare_native_protocol.py','tools/prepare_native_sync.py',
    'tools/prepare_native_sync_cases.py','tools/prepare_startup_protocol_proposal.py',
    'tools/probe_arm9_function.py','tools/probe_arm9_translation.py','tools/reference_source_guard.py',
    'tools/run_native_protocol.py','tools/startup_protocol_reference.py','tools/sync_delay_contract.py'})
PROPOSAL=ANALYSIS|{'tools/prepare_post_sync_proposal.py'}
REFERENCE=PROPOSAL|{'tools/prepare_native_post_sync.py'}
RUNNER=REFERENCE|{'tools/run_native_post_sync.py'}
ASSESSMENT=RUNNER|{'tools/audit_native_post_sync.py'}
PRESERVED_PUBLIC=PUBLIC|RUNNER
SUPPORT=frozenset({'CMakeLists.txt','CMakePresets.json',
    'runtime/ivalice_native_arm_bridge.c','runtime/ivalice_native_arm_bridge.h',
    'runtime/ivalice_native_context.c','runtime/ivalice_native_context.h',
    'tests/POST_SYNC_EXCHANGE_CASES.md','tests/native_arm_bridge_test.c','tests/native_port_delay_test.c',
    'tools/native_arm_admission.py','tools/prepare_authored_cpu_banks.py','tools/prepare_native_sync.py'})

def sources(table,expected,label):
    if not isinstance(table,dict) or set(table)!=expected:raise ValueError('retained '+label+' inventory keyset differs')
    if any(not isinstance(h,str) or not re.fullmatch('[0-9a-f]{64}',h) for h in table.values()):
        raise ValueError('retained '+label+' inventory hash malformed')

def snapshot(value,expected,root,label):
    if not isinstance(value,dict) or set(value)!={'schema','roots','sources'} or type(value['schema']) is not int or value['schema']!=1 or value['roots']!=[root]:
        raise ValueError('retained '+label+' inventory schema/roots differ')
    sources(value['sources'],expected,label)

def validate(manifest,data,seal,result,assessment,preservation,repo):
    """Check complete declared keysets BEFORE a required-identity map is built.
    Different historical stages may have different hashes for the same logical
    source. Existing exact archive/input relationships remain responsible for
    those versions; completeness does not claim original evaluation-time identity.
    """
    for value in (manifest,data):
        sources(value.get('public_sources'),PUBLIC,'public')
        sources(value.get('reference_sources'),REFERENCE,'reference')
        provenance=value.get('reference_provenance')
        if not isinstance(provenance,dict) or set(provenance)!={'schema','roots'} or type(provenance['schema']) is not int or provenance!={'schema':1,'roots':['tools/prepare_native_post_sync.py']}:
            raise ValueError('retained reference inventory provenance differs')
    for value in (seal,result):snapshot(value.get('runner_snapshot'),RUNNER,'tools/run_native_post_sync.py','runner')
    for name in ('original_runner_snapshot','current_runner_snapshot'):
        snapshot(assessment.get(name),RUNNER,'tools/run_native_post_sync.py','assessment runner')
    snapshot(assessment.get('assessment_snapshot'),ASSESSMENT,'tools/audit_native_post_sync.py','assessment')
    if assessment['original_runner_snapshot']!=seal['runner_snapshot'] or result['runner_snapshot']!=seal['runner_snapshot']:
        raise ValueError('retained original runner snapshot differs')
    sources(preservation.get('sources'),PRESERVED_PUBLIC,'preserved public')
    post=data.get('post_sync_proposal');analysis=data.get('post_sync_analysis')
    if not isinstance(post,dict) or not isinstance(analysis,dict):raise ValueError('retained supporting inventories absent')
    snapshot(post.get('reference_snapshot'),PROPOSAL,'tools/prepare_post_sync_proposal.py','proposal reference')
    snapshot(post.get('analysis_reference_snapshot'),ANALYSIS,'tools/inspect_post_sync.py','proposal analysis')
    snapshot(analysis.get('reference_snapshot'),ANALYSIS,'tools/inspect_post_sync.py','analysis reference')
    sources(post.get('authored_support_sources'),SUPPORT,'proposal support')
    sources(analysis.get('authored_support_sources'),SUPPORT,'analysis support')
    profile=post.get('profile')
    if not isinstance(profile,dict):raise ValueError('retained profile inventory absent')
    snapshot(profile.get('reference_snapshot'),PROPOSAL,'tools/prepare_post_sync_proposal.py','profile reference')
    public={};repo=Path(repo).resolve()
    for name,h in seal['checked'].items():
        try:logical=Path(name).resolve().relative_to(repo).as_posix()
        except ValueError:continue
        if logical in public:raise ValueError('duplicate normalized retained public identity')
        public[logical]=h
    sources(public,PRESERVED_PUBLIC,'checked public')

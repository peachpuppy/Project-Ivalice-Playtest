"""Add explicit performance/sound choices to the installed save-aware player.

The existing launcher still owns save selection, its session lock, scratch
creation and promotion after a normal close. This adapter only extends argv.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import sys

from retain_private_dev_boot import checked


def load_launcher(folder):
    folder=checked(folder)
    source=checked(folder/'launch_play.py',folder)
    checked(folder/'player_saves.py',folder)
    sys.path.insert(0,str(folder))
    spec=importlib.util.spec_from_file_location('_ivalice_installed_player',source)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    return module


def read_target(folder,name):
    if not re.fullmatch(r'target(?:-[a-zA-Z0-9-]+)?\.json',name):
        raise ValueError('target must be a local target*.json filename')
    path=checked(folder/name,folder)
    with path.open('rb') as stream:data=stream.read(8193)
    if len(data)>8192:raise ValueError('player target is oversized')
    return json.loads(data)


def make_plan(launcher,target,mode,*,native_index='off',window_audio=False):
    if native_index not in ('off','direct'):raise ValueError('native index must be off or direct')
    original=launcher.make_plan(target,mode)
    plan=dict(original);command=list(original['command'])
    if '--native-index' in command or '--window-audio' in command:
        raise ValueError('installed launcher already selects these options; review the adapter before reuse')
    if '--window' not in command:raise ValueError('player options require the existing windowed launcher')
    command+=['--native-index',native_index]
    if window_audio:command+=['--window-audio']
    plan['command']=command;plan['requested_native_index']=native_index;plan['window_audio']=bool(window_audio)
    return plan


PLAN_NAME='ivalice-mods.plan'   # runtime/dev_mods.h DEV_MODS_PLAN_NAME


def read_modset(mods_dir):
    """Mod-set ID (16 hex digits) from the planner's plan file in mods_dir."""
    path=Path(mods_dir)/PLAN_NAME
    if not path.is_file():raise ValueError('no %s in the mods folder; run tools/ivalice_mods.py --write first'%PLAN_NAME)
    with path.open('rb') as stream:head=stream.read(64)
    if len(head)<64 or head[:8]!=b'IVMODPL1' or int.from_bytes(head[8:12],'little')!=1:
        raise ValueError('the mods folder plan is not an Ivalice mod plan')
    return '%016x'%int.from_bytes(head[48:56],'little')


def apply_mods(plan,mods_dir,modset):
    """One save history per mod set (docs/DECISIONS_MOD_LOADER_01.md): the
    launcher's regular-map save handoff keeps its seed, lock and promotion
    rules, but its pointer and lock files are named by the mod-set ID, so a
    modded session never reads or advances the unmodded (or another mod
    set's) save history."""
    if not re.fullmatch(r'[0-9a-f]{16}',modset):raise ValueError('invalid mod-set ID')
    plan=dict(plan);state=plan.get('save_context')
    if state is not None:
        name='player-save-mods-'+modset
        state=dict(state)
        state['pointer']=state['checked'](state['package']/(name+'.json'),state['root'])
        state['lock']=state['checked'](state['package']/('.'+name+'.lock'),state['root'])
        plan['save_context']=state
    plan['mods_dir']=str(mods_dir);plan['modset']=modset
    return plan


def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--launcher',type=Path,required=True,help='installed Play Ivalice folder')
    parser.add_argument('--target',default='target.json',help='local configuration filename, including a retained rollback')
    parser.add_argument('--mode',choices=('prefix','scratch'),default='prefix')
    parser.add_argument('--native-index',choices=('off','direct'),default='off')
    parser.add_argument('--window-audio',action='store_true',help='explicitly enable sound in the Windows viewer')
    parser.add_argument('--check',action='store_true',help='show selected files/options without launching')
    parser.add_argument('--mods',type=Path,help='mods folder with a planned ivalice-mods.plan (build must include the mod loader)')
    args=parser.parse_args(argv)
    try:
        folder=checked(args.launcher);launcher=load_launcher(folder);target=read_target(folder,args.target)
        plan=make_plan(launcher,target,args.mode,native_index=args.native_index,window_audio=args.window_audio)
        if args.mods:
            plan=apply_mods(plan,args.mods,read_modset(args.mods))
        print('Performance option: '+('enabled' if args.native_index=='direct' else 'baseline'))
        print('Sound: '+('on' if args.window_audio else 'off'))
        if args.mods:
            history=plan['save_context']['pointer'].name if plan.get('save_context') else 'none (fresh scratch save)'
            print('Mods: %s (mod set %s); save history: %s'%(plan['mods_dir'],plan['modset'],history))
        else:
            print('Mods: off')
        if args.check:
            launcher.describe(plan)
            print('\nCheck only: no game, window, audio device, run or save was created.')
            return 0
        # Mods reach the runtime only through this explicit option, never
        # through a variable left over in the environment.
        os.environ.pop('IVALICE_MODS_DIR',None)
        if args.mods:os.environ['IVALICE_MODS_DIR']=plan['mods_dir']
        return launcher.launch(plan)
    except (OSError,ValueError,ImportError) as error:
        print('Cannot launch: '+str(error),file=sys.stderr);return 1


if __name__=='__main__':sys.exit(main())

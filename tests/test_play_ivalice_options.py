"""Authored launcher interface only; no installed player/private input is read."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock,patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import play_ivalice_options as options


class PlayerOptions(unittest.TestCase):
    def setUp(self):
        self.state=object();self.original=dict(command=['python','helper.py','--window','--save-scratch'],save_context=self.state)
        self.launcher=SimpleNamespace(make_plan=Mock(return_value=self.original),launch=Mock(return_value=0),describe=Mock())

    def test_direct_choice_keeps_original_save_protocol_and_does_not_mutate_plan(self):
        plan=options.make_plan(self.launcher,{'authored':True},'prefix',native_index='direct')
        self.assertIs(plan['save_context'],self.state)
        self.assertEqual(plan['command'][-2:],['--native-index','direct'])
        self.assertNotIn('--native-index',self.original['command'])
        self.assertNotIn('--window-audio',plan['command'])

    def test_sound_is_an_explicit_choice_and_off_remains_available(self):
        plan=options.make_plan(self.launcher,{},'scratch',native_index='off',window_audio=True)
        self.assertEqual(plan['command'][-3:],['--native-index','off','--window-audio'])
        self.assertIs(plan['save_context'],self.state)

    def test_unknown_or_duplicate_options_and_nonwindow_plan_fail_closed(self):
        with self.assertRaises(ValueError):options.make_plan(self.launcher,{},'prefix',native_index='wrong')
        for extra in ('--native-index','--window-audio'):
            self.original['command'].append(extra)
            with self.assertRaises(ValueError):options.make_plan(self.launcher,{},'prefix')
            self.original['command'].pop()
        self.original['command'].remove('--window')
        with self.assertRaises(ValueError):options.make_plan(self.launcher,{},'prefix')

    def test_check_only_never_launches_or_creates_run(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(options,'load_launcher',return_value=self.launcher),patch.object(options,'read_target',return_value={}):
                with redirect_stdout(io.StringIO()):
                    result=options.main(['--launcher',directory,'--native-index','direct','--window-audio','--check'])
            self.assertEqual(result,0);self.launcher.launch.assert_not_called()
            self.assertFalse(list(Path(directory).iterdir()))

    def test_real_launch_delegates_once_to_original_session_lock_and_selection(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(options,'load_launcher',return_value=self.launcher),patch.object(options,'read_target',return_value={}):
                with redirect_stdout(io.StringIO()):result=options.main(['--launcher',directory,'--native-index','direct'])
            self.assertEqual(result,0);self.launcher.launch.assert_called_once()
            self.assertIs(self.launcher.launch.call_args.args[0]['save_context'],self.state)

    def test_target_paths_and_oversized_configuration_are_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            folder=Path(directory)
            for name in ('../target.json','C:/target.json','target.json/escape','other.json'):
                with self.assertRaises(ValueError):options.read_target(folder,name)
            (folder/'target.json').write_bytes(b' '*8193)
            with self.assertRaisesRegex(ValueError,'oversized'):options.read_target(folder,'target.json')
            (folder/'target-371-rollback.json').write_text('{"authored": true}')
            self.assertEqual(options.read_target(folder,'target-371-rollback.json'),{'authored':True})


class ModSetOptions(unittest.TestCase):
    """--mods: own save history per mod set; never opens a window (synthetic files only)."""
    def plan_file(self,folder,modset=0x1122334455667788):
        head=b'IVMODPL1'+(1).to_bytes(4,'little')+(0).to_bytes(4,'little')+bytes(32)+modset.to_bytes(8,'little')
        (Path(folder)/options.PLAN_NAME).write_bytes(head+bytes(8))

    def test_modset_read_from_plan_and_rejected_when_missing_or_foreign(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError,'no ivalice-mods.plan'):options.read_modset(directory)
            (Path(directory)/options.PLAN_NAME).write_bytes(b'x'*64)
            with self.assertRaisesRegex(ValueError,'not an Ivalice mod plan'):options.read_modset(directory)
            self.plan_file(directory)
            self.assertEqual(options.read_modset(directory),'1122334455667788')

    def test_save_history_is_renamed_per_mod_set_and_original_untouched(self):
        package=Path('/private/startup-20261123-901')
        state={'checked':lambda path,root:path,'root':Path('/private'),'package':package,
               'pointer':package/'player-save-native-build-95.json','lock':package/'.player-save-native-build-95.lock'}
        plan=options.apply_mods({'command':['x'],'save_context':state},'mods','00000000000000ab')
        self.assertEqual(plan['save_context']['pointer'].name,'player-save-mods-00000000000000ab.json')
        self.assertEqual(plan['save_context']['lock'].name,'.player-save-mods-00000000000000ab.lock')
        self.assertEqual(state['pointer'].name,'player-save-native-build-95.json')
        self.assertIsNone(options.apply_mods({'save_context':None},'mods','00000000000000ab')['save_context'])
        with self.assertRaises(ValueError):options.apply_mods({'save_context':None},'mods','../evil')

    def test_check_with_mods_never_launches_and_leaves_environment_alone(self):
        launcher=SimpleNamespace(make_plan=Mock(return_value=dict(command=['h','--window'],save_context=None)),
                                 launch=Mock(return_value=0),describe=Mock())
        with tempfile.TemporaryDirectory() as directory,tempfile.TemporaryDirectory() as mods:
            self.plan_file(mods)
            with patch.object(options,'load_launcher',return_value=launcher),patch.object(options,'read_target',return_value={}):
                with patch.dict(options.os.environ,{},clear=False),redirect_stdout(io.StringIO()) as out:
                    options.os.environ.pop('IVALICE_MODS_DIR',None)
                    self.assertEqual(options.main(['--launcher',directory,'--mods',mods,'--check']),0)
                    self.assertNotIn('IVALICE_MODS_DIR',options.os.environ)
            launcher.launch.assert_not_called()
            self.assertIn('mod set 1122334455667788',out.getvalue())

    def test_launch_without_mods_clears_a_leftover_variable(self):
        launcher=SimpleNamespace(make_plan=Mock(return_value=dict(command=['h','--window'],save_context=None)),
                                 launch=Mock(return_value=0),describe=Mock())
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(options,'load_launcher',return_value=launcher),patch.object(options,'read_target',return_value={}):
                with patch.dict(options.os.environ,{'IVALICE_MODS_DIR':'leftover'}),redirect_stdout(io.StringIO()):
                    options.main(['--launcher',directory])
                    self.assertNotIn('IVALICE_MODS_DIR',options.os.environ)
            launcher.launch.assert_called_once()


if __name__=='__main__':unittest.main()

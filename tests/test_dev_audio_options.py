"""Mocked sound/meter launch options; no executable, window or endpoint is opened."""
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import run_dev_boot as runner


class AudioOptions(unittest.TestCase):
    def setUp(self):
        temporary=tempfile.TemporaryDirectory();self.addCleanup(temporary.cleanup)
        self.args=SimpleNamespace(out=Path(temporary.name)/'fresh',exe=Path(sys.executable),seconds=1,
            performance=False,cpu_sample=False,input_replay=None,replay_tail_frames=None,save_source=None,
            save_scratch=False,window=False,frame_diagnostic=False,copy_diagnostic=False)

    def execute(self):
        inherited={'IVALICE_DEV_WINDOW_AUDIO':'1','IVALICE_DEV_PCM_METER_AT':'5'}
        with patch.dict(os.environ,inherited),patch.object(runner.subprocess,'run') as child:
            child.return_value.returncode=0;runner.execute(self.args)
            env=child.call_args.kwargs['env']
        return env,json.loads((self.args.out/'process.json').read_text())

    def test_silent_defaults_clear_inherited_sound_and_meter(self):
        env,row=self.execute()
        self.assertNotIn('IVALICE_DEV_WINDOW_AUDIO',env);self.assertNotIn('IVALICE_DEV_PCM_METER_AT',env)
        self.assertNotIn('window_audio',row);self.assertNotIn('pcm_meter_at',row)

    def test_window_alone_does_not_enable_inherited_sound(self):
        self.args.window=True;env,_=self.execute()
        self.assertEqual(env['IVALICE_DEV_WINDOW'],'1');self.assertNotIn('IVALICE_DEV_WINDOW_AUDIO',env)

    def test_explicit_window_sound_is_recorded_and_passed_only_to_child(self):
        self.args.window=True;self.args.window_audio=True;env,row=self.execute()
        self.assertEqual(env['IVALICE_DEV_WINDOW_AUDIO'],'1');self.assertTrue(row['window_audio'])
        self.assertNotIn('IVALICE_DEV_PCM_METER_AT',env)

    def test_headless_meter_records_one_explicit_frame_without_sound(self):
        self.args.pcm_meter_at=3533;env,row=self.execute()
        self.assertEqual(env['IVALICE_DEV_PCM_METER_AT'],'3533');self.assertEqual(row['pcm_meter_at'],3533)
        self.assertNotIn('IVALICE_DEV_WINDOW_AUDIO',env)

    def test_sound_without_window_fails_before_creating_run(self):
        self.args.window_audio=True
        with patch.object(runner.subprocess,'run') as child:
            with self.assertRaisesRegex(ValueError,'requires --window'):runner.execute(self.args)
            child.assert_not_called();self.assertFalse(self.args.out.exists())

    def test_meter_with_window_is_rejected_before_child(self):
        self.args.window=True;self.args.pcm_meter_at=1
        with patch.object(runner.subprocess,'run') as child:
            with self.assertRaisesRegex(ValueError,'headless'):runner.execute(self.args)
            child.assert_not_called();self.assertFalse(self.args.out.exists())

    def test_invalid_meter_frames_fail_before_output(self):
        for value in (0,-1,1<<64,True,1.5):
            self.args.pcm_meter_at=value
            with self.subTest(value=value),patch.object(runner.subprocess,'run') as child:
                with self.assertRaisesRegex(ValueError,'64-bit'):runner.execute(self.args)
                child.assert_not_called();self.assertFalse(self.args.out.exists())


if __name__=='__main__':unittest.main()

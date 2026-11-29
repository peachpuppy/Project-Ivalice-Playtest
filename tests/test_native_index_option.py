"""Launch-option isolation with mocked child execution; no game or native input."""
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


class IndexOption(unittest.TestCase):
    def run_option(self,selected,inherited):
        with tempfile.TemporaryDirectory() as directory:
            out=Path(directory)/'fresh'
            args=SimpleNamespace(out=out,exe=Path(sys.executable),seconds=1,performance=False,cpu_sample=False,
                input_replay=None,replay_tail_frames=None,save_source=None,save_scratch=False,window=False,
                frame_diagnostic=False,copy_diagnostic=False)
            if selected is not None:args.native_index=selected
            with patch.dict(os.environ,{'IVALICE_DEV_NATIVE_INDEX':inherited}),patch.object(runner.subprocess,'run') as child:
                child.return_value.returncode=0;runner.execute(args)
                self.assertEqual(child.call_args.kwargs['env']['IVALICE_DEV_NATIVE_INDEX'],selected or 'off')
            self.assertEqual(json.loads((out/'process.json').read_text())['native_index'],selected or 'off')

    def test_default_refuses_inherited_direct_activation(self):self.run_option(None,'direct')
    def test_explicit_off_overrides_inherited_direct(self):self.run_option('off','direct')
    def test_explicit_direct_overrides_inherited_off(self):self.run_option('direct','off')
    def test_invalid_option_fails_before_child_or_output(self):
        with tempfile.TemporaryDirectory() as directory:
            args=SimpleNamespace(native_index='wrong',out=Path(directory)/'fresh')
            with patch.object(runner.subprocess,'run') as child:
                with self.assertRaisesRegex(ValueError,'off or direct'):runner.execute(args)
                child.assert_not_called();self.assertFalse(args.out.exists())


class NativeEntrySampleOption(unittest.TestCase):
    def test_explicit_opt_in_and_default_environment(self):
        with tempfile.TemporaryDirectory() as directory:
            for selected in (False,True):
                with self.subTest(selected=selected):
                    out=Path(directory)/str(selected)
                    args=SimpleNamespace(out=out,exe=Path(sys.executable),seconds=1,performance=True,cpu_sample=True,
                        input_replay=None,replay_tail_frames=None,save_source=None,save_scratch=False,window=False,
                        frame_diagnostic=False,copy_diagnostic=False,native_entry_sample=selected)
                    with patch.dict(os.environ,{'IVALICE_DEV_NATIVE_ENTRY_SAMPLE':'1'}),patch.object(runner.subprocess,'run') as child:
                        child.return_value.returncode=0;runner.execute(args)
                        self.assertEqual(child.call_args.kwargs['env'].get('IVALICE_DEV_NATIVE_ENTRY_SAMPLE'),'1' if selected else None)
                    self.assertEqual(json.loads((out/'process.json').read_text()).get('native_entry_sample'),True if selected else None)

    def test_requires_cpu_timing_before_launch(self):
        with tempfile.TemporaryDirectory() as directory:
            out=Path(directory)/'fresh'
            args=SimpleNamespace(out=out,performance=True,cpu_sample=False,native_entry_sample=True,window=False)
            with patch.object(runner.subprocess,'run') as child:
                with self.assertRaisesRegex(ValueError,'requires --cpu-sample'):runner.execute(args)
                child.assert_not_called();self.assertFalse(out.exists())


if __name__=='__main__':unittest.main()

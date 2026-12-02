"""Mocked --player-session launches; no executable, window or save is opened.

A player session has no host timeout and asks the game to drop its own run limits
(IVALICE_DEV_PLAYER_SESSION=1). Every other run keeps its timeout and never passes the
switch on, even when the caller's environment already contains it."""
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


class PlayerSession(unittest.TestCase):
    def setUp(self):
        temporary=tempfile.TemporaryDirectory();self.addCleanup(temporary.cleanup)
        self.args=SimpleNamespace(out=Path(temporary.name)/'fresh',exe=Path(sys.executable),seconds=1,
            performance=False,cpu_sample=False,input_replay=None,replay_tail_frames=None,save_source=None,
            save_scratch=False,window=False,frame_diagnostic=False,copy_diagnostic=False)

    def execute(self):
        with patch.dict(os.environ,{'IVALICE_DEV_PLAYER_SESSION':'1'}),patch.object(runner.subprocess,'run') as child:
            child.return_value.returncode=0;runner.execute(self.args)
            call=child.call_args
        return call.kwargs['env'],call.kwargs['timeout'],json.loads((self.args.out/'process.json').read_text())

    def test_ordinary_runs_clear_an_inherited_switch_and_keep_their_timeout(self):
        for window in (False,True):
            with self.subTest(window=window):
                self.args.window=window
                if self.args.out.exists():
                    for f in self.args.out.iterdir():f.unlink()
                    self.args.out.rmdir()
                env,timeout,row=self.execute()
                self.assertNotIn('IVALICE_DEV_PLAYER_SESSION',env);self.assertEqual(timeout,1)
                self.assertEqual(row['timeout_seconds'],1);self.assertNotIn('player_session',row)

    def test_player_session_has_no_timeout_and_passes_the_switch(self):
        self.args.window=True;self.args.player_session=True;self.args.seconds=None
        env,timeout,row=self.execute()
        self.assertEqual(env['IVALICE_DEV_PLAYER_SESSION'],'1');self.assertIsNone(timeout)
        self.assertIsNone(row['timeout_seconds']);self.assertTrue(row['player_session'])

    def test_player_session_without_window_or_with_replay_is_refused_before_output(self):
        self.args.player_session=True;self.args.seconds=None
        with patch.object(runner.subprocess,'run') as child:
            with self.assertRaisesRegex(ValueError,'interactive window'):runner.execute(self.args)
            child.assert_not_called();self.assertFalse(self.args.out.exists())

    def test_command_line_refuses_mixing_with_seconds_or_replay(self):
        base=['run_dev_boot.py','--exe','x','--out','y']
        for extra in (['--player-session','--seconds','5','--window'],['--player-session'],
                      ['--player-session','--window','--input-replay','r.txt']):
            with self.subTest(extra=extra),patch.object(sys,'argv',base+extra),patch.object(runner,'execute') as run:
                with self.assertRaises(SystemExit):runner.main()
                run.assert_not_called()


if __name__=='__main__':unittest.main()

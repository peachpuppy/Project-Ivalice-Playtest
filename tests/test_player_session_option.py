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


    def test_a_crash_of_the_game_reaches_play_py(self):
        # A real process stands in for the game; only the path of the exit code is under test.
        real=runner.subprocess.run
        for player,ends,expected in ((True,86,86),(True,0,0),(True,0xC0000005,1),(True,-11,1),
                                     (False,86,0),(False,0,0)):
            with self.subTest(player=player,ends=ends),tempfile.TemporaryDirectory() as folder:
                out=Path(folder)/'run'
                argv=['run_dev_boot.py','--exe',sys.executable,'--out',str(out),'--window']
                argv+=['--player-session'] if player else ['--seconds','30']
                def game(command,**options):
                    done=real([sys.executable,'-c','import sys;sys.exit(%d)'%(ends if 0<=ends<256 else 1)],**options)
                    if not 0<=ends<256:done.returncode=ends # an access violation, or a signal on Linux
                    return done
                with patch.object(sys,'argv',argv),patch.object(runner.subprocess,'run',game):
                    self.assertEqual(runner.main(),expected)
                self.assertEqual(json.loads((out/'process.json').read_text())['exit'],ends)

    def test_the_program_itself_ends_with_that_code(self):
        tool=Path(runner.__file__).resolve()
        for ends in (86,0):
            with self.subTest(ends=ends),tempfile.TemporaryDirectory() as folder:
                helper=('import sys,runpy,subprocess;real=subprocess.run\n'
                        'def game(c,**o):return real([sys.executable,"-c","import sys;sys.exit(%d)"],**o)\n'
                        'subprocess.run=game;sys.path.insert(0,%r)\n'
                        'sys.argv=["run_dev_boot.py","--exe",sys.executable,"--out",%r,"--window","--player-session"]\n'
                        'runpy.run_path(%r,run_name="__main__")')%(ends,str(tool.parent),str(Path(folder)/'run'),str(tool))
                done=runner.subprocess.run([sys.executable,'-B','-c',helper],capture_output=True,text=True)
                self.assertEqual(done.returncode,ends,done.stderr)

    def test_ctrl_c_ends_a_player_session_without_a_traceback(self):
        tool=Path(runner.__file__).resolve()
        for player in (True,False):
            with self.subTest(player=player),tempfile.TemporaryDirectory() as folder:
                helper=('import sys,runpy,subprocess\n'
                        'def game(c,**o):raise KeyboardInterrupt\n'
                        'subprocess.run=game;sys.path.insert(0,%r)\n'
                        'sys.argv=["run_dev_boot.py","--exe",sys.executable,"--out",%r,"--window"]+%r\n'
                        'runpy.run_path(%r,run_name="__main__")')%(str(tool.parent),str(Path(folder)/'run'),
                        ['--player-session'] if player else ['--seconds','30'],str(tool))
                done=runner.subprocess.run([sys.executable,'-B','-c',helper],capture_output=True,text=True)
                self.assertEqual('Traceback' in done.stderr,not player,done.stderr)
                if player:self.assertEqual((done.returncode,done.stderr),(130,''))


if __name__=='__main__':unittest.main()

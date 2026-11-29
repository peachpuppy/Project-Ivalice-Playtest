"""Authored package and mocked compiler: explicit SDL cache options, no game."""
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import build_private_dev_boot as builder
from dev_boot_build_inputs import prepared_build_inputs


class WindowBuildOptions(unittest.TestCase):
    def test_explicit_selection_and_default_reset_the_reused_cmake_cache(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)/'DevBoot';root.mkdir()
            package=root/'startup-authored';package.mkdir()
            (package/'preparation.json').write_text('{}')
            prepared=prepared_build_inputs()
            for name, data in prepared.items():(package/name).write_bytes(data)
            cmake=root/'authored-cmake';cmake.write_text('not executed')
            commands=[]
            def compile(command,**kwargs):
                commands.append(command)
                if '--build' in command:
                    build=Path(command[command.index('--build')+1])
                    executable=build/('Debug/ivalice_dev_boot.exe' if os.name=='nt' else 'ivalice_dev_boot')
                    executable.parent.mkdir(parents=True,exist_ok=True)
                    executable.write_bytes(b'AUTHORED MOCK, NEVER RUN')
                return SimpleNamespace(returncode=0)
            for number,flag in enumerate((True,False,True),1):
                label=f'native-build-{number:02d}'
                argv=['build_private_dev_boot.py','--package',str(package),'--source',str(root/'tools'),
                      '--private-root',str(root),'--cmake',str(cmake),'--label',label]
                if flag:argv.append('--sdl-window')
                with patch.object(sys,'argv',argv),patch.object(builder, 'mixer_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'video_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'soft3d_identity', return_value={'compiled_sha256':'authored-mock'}), \
                     patch.object(builder.subprocess,'run',side_effect=compile):
                    self.assertEqual(builder.main(),0)
                configure=commands[-2]
                wanted='-DIVALICE_DEV_SDL_WINDOW='+('ON' if flag else 'OFF')
                self.assertEqual([x for x in configure if x.startswith('-DIVALICE_DEV_SDL_WINDOW=')],[wanted])
                self.assertIn('-DIVALICE_DEV_SOFTWARE_3D=OFF',configure)
                record=json.loads((package/label/'build.json').read_text())
                self.assertEqual(record['configure'],configure)
                self.assertEqual(record['status'],'COMPILED_NOT_RUN')
            self.assertEqual((package/'profile.cmake').read_bytes(),prepared['profile.cmake'])


if __name__=='__main__':unittest.main()

"""Authored source/package fixtures; managed compiler calls are mocked."""
import hashlib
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
import prepare_dev_audio_source as audio
import prepare_dev_video_source as video
import prepare_private_run_limits as limits
from private_dev_host_compat import LEGACY_REPORTER, WIDE_REPORTER, REPORTER_MIGRATION, migrate_success_reporter
from dev_boot_build_inputs import prepared_build_inputs

SOURCE = (b'#include "extra_banks.inc"\r\nint main(void){\r\n'
          b'p.instruction_limit=4000000000;p.wall_seconds=720;private_bind_banks(&p);\r\n'
          + LEGACY_REPORTER + b';private_release_banks();return 0;}\r\n')


class HostCompatibilityTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='host-compat-',dir=os.getenv('IVALICE_AUTHORED_TEST_ROOT'))
        self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)/'DevBoot';self.root.mkdir()
        self.package=self.root/'startup-20261114-1';self.package.mkdir()
        self.inputs={**prepared_build_inputs(private_main=True), 'preparation.json':b'{"status":"AUTHORED_OLD_PROFILE"}\r\n',
            'private_main.c':SOURCE, 'extra_banks.inc':b'/* Authored includes. */\n',
            'image0.bin':b'\x00\xff\r\n', 'copy_cpu0_0.c':b'/* authored unchanged bank */\r\n'}
        for name,data in self.inputs.items():(self.package/name).write_bytes(data)
        self.cmake=Path(self.temp.name)/'authored cmake placeholder';self.cmake.write_text('never executed')
        self.mirror=self.root/'incremental-native-01/source'
        self.invocations=[]
        self.upstream=Path(self.temp.name)/'authored tools'
        mixer=self.upstream/audio.SOURCE
        mixer.parent.mkdir(parents=True)
        mixer.write_bytes(b'int old_mixer;\r\n')
        pins=patch.multiple(audio, SOURCE_LF_SHA256=audio.sha256(b'int old_mixer;\n'),
                            COMPILED_SHA256=audio.sha256(b'int new_mixer;\n'),
                            MIXER_EDITS=((b'old_mixer',b'new_mixer'),))
        pins.start();self.addCleanup(pins.stop)
        # The configure step stages both backends. Keep the real identity checks for these invented sources.
        (self.upstream / video.SOURCE).write_bytes(b'int old_renderer;\r\n')
        video_pins = patch.multiple(video, SOURCE_LF_SHA256=video.sha256(b'int old_renderer;\n'),
                                    COMPILED_SHA256=video.sha256(b'int new_renderer;\n'),
                                    VIDEO_EDITS=((b'old_renderer', b'new_renderer'),))
        video_pins.start()
        self.addCleanup(video_pins.stop)

    def compile(self,command,**kwargs):
        self.invocations.append(command)
        self.assertTrue(list(self.root.glob('.ivalice-active-build-*.lock')))
        self.assertIn('env',kwargs)
        self.assertEqual((self.mirror/'private_main.c').read_bytes(),migrate_success_reporter(self.inputs['private_main.c']))
        if '--build' in command:
            build=Path(command[command.index('--build')+1])
            executable=build/('Debug/ivalice_dev_boot.exe' if os.name=='nt' else 'ivalice_dev_boot')
            executable.parent.mkdir(parents=True,exist_ok=True)
            executable.write_bytes(b'AUTHORED MOCK COMPILER OUTPUT - NEVER EXECUTED')
        else:
            build = Path(command[command.index('-B') + 1])
            audio.prepare(self.upstream, build)
            video.prepare(self.upstream, build)
        return SimpleNamespace(returncode=0)

    def build(self,label='native-build-01',compiler=None):
        argv=['build_private_dev_boot.py','--package',str(self.package),'--source',str(self.upstream),
              '--private-root',str(self.root),'--cmake',str(self.cmake),'--label',label]
        with patch.object(sys,'argv',argv),patch.object(builder.subprocess,'run',side_effect=compiler or self.compile):
            return builder.main()

    def unchanged_inputs(self):
        for name,data in self.inputs.items():self.assertEqual((self.package/name).read_bytes(),data)

    def test_exact_migration_preserves_noncode_and_line_endings(self):
        noncode=b'// '+LEGACY_REPORTER+b'\r\n/*\r\n'+LEGACY_REPORTER+b'\r\n*/\r\n'
        noncode+=b'not'+LEGACY_REPORTER+b';\r\n'
        noncode+=b'const char *s="printf(\\\"DEV_STARTUP_RETURN instructions=%u\\n\\\",report.instructions)";\r\n'
        source=noncode+LEGACY_REPORTER+b';\r\n'
        self.assertEqual(migrate_success_reporter(source),noncode+WIDE_REPORTER+b';\r\n')

    def test_migration_is_idempotent_and_precise(self):
        once=migrate_success_reporter(SOURCE)
        self.assertEqual(migrate_success_reporter(once),once)
        self.assertEqual(migrate_success_reporter(b'printf("other=%u",report.instructions);'),b'printf("other=%u",report.instructions);')
        self.assertEqual(migrate_success_reporter(b'/* authored host without reporter */'),b'/* authored host without reporter */')

    def test_new_limits_use_the_same_migration(self):
        source,prior=limits.change_limits(SOURCE,dict(instruction_limit=8000000000,wall_seconds=1800))
        expected=migrate_success_reporter(SOURCE).replace(b'=4000000000;',b'=8000000000;').replace(b'=720;',b'=1800;')
        self.assertEqual(source,expected)
        self.assertEqual(prior,dict(instruction_limit=4000000000,wall_seconds=720))

    def test_old_prepared_build_migrates_only_mirror_and_records_both_hashes(self):
        self.assertEqual(self.build(),0)
        self.unchanged_inputs()
        self.assertEqual((self.mirror/'private_main.c').read_bytes(),SOURCE.replace(LEGACY_REPORTER,WIDE_REPORTER))
        for name,data in self.inputs.items():
            if name not in ('preparation.json','private_main.c'):self.assertEqual((self.mirror/name).read_bytes(),data)
        record=json.loads((self.package/'native-build-01/build.json').read_text())
        self.assertEqual(record['status'],'COMPILED_NOT_RUN')
        self.assertEqual(record['audio_backend']['source_sha256'], audio.sha256(b'int old_mixer;\r\n'))
        self.assertEqual(record['audio_backend']['compiled_sha256'], audio.sha256(b'int new_mixer;\n'))
        self.assertEqual(record['video_backend']['source_sha256'], video.sha256(b'int old_renderer;\r\n'))
        self.assertEqual(record['video_backend']['compiled_sha256'], video.sha256(b'int new_renderer;\n'))
        self.assertEqual(record['source_migrations'],{'private_main.c':REPORTER_MIGRATION})
        for name,data in self.inputs.items():
            if name=='preparation.json':continue
            self.assertEqual(record['prepared_source_sha256'][name],hashlib.sha256(data).hexdigest())
            self.assertEqual(record['source_sha256'][name],hashlib.sha256((self.mirror/name).read_bytes()).hexdigest())
        self.assertNotEqual(record['source_sha256']['private_main.c'],record['prepared_source_sha256']['private_main.c'])
        self.assertEqual(record['preparation_sha256'],hashlib.sha256(self.inputs['preparation.json']).hexdigest())
        self.assertEqual(len(self.invocations),2)
        self.assertFalse((self.root/'incremental-native-01/BUILD_IN_PROGRESS').exists())

    def test_repeated_old_build_does_not_rewrite_unchanged_compiler_source(self):
        writes=[];original=Path.write_bytes
        def observe(path,data):
            if path==self.mirror/'private_main.c':writes.append(data)
            return original(path,data)
        with patch.object(Path,'write_bytes',observe):
            self.assertEqual(self.build(),0)
            first=(self.mirror/'private_main.c').stat().st_mtime_ns
            self.assertEqual(self.build('native-build-02'),0)
            self.assertEqual((self.mirror/'private_main.c').stat().st_mtime_ns,first)
        self.assertEqual(writes,[migrate_success_reporter(SOURCE)])
        self.unchanged_inputs()

    def test_changed_mixer_refuses_success_record(self):
        def change(command,**kwargs):
            result=self.compile(command,**kwargs)
            if '--build' in command:
                (Path(command[command.index('--build')+1])/audio.STAGED).write_bytes(b'changed')
            return result
        with self.assertRaisesRegex(ValueError,'compiled mixer source differs'):
            self.build(compiler=change)
        self.assertFalse((self.package/'native-build-01/build.json').exists())

    def test_changed_renderer_refuses_success_record(self):
        def change(command, **kwargs):
            result = self.compile(command, **kwargs)
            if '--build' in command:
                build = Path(command[command.index('--build') + 1])
                (build / video.STAGED).write_bytes(b'changed')
            return result
        with self.assertRaisesRegex(ValueError, 'compiled 2D renderer source differs'):
            self.build(compiler=change)
        self.assertFalse((self.package / 'native-build-01/build.json').exists())

    def test_already_wide_profile_has_no_migration(self):
        self.inputs['private_main.c']=migrate_success_reporter(SOURCE)
        (self.package/'private_main.c').write_bytes(self.inputs['private_main.c'])
        self.assertEqual(self.build(),0)
        record=json.loads((self.package/'native-build-01/build.json').read_text())
        self.assertEqual(record['source_migrations'],{})
        self.assertEqual(record['source_sha256'],record['prepared_source_sha256'])
        self.unchanged_inputs()

    def test_source_switch_refreshes_configuration_once_and_records_command(self):
        self.assertEqual(self.build(),0)
        cache=self.mirror.parent/'build/CMakeCache.txt'
        cache.write_text('CMAKE_HOME_DIRECTORY:INTERNAL='+str(self.root/'old source')+'\n')
        def configure(command,**kwargs):
            if '-S' in command:
                self.assertIn('--fresh',command)
                cache.write_text('CMAKE_HOME_DIRECTORY:INTERNAL='+command[command.index('-S')+1]+'\n')
            return self.compile(command,**kwargs)
        self.assertEqual(self.build('native-build-02',compiler=configure),0)
        record=json.loads((self.package/'native-build-02/build.json').read_text())
        self.assertIn('--fresh',record['configure'])
        self.assertEqual(self.build('native-build-03'),0)
        self.assertNotIn('--fresh',self.invocations[-2])
        self.unchanged_inputs()
        self.assertTrue((self.package/'native-build-01/build.json').is_file())

    def test_invalid_source_cache_stops_before_compiler_and_releases_lock(self):
        self.assertEqual(self.build(),0)
        cache=self.mirror.parent/'build/CMakeCache.txt'
        for number,text in enumerate(('', 'CMAKE_HOME_DIRECTORY:INTERNAL=relative\n',
                'CMAKE_HOME_DIRECTORY:INTERNAL='+str(self.root)+'\n'+
                'CMAKE_HOME_DIRECTORY:INTERNAL='+str(self.root)+'\n'),2):
            cache.write_text(text)
            before=len(self.invocations)
            with self.assertRaisesRegex(ValueError,'one absolute source directory'):
                self.build(f'native-build-{number:02d}')
            self.assertEqual(len(self.invocations),before)
            self.assertFalse((self.mirror.parent/'BUILD_IN_PROGRESS').exists())
            self.assertEqual(cache.read_text(),text)
            self.unchanged_inputs()

    def test_changed_prepared_source_refuses_a_success_record(self):
        def change(command,**kwargs):
            result=self.compile(command,**kwargs)
            if '--build' in command:(self.package/'private_main.c').write_bytes(b'authored concurrent change')
            return result
        with self.assertRaisesRegex(ValueError,'prepared source changed'):self.build(compiler=change)
        self.assertFalse((self.package/'native-build-01/build.json').exists())

    def test_changed_compiler_source_refuses_a_success_record(self):
        def change(command,**kwargs):
            result=self.compile(command,**kwargs)
            if '--build' in command:(self.mirror/'private_main.c').write_bytes(b'authored concurrent change')
            return result
        with self.assertRaisesRegex(ValueError,'compiler source changed'):self.build(compiler=change)
        self.assertFalse((self.package/'native-build-01/build.json').exists())
        self.unchanged_inputs()

    def test_changed_preparation_metadata_refuses_a_success_record(self):
        def change(command,**kwargs):
            result=self.compile(command,**kwargs)
            if '--build' in command:(self.package/'preparation.json').write_bytes(b'authored metadata change')
            return result
        with self.assertRaisesRegex(ValueError,'preparation metadata changed'):self.build(compiler=change)
        self.assertFalse((self.package/'native-build-01/build.json').exists())

    def test_compiler_failure_does_not_record_success_or_mutate_input(self):
        def fail(command,**kwargs):
            result=self.compile(command,**kwargs)
            return SimpleNamespace(returncode=7) if '--build' in command else result
        self.assertEqual(self.build(compiler=fail),7)
        self.assertFalse((self.package/'native-build-01/build.json').exists())
        self.unchanged_inputs()


if __name__=='__main__':unittest.main()

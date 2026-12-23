"""Fault-inject the real host command plan without compiling or running it."""
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from build import ROOT
from host_test_inventory import validate_commands
import test_host as runner


class HostInventoryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='host-inventory-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.out = self.root / 'build/host'
        for source in (ROOT / 'tests/host').rglob('*.c'):
            target = self.root / source.relative_to(ROOT)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.touch()
        self.commands = runner.host_commands('cc', self.out)

    def validate(self, commands=None):
        return validate_commands(self.root, self.out, 'cc',
                                 self.commands if commands is None else commands)

    def test_current_plan_and_variants(self):
        entries = self.validate()
        targets = {entry['target']: entry for entry in entries}
        self.assertEqual(targets['test-ftp_lwip']['runs'], [[], ['--static'], ['--passive-churn']])
        for target in ('test-radio', 'test-radio-trace', 'test-event-log',
                       'test-event-log-short-enums', 'test-log-native',
                       'test-log-native-short-enums', 'test-log-native-debug'):
            self.assertEqual(targets[target]['runs'], [[]])
        helpers = {entry['target'] for entry in entries if entry['python_driven']}
        self.assertEqual(helpers, {'ftp-posix', 'stream-adapter', 'https-transport', 'tls-key-update'})

    def test_new_and_unclassified_sources_fail(self):
        for name, message in (('nested/test_forgotten.c', 'Unbuilt C tests'),
                              ('unnamed_helper.c', 'Unclassified C files')):
            path = self.root / 'tests/host' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
            with self.assertRaisesRegex(ValueError, message):
                self.validate()
            path.unlink()

    def test_removed_recipe_is_not_coverage(self):
        target = str(self.out / 'test-config')
        commands = [command for command in self.commands if target not in command]
        with self.assertRaisesRegex(ValueError, 'Unbuilt C tests'):
            self.validate(commands)

    def test_each_compiled_variant_must_execute(self):
        target = str(self.out / 'test-radio-trace')
        commands = [command for command in self.commands if command[0] != target]
        with self.assertRaisesRegex(ValueError, 'Compiled tests without execution'):
            self.validate(commands)
        with self.assertRaisesRegex(ValueError, 'before its build'):
            self.validate([[target]] + self.commands)

    def test_helper_build_is_required_but_bare_execution_is_forbidden(self):
        target = str(self.out / 'ftp-posix')
        with self.assertRaisesRegex(ValueError, 'helpers:'):
            self.validate([command for command in self.commands if target not in command])
        with self.assertRaisesRegex(ValueError, 'without a Python client'):
            self.validate(self.commands + [[target]])

    def test_broken_build_contract(self):
        commands = copy.deepcopy(self.commands)
        commands[0].remove('-fsanitize=address,undefined')
        with self.assertRaisesRegex(ValueError, 'Missing required sanitizer diagnostics'):
            self.validate(commands)
        commands = copy.deepcopy(self.commands)
        commands[0].remove('-fno-omit-frame-pointer')
        with self.assertRaisesRegex(ValueError, 'Missing required sanitizer diagnostics'):
            self.validate(commands)
        with self.assertRaisesRegex(ValueError, 'Duplicate or misplaced'):
            self.validate(self.commands + [self.commands[0]])
        commands = copy.deepcopy(self.commands)
        commands[0][-1] = str(self.root / 'outside-build')
        with self.assertRaisesRegex(ValueError, 'Duplicate or misplaced'):
            self.validate(commands)
        source = self.root / 'tests/host/test_config.c'
        source.unlink()
        with self.assertRaisesRegex(ValueError, 'Unknown host sources'):
            self.validate()

    def run_main(self, arguments, subprocess_effect=None):
        # Preserve the caller's cwd; the runner deliberately works at its root.
        (self.root / "arm11").mkdir(exist_ok=True)
        (self.root / "arm11/lvgl.mk").write_text((runner.ROOT / "arm11/lvgl.mk").read_text())
        previous = Path.cwd()
        try:
            with patch.object(runner, 'ROOT', self.root), \
                 patch.dict(os.environ, {'HOST_CC': 'cc'}), \
                 patch('dependencies.prepare') as prepare, \
                 patch('profile_header.generate') as generate, \
                 patch('update_ca.generate'), \
                 patch.object(runner.subprocess, 'run', side_effect=subprocess_effect) as run, \
                 patch.object(runner, 'source_identity', return_value=('test-digest', [])), \
                 contextlib.redirect_stdout(io.StringIO()) as output:
                runner.main(arguments)
                return output.getvalue(), prepare, generate, run
        finally:
            os.chdir(previous)

    def test_list_has_no_build_or_stamp_side_effects(self):
        output, prepare, generate, run = self.run_main(['--list'])
        self.assertEqual(len(json.loads(output)), len(self.validate()))
        prepare.assert_not_called()
        generate.assert_not_called()
        run.assert_not_called()
        self.assertFalse(self.out.exists())

    def test_failure_removes_stale_verification(self):
        self.out.mkdir(parents=True)
        stamp = self.out / 'verified.json'
        for stage in ('inventory', 'compile', 'python'):
            stamp.write_text('old verification')
            extra = self.root / 'tests/host/test_new.c'
            if stage == 'inventory':
                extra.touch()

            def fail(command, **kwargs):
                if (stage == 'compile' or
                        (stage == 'python' and 'unittest' in command)):
                    raise subprocess.CalledProcessError(1, command)

            with self.assertRaises((ValueError, subprocess.CalledProcessError)):
                self.run_main([], fail)
            self.assertFalse(stamp.exists())
            extra.unlink(missing_ok=True)

    def test_success_records_inventory_after_python(self):
        _, prepare, generate, run = self.run_main([])
        prepare.assert_called_once()
        generate.assert_called_once()
        self.assertIn('unittest', run.call_args.args[0])
        for call in run.call_args_list:
            self.assertTrue(call.kwargs['env']['ASAN_OPTIONS'].endswith(
                'detect_stack_use_after_return=1'))
        stamp = json.loads((self.out / 'verified.json').read_text())
        self.assertEqual(stamp['result'], 'HOST_TESTED')
        self.assertEqual(stamp['build_input_sha256'], 'test-digest')
        self.assertEqual(len(stamp['c_inventory']), len(self.validate()))

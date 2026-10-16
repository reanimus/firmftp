"""Exercise actual main-loop button routing with synthetic PAD samples."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class LogControls(unittest.TestCase):
    def test_start_shutdown_shoulder_chord_diagnostics(self):
        source = (ROOT / 'source/arm11/main.c').read_text()
        start = source.index('static void poll_log_controls(')
        function = source[start:source.index('\nstatic bool pump(', start)]
        program = r'''
#include <assert.h>
#include <string.h>
#include "event_log.h"
#include "arm11/drivers/hid.h"
static bool exit_requested;
static LogDiagnosticTrigger diagnostic_trigger;
static unsigned snapshots;
static void log_diagnostics(const char *reason, bool force) {
    assert(force && !strcmp(reason, "L+R buttons"));
    ++snapshots;
}
''' + function + r'''
int main(void) {
    poll_log_controls(KEY_A | KEY_SELECT, 0);
    assert(!exit_requested && !snapshots);
    poll_log_controls(KEY_L, 1); assert(!snapshots);
    poll_log_controls(KEY_L | KEY_R, 10); /* L then R. */
    assert(!exit_requested && snapshots == 1);
    poll_log_controls(KEY_L | KEY_R, 6010); /* Holding never repeats. */
    assert(snapshots == 1);
    poll_log_controls(KEY_R, 6011); /* Releasing one shoulder rearms. */
    poll_log_controls(KEY_L | KEY_R, 6012); /* R then L. */
    assert(snapshots == 2);
    poll_log_controls(0, 6013);
    poll_log_controls(KEY_L | KEY_R, 6014); /* Cooldown blocks quick re-press. */
    assert(snapshots == 2);
    poll_log_controls(KEY_R, 6015);
    poll_log_controls(KEY_R, 12000); assert(snapshots == 2);
    poll_log_controls(KEY_START | KEY_L | KEY_R, 12001); /* Shutdown wins. */
    assert(exit_requested && snapshots == 2);
    exit_requested = false;
    poll_log_controls(KEY_START, 18000);
    assert(exit_requested && snapshots == 2);
    return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='log-controls-', dir=ROOT / 'build/host') as tmp:
            c = Path(tmp) / 'test.c'
            exe = Path(tmp) / 'test'
            c.write_text(program)
            subprocess.run([
                os.environ.get('HOST_CC', 'cc'), '-std=c2x', '-Wall', '-Wextra', '-Werror',
                '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-D__ARM11__',
                '-I' + str(ROOT / 'include'), '-I' + str(ROOT / 'libraries/libn3ds/include'),
                str(c), str(ROOT / 'source/event_log.c'), '-o', str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True)

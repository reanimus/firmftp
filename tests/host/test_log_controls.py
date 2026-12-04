"""Exercise actual main-loop button routing with synthetic PAD samples."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class LogControls(unittest.TestCase):
    def test_start_shutdown_ui_diagnostics(self):
        source = (ROOT / 'source/arm11/main.c').read_text()
        start = source.index('static void poll_log_controls(')
        function = source[start:source.index('\n}\n', start)+3]
        program = r'''
#include <assert.h>
#include <string.h>
#include "event_log.h"
#include "arm11/drivers/hid.h"
static bool exit_requested;
static LogDiagnosticTrigger diagnostic_trigger;
static unsigned snapshots;
static void log_diagnostics(const char *reason, bool force) {
    assert(force && !strcmp(reason, "Local controls"));
    ++snapshots;
}
''' + function + r'''
int main(void) {
    poll_log_controls(KEY_A | KEY_SELECT, false, 0);
    assert(!exit_requested && !snapshots);
    poll_log_controls(KEY_L, false, 1);
    poll_log_controls(KEY_L | KEY_R | KEY_B, false, 10);
    assert(!exit_requested && !snapshots);
    poll_log_controls(0, true, 10); /* Explicit UI action. */
    assert(snapshots == 1);
    poll_log_controls(0, true, 6010); /* A held request never repeats. */
    assert(snapshots == 1);
    poll_log_controls(0, false, 6011);
    poll_log_controls(0, true, 6012);
    assert(snapshots == 2);
    poll_log_controls(0, false, 6013);
    poll_log_controls(0, true, 6014); /* Cooldown blocks quick repeated clicks. */
    assert(snapshots == 2);
    poll_log_controls(0, false, 6015);
    poll_log_controls(KEY_L | KEY_R, false, 12000);
    assert(snapshots == 2);
    poll_log_controls(KEY_START, true, 12001); /* Shutdown wins. */
    assert(exit_requested && snapshots == 2);
    exit_requested = false;
    poll_log_controls(KEY_START, false, 18000);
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

"""Exercise the actual bounded attempt-history helpers used by native main."""
from pathlib import Path
import os
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class AttemptHistory(unittest.TestCase):
    def test_many_retries_keep_recent_records(self):
        source = (ROOT / 'source/arm11/main.c').read_text()
        record = re.search(r'typedef struct\s*\{[^}]*\}\s*Attempt;', source).group(0)
        start = source.index('static Attempt *next_attempt(void)')
        helpers = source[start:source.index('static bool record_attempt(void)', start)]
        program = r'''
#include <assert.h>
#include <string.h>
#include "recovery.h"
''' + record + r'''
static Attempt attempts[RECOVERY_RECORDS];
static uint64_t attempt_count;
static unsigned attempt_kept;
''' + helpers + r'''
int main(void) {
    for(unsigned i=0;i<100000;++i) {
        Attempt *a=next_attempt();assert(!a->started&&!a->ftp.acked);
        a->started=i;a->ftp.acked=i;
        assert(attempt_kept==(i<RECOVERY_RECORDS?i+1:RECOVERY_RECORDS));
        for(unsigned j=0;j<attempt_kept;++j) {
            const Attempt *saved=recent_attempt(j);
            assert(saved->started==i+1-attempt_kept+j);
            assert(saved->ftp.acked==saved->started);
        }
    }
    attempt_count=UINT32_MAX-5;attempt_kept=0;
    for(unsigned i=0;i<100;++i) next_attempt()->started=i;
    assert(attempt_count==(uint64_t)UINT32_MAX+95);
    for(unsigned i=0;i<attempt_kept;++i)assert(recent_attempt(i)->started==100-attempt_kept+i);
    return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='attempt-history-', dir=ROOT / 'build/host') as tmp:
            c = Path(tmp) / 'test.c'
            exe = Path(tmp) / 'test'
            c.write_text(program)
            subprocess.run([
                os.environ.get('HOST_CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                '-I' + str(ROOT / 'include'), '-I' + str(ROOT / 'libraries/mbedtls-sha1/include'), '-DMBEDTLS_CONFIG_FILE="wifi_crypto_config.h"',
                str(c), '-o', str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True)

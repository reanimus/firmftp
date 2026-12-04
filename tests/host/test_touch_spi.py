"""Exercise the actual donor-patch wait helpers with an independent fake clock."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[2]

class TouchSpi(unittest.TestCase):
    def test_busy_and_fifo_waits_expire_without_interrupts(self):
        source = (ROOT / 'libraries/libn3ds/source/arm11/drivers/spi.c').read_text()
        helpers = source[source.index('static inline void nspiWaitBusy'):source.index('void NSPI_init')]
        program = '''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include "arm11/drivers/spi.h"
static bool failed;
static uint32_t clock_ticks;
static uint32_t platform_ticks(void) {return clock_ticks++;}
static uint32_t platform_ticks_per_ms(void) {return 1;}
''' + helpers + '''
int main(void) {
 NspiBus bus={0};
 nspiWaitBusy(&bus); assert(!failed);
 bus.cnt=NSPI_EN; nspiWaitBusy(&bus); assert(failed && clock_ticks<=24);
 failed=false;clock_ticks=0;bus.fifo_stat=NSPI_FIFO_BUSY;
 nspiWaitFifoBusy(&bus); assert(failed && clock_ticks<=24);
 failed=false;clock_ticks=0xfffffff8u;
 nspiWaitBusy(&bus); assert(failed); /* Timer rollover is bounded too. */
 return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='touch-spi-', dir=ROOT/'build/host') as folder:
            file=Path(folder)/'test.c';exe=Path(folder)/'test';file.write_text(program)
            subprocess.run([os.environ.get('HOST_CC','cc'),'-std=c2x','-Wall','-Wextra','-Werror',
                            '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                            '-D__ARM11__','-I'+str(ROOT/'libraries/libn3ds/include'),str(file),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

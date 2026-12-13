"""Build the pinned MMU tables on the host without executing CP15 instructions."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class New3dsMappings(unittest.TestCase):
    def test_outer_cache_and_guards(self):
        source = (ROOT / 'libraries/libn3ds/source/arm11/drivers/mmu.c').read_text()
        tables = source[source.index('// Mem permissions'):source.index('void setupMmu(')]
        mappings = source[source.index('// IO mem mapping.'):source.index('// Invalidate tag RAMs')]
        # Substitute only the table storage and linker symbols. Keep physical
        # addresses in descriptors, even though the test runs on a 64-bit host.
        tables = tables.replace('(MmuTables*)A11_MMU_TABLES_BASE', '&storage')
        tables = tables.replace('static MmuTables *const', 'static MmuTables storage __attribute__((aligned(16384)));\nstatic MmuTables *const')
        mappings = mappings.replace('(u32)g_mmuTables,', 'A11_MMU_TABLES_BASE,')
        program = '''
#include <assert.h>
#include <string.h>
#include "types.h"
#include "mem_map.h"
#define fb_assert assert
#define __start__ 0x1ff89000u
#define __text_pages__ 32u
#define __ui_start__ DSP_RAM_BASE
#define __ui_pages__ 16u
#define __rodata_start__ 0x1ff10000u
#define __rodata_pages__ 111u
#define __data_start__ 0x1ffa9000u
#define __fcram_text_start__ 0x27c00000u
#define __fcram_text_end__ 0x27c80000u
#define __fcram_rodata_end__ 0x27d10000u
#define __app_stack_start 0x27e01000u
#define __app_stack_end 0x27e11000u
#define new3ds_active() fast
#define new3ds_l2_enabled() enabled
''' + tables + '''
static void check(bool fast, bool enabled) {
  memset(&storage, 0, sizeof(storage));
''' + mappings + '''
  const u32 section = fast ? 0x1001 : 0x403;
  const u32 small = fast ? 0x41 : 0x13;
  for (unsigned i = 0x200; i < 0x280; ++i) {
    if (i >= 0x27c && i < 0x27f) {
      assert((storage.l1[i] & 3) == 1);
    } else {
      assert(((storage.l1[i] >> 2) & 0x1c03) == section);
      assert(storage.l1[i] & BIT(4));
    }
  }
  for (unsigned i = 0x280; i < 0x300; ++i) {
    if (fast) {
      assert(((storage.l1[i] >> 2) & 0x1c03) == 0x403);
      assert(storage.l1[i] & BIT(4));
    } else {
      assert(!storage.l1[i]);
    }
  }
  assert(((storage.l1[VRAM_BASE >> 20] >> 2) & 0x1c03) == section);
  assert(((storage.l2DspAxi[0xa9] >> 2) & 0x73) == small);
  assert(((storage.l2DspAxi[0x80] >> 2) & 0x73) == small);
  assert(((storage.l2DspAxi[0x89] >> 2) & 0x73) == 0x13);
  assert(!appStackTable[0] && !appStackTable[17]);
  assert(((appStackTable[1] >> 2) & 0x73) == small);
  assert(((imageTables[0][0] >> 2) & 0x73) == 0x13);
  assert(!(imageTables[0][0] & 1) && (imageTables[1][0] & 1));
  assert(!imageTables[1][16]);
  assert(storage.l2PrivReg[16] == (enabled ? L2C_BASE | 0x17 : 0));
}
int main(void) {
  check(false, false);
  check(true, false);
  check(true, true);
}
'''
        program = re.sub(r'extern const u32 [^;]*;', '', program)

        self.compile_and_run(program)

    @staticmethod
    def compile_and_run(program):
        with tempfile.TemporaryDirectory(dir=ROOT / 'build/host') as folder:
            exe = Path(folder) / 'mmu'
            subprocess.run([os.environ.get('CC', 'cc'), '-std=c2x', '-D__ARM11__',
                            '-Ilibraries/libn3ds/include', '-Wno-pointer-to-int-cast',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                            '-x', 'c', '-', '-o', exe], cwd=ROOT, input=program, text=True, check=True)
            subprocess.run([exe], check=True)

    def test_pxi_buffer_handoffs(self):
        source = (ROOT / 'libraries/libn3ds/source/drivers/pxi.c').read_text()
        commands = source[source.index('static bool transaction_active;'):source.index('u32 PXI_sendCmd(')]
        # Model the 32-bit wire descriptors on a 64-bit host. A request with
        # one input and one output must drain before publish and on reacquire.
        self.compile_and_run('''
#include <assert.h>
#include <stdlib.h>
#include "types.h"
typedef struct {u32 ptr, size;} IpcBuffer;
typedef int Pxi;
static u32 g_lastResp[2];
static bool pxi_protocol_error;
static unsigned step;
#define fb_assert assert
#define IPC_MAX_PARAMS 14
#define IPC_CMD_RESP_FLAG BIT(15)
#define IPC_CMD_SEND_BUFS_MASK(cmd) (((cmd)>>6) & 3u)
#define IPC_CMD_RECV_BUFS_MASK(cmd) (((cmd)>>4) & 3u)
#define IPC_CMD_PARAMS_MASK(cmd) ((cmd) & 15u)
#define platform_fault(reason) abort()
#define platform_ticks() 1u
#define platform_ticks_per_ms() 1u
#define firmftp_ipc_timeout_ms(cmd) 100u
#define panic() abort()
#define getPxiRegs() NULL
#define getFifoError(pxi) false
#define sendSyncRequest(pxi) assert(step == 4)
static void sendWord(Pxi *pxi, u32 value) {
  assert(step == 3 || step == 4);
  step = 4;
}
static void cleanDCacheRange(u32 ptr, u32 len) {
  assert(step++ == 0 && ptr == 32 && len == 32);
}
static void flushDCacheRange(u32 ptr, u32 len) {
  assert(step++ == 1 && ptr == 64 && len == 32);
}
static void new3ds_outer_sync(void) {
  assert(step == 2 || step == 4);
  ++step;
}
static void invalidateDCacheRange(u32 ptr, u32 len) {
  assert(step++ == 5 && ptr == 64 && len == 32);
}
''' + commands + '''
int main(void) {
  u32 cmd = 0x50, result = 0, buffers[] = {32, 32, 64, 32};
  assert(PXI_beginCmd(cmd, buffers, 4));
  assert(!PXI_pollCmd(&result) && step == 4);
  g_lastResp[0] = cmd | IPC_CMD_RESP_FLAG;
  assert(PXI_pollCmd(&result) && step == 6);
}
''')

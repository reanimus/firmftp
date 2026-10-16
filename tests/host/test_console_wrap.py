"""Execute the patched upstream character routine with framebuffer/row stubs."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]

class ConsoleWrap(unittest.TestCase):
    def test_actual_console_character_wrap_and_newline(self):
        source=(ROOT/'libraries/libn3ds/source/arm11/console.c').read_text()
        start=source.index('void consolePrintChar(int c) {')
        end=source.index('\nvoid consoleClear(',start)
        function=source[start:end]
        program=r'''
#include <assert.h>
#include <stdbool.h>
typedef struct Console {int cursorX,cursorY,windowWidth,windowX,tabSize;bool (*PrintChar)(struct Console *,int);} Console;
static Console state,*currentConsole=&state;
static unsigned advances,draws;
static void newRow(void){++advances;++state.cursorY;}
static void consoleDrawChar(int c){(void)c;assert(state.cursorX>=0&&state.cursorX<66);++draws;}
static void GFX_flushBuffers(void){}
'''+function+r'''
int main(void){
 state.windowWidth=66;state.tabSize=3;
 for(int n=65;n<=67;++n){
  state.cursorX=state.cursorY=0;advances=draws=0;
  for(int i=0;i<n;++i)consolePrintChar('x');
  assert(draws==(unsigned)n&&advances==(unsigned)(n>66));
  consolePrintChar('\n');assert(advances==(unsigned)(n>66?2:1)&&state.cursorX==0);
  consolePrintChar('y');assert(state.cursorX==1&&advances==(unsigned)(n>66?2:1));
 }
 state.cursorX=state.cursorY=0;advances=0;
 for(int i=0;i<66;++i)consolePrintChar('x');
 consolePrintChar('\n');consolePrintChar('\n');assert(advances==2);
 state.cursorX=state.cursorY=0;advances=0;
 for(int i=0;i<132;++i)consolePrintChar('x');
 assert(advances==1&&state.cursorX==66);consolePrintChar('\n');assert(advances==2);
 state.cursorX=state.cursorY=0;advances=0;
 for(int i=0;i<66;++i)consolePrintChar('x');
 consolePrintChar('\r');assert(advances==0&&state.cursorX==0);
 consolePrintChar('\n');assert(advances==1);
 return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='console-wrap-',dir=ROOT/'build/host') as tmp:
            c=Path(tmp)/'test.c';exe=Path(tmp)/'test';c.write_text(program)
            subprocess.run([os.environ.get('HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(c),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

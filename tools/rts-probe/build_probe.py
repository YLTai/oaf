#!/usr/bin/env python3
"""Build the standalone GBA probe with devkitARM or LLVM, no GBA SDK needed."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
import sys

def run(*args):
    subprocess.run([str(a) for a in args], check=True)

def main(demo=False):
    out = HERE / ('rts_demo.gba' if demo else 'rts_probe.gba')
    source = 'gba_rts.c' if demo else 'gba_probe.c'
    startup = 'start_rts.s' if demo else 'start.s'
    prefix = Path(os.environ['DEVKITARM']) / 'bin' if os.getenv('DEVKITARM') else None
    gcc = str(prefix / 'arm-none-eabi-gcc') if prefix else shutil.which('arm-none-eabi-gcc')
    if gcc and Path(gcc).is_file():
        cc = [gcc]
        ld = [str(Path(gcc).with_name('arm-none-eabi-ld'))]
        objcopy = str(Path(gcc).with_name('arm-none-eabi-objcopy'))
    else:
        cc = ['clang', '--target=arm-none-eabi']
        ld = ['ld.lld']
        objcopy = 'llvm-objcopy'
    flags = ['-mcpu=arm7tdmi', '-marm', '-ffreestanding', '-fno-builtin', '-fno-unwind-tables',
             '-fno-asynchronous-unwind-tables', '-O2', '-Wall', '-Wextra', '-Werror']
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        run(*cc, *flags, '-I', ROOT / 'include', '-c', HERE / source, '-o', tmp / 'gba.o')
        run(*cc, '-mcpu=arm7tdmi', '-marm', '-c', HERE / startup, '-o', tmp / 'start.o')
        run(*ld, '-T', HERE / 'gba.ld', tmp / 'start.o', tmp / 'gba.o', '-o', tmp / 'probe.elf')
        run(objcopy, '-O', 'binary', tmp / 'probe.elf', tmp / 'probe.gba')
        data = bytearray((tmp / 'probe.gba').read_bytes())
        assert data[0xac:0xb0] == (b'RTS2' if demo else b'RTS1')
        assert data[0xc0:0xd0] == (b'OAFRTS-DEMO-V2!!' if demo else b'OAFRTS-PROBE-V1!')
        assert len(data) < 1024 * 1024 and data[0xb2] == 0x96
        data[0xbd] = (-sum(data[0xa0:0xbd]) - 0x19) & 255
        out.write_bytes(data)
    print(f'Built {out.name}: {out.stat().st_size} bytes (OAF direct boot only)')

if __name__ == '__main__':
    main('--demo' in sys.argv)

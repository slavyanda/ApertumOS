"""Link trusted, freestanding C programs for the Native x86-64 process ABI."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent
TEXT = 0xffff800000003000
RODATA = 0xffff800000014000


def image(raw):
    # Reject writable globals, dynamic linking, relocations and unexpected
    # sections. Only the instruction and literal bytes are embedded in EFI.
    if (len(raw) < 64 or raw[:6] != b'\x7fELF\x02\x01' or
            struct.unpack_from('<HHIQ', raw, 16) != (2, 62, 1, TEXT)):
        raise ValueError('bad Native ELF entry')
    at, = struct.unpack_from('<Q', raw, 40)
    stride, count, = struct.unpack_from('<HH', raw, 58)
    if stride != 64 or at + count * stride > len(raw):
        raise ValueError('bad section table')
    sections = {}
    for i in range(count):
        _, kind, flags, va, offset, size, *_ = struct.unpack_from('<IIQQQQIIQQ', raw, at+i*stride)
        if not size:
            continue
        if kind in (4, 6, 9):
            raise ValueError('unresolved relocations or dynamic section')
        if not flags & 2:
            continue
        if (kind != 1 or offset + size > len(raw) or va in sections or
                (va, flags & ~0x30) not in ((TEXT, 6), (RODATA, 2))):
            raise ValueError('unexpected loadable section')
        sections[va] = raw[offset:offset+size]
    code, strings = sections.get(TEXT, b''), sections.get(RODATA, b'')
    if not 0 < len(code) <= 16*4096 or len(strings) > 11*4096:
        raise ValueError('invalid Native process size')
    return struct.pack('<4sIII', b'APN1', len(code), len(strings), 0) + code + strings


def compile_program(source, out):
    zig = [sys.executable, '-m', 'ziglang']
    with tempfile.TemporaryDirectory(prefix='apertum-native-') as folder:
        obj = Path(folder)/'program.o'
        elf = Path(folder)/'program.elf'
        subprocess.run(zig+['cc', '-target', 'x86_64-freestanding-none',
            '-ffreestanding', '-fno-stack-protector', '-fno-builtin',
            '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
            '-fno-jump-tables', '-mno-red-zone', '-mgeneral-regs-only',
            '-mno-sse', '-mno-sse2', '-mno-mmx', '-fno-vectorize',
            '-fno-slp-vectorize', '-fPIC', '-O2', '-g0', '-Wall', '-Wextra',
            '-Werror', '-I', ROOT/'native', '-c', source, '-o', obj], check=True)
        subprocess.run(zig+['ld.lld', '--no-undefined', '-static',
            '-T', ROOT/'native/layout.ld', '-o', elf, obj], check=True)
        out.write_bytes(image(elf.read_bytes()))


if __name__ == '__main__':
    for name in sys.argv[1:]:
        compile_program(ROOT/'native'/(name+'.c'), Path(name+'.apn'))

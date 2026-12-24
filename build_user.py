"""Build the freestanding x86-64 A1 interpreter for inclusion in Native."""
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
import tempfile


def extract_code(elf):
    # No ELF loader in the kernel. Accept only one RX section with the entry
    # at byte zero. Fail the build on helper-library calls or constant pools.
    if elf[:6] != b'\x7fELF\x02\x01' or unpack_from('<HH', elf, 16) != (1, 62):
        raise ValueError('expected an x86-64 ELF object')
    table, = unpack_from('<Q', elf, 40)
    stride, count, = unpack_from('<HH', elf, 58)
    sections = [unpack_from('<IIQQQQIIQQ', elf, table + n*stride)
                for n in range(count)]
    if any(s[1] in (4, 9) and s[5] for s in sections):
        raise ValueError('A1 code must be relocation-free')
    [(index, section)] = [(i, s) for i, s in enumerate(sections)
                          if s[2] & 2 and s[5]]
    start, size = section[4:6]
    if section[1:3] != (1, 6) or size > 4096 or start + size > len(elf):
        raise ValueError('expected at most one page of read-only executable code')
    [symbols] = [s for s in sections if s[1] == 2]
    strings = sections[symbols[6]][4]
    for offset in range(symbols[4], symbols[4] + symbols[5], symbols[9]):
        name, info, _, sec, addr, length = unpack_from('<IBBHQQ', elf, offset)
        if (info == 0x12 and sec == index and addr == 0 and length == size
                and elf.startswith(b'a1_entry\0', strings + name)):
            return elf[start:start + size]
    raise ValueError('a1_entry must occupy the entire code image')


def build():
    source = Path(__file__).with_name('a1_user.c')
    with tempfile.TemporaryDirectory(prefix='apertum-a1-') as tmp:
        obj = Path(tmp) / 'a1_user.o'
        subprocess.run([sys.executable, '-m', 'ziglang', 'cc', '-target',
                        'x86_64-freestanding-none', '-ffreestanding',
                        '-fno-stack-protector', '-fno-asynchronous-unwind-tables',
                        '-fno-unwind-tables', '-fno-jump-tables', '-fno-builtin',
                        '-mno-red-zone', '-mgeneral-regs-only', '-mno-sse',
                        '-mno-sse2', '-mno-mmx', '-fno-vectorize',
                        '-fno-slp-vectorize', '-fPIC', '-O2',
                        '-g0', '-c', source, '-o', obj], check=True)
        Path('a1_user.bin').write_bytes(extract_code(obj.read_bytes()))


if __name__ == '__main__':
    build()

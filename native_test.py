"""Exercise the actual Native C ABI, traps and timer preemption in QEMU."""
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
import tempfile

from build_native import compile_program
from build_tls import zig
from pc.build.fat32 import make_image
from user_mode_test import ROOT, boot


def build(directory):
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=directory)

    run(sys.executable, ROOT / 'build_user.py')
    compile_program(ROOT/'native/probe.c', directory/'probe.apn')
    compile_program(ROOT/'native/web.c', directory/'web.apn')
    compile_program(ROOT/'native/search.c', directory/'search.apn')
    code = [(directory/name).read_bytes() for name in ('a1_user.bin', 'probe.apn', 'web.apn', 'search.apn')]
    run(zig, 'cc', '-target', 'x86_64-windows-gnu', '-ffreestanding',
        '-fno-stack-protector', '-mno-red-zone', '-fno-builtin', '-O2',
        '-DUSER_HASH=' + sha256(b''.join(code)).hexdigest(),
        '-c', ROOT/'test_native.c', '-o', 'test.obj')
    run(zig, 'lld-link', '/entry:boot', '/subsystem:efi_application',
        '/nodefaultlib', '/out:test.efi', 'test.obj')
    efi = (directory/'test.efi').read_bytes()
    assert all(pic in efi for pic in code)
    (directory/'test.img').write_bytes(make_image({'EFI/BOOT/BOOTX64.EFI': efi}))


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='apertum-native-') as tmp:
        directory = Path(tmp)
        build(directory)
        boot(directory, 'max', 'PASS Native CPL3')
        boot(directory, 'qemu64,-nx', 'PASS NX unavailable')

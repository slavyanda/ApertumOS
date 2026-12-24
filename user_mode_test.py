"""Boot the Native CPL3 test EFI on QEMU TCG, with and without CPU NX."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from build_tls import zig
from gate_check import check_gate
from pc.build.fat32 import make_image


ROOT = Path(__file__).resolve().parent


def build(directory, bench=False):
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=directory)

    run(sys.executable, ROOT / 'build_user.py')
    code = (directory / 'a1_user.bin').read_bytes()
    run(zig, 'cc', '-target', 'x86_64-windows-gnu', '-ffreestanding',
        '-fno-stack-protector', '-mno-red-zone', '-fno-builtin', '-O2',
        f'-DUSER_BENCH={int(bench)}',
        '-DA1_USER_HASH=' + sha256(code).hexdigest(),
        '-c', ROOT / 'test_user_mode.c', '-o', 'test.obj')
    run(zig, 'lld-link', '/entry:boot', '/subsystem:efi_application',
        '/nodefaultlib', '/out:test.efi', 'test.obj')
    efi = (directory / 'test.efi').read_bytes()
    if code not in efi:
        raise RuntimeError('Test EFI does not contain the current A1 interpreter')
    (directory / 'test.img').write_bytes(make_image({'EFI/BOOT/BOOTX64.EFI': efi}))


def boot(directory, cpu, expected, bench=False, smp=1):
    check_gate((directory/'test.efi').read_bytes())
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF')).resolve()
    cmd = ['qemu-system-x86_64', '-machine', 'q35,accel=tcg', '-cpu', cpu,
           '-smp', str(smp), '-m', '256', '-display', 'none', '-net', 'none', '-vga', 'std',
           '-no-reboot', '-debugcon', 'file:debug.log',
           '-device', 'isa-debug-exit,iobase=0x501,iosize=0x1',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd',
           '-device', 'qemu-xhci',
           '-drive', 'file=test.img,format=raw,if=none,snapshot=on,id=usb',
           '-device', 'usb-storage,drive=usb']
    for key in ('BIOS', 'QDIR'):
        if key in os.environ:
            cmd.extend(['-L', str(Path(os.environ[key]).resolve())])
    rc = subprocess.run(cmd, cwd=directory, timeout=120).returncode
    result = (directory / 'debug.log').read_text(errors='replace').strip()
    if (rc != 33 or not result.rpartition('\n')[2].startswith(expected)
            or result.count('BENCH ') != (3 if bench else 0)):
        raise AssertionError(f'CPU {cpu}, QEMU status {rc}, output {result!r}')
    print(cpu, result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bench', action='store_true',
                        help='time 4096 userRun calls per case (ret, A1 budgets 4 and 1024) in ~100 Hz PIT ticks')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='apertum-cpl3-') as tmp:
        directory = Path(tmp)
        build(directory, args.bench)
        boot(directory, 'max', 'PASS CPL3', args.bench)
        boot(directory, 'qemu64,-nx', 'PASS NX unavailable')

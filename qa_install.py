"""End-to-end installation test on an ephemeral, file-backed IDE disk only.

Run from the build tree after 'python3 build.py --setup'. Requires QEMU, OVMF,
Pillow and Tesseract (eng). Override OVMF_CODE / OVMF_VARS for custom firmware.
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess as sp
import tempfile
import time
import zlib

from PIL import Image

ISO = 'ApertumOS-0.7.0.3-prev-Setup-x86_64.iso'
SIZE = 256 << 20
FW = Path(os.getenv('OVMF', '/usr/share/OVMF'))
CODE = Path(os.getenv('OVMF_CODE', FW / 'OVMF_CODE_4M.fd'))
VARS = Path(os.getenv('OVMF_VARS', FW / 'OVMF_VARS_4M.fd'))


def digest(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def read_file(path, name):
    """Independently verify and read a text file from the newest AFS3 generation."""
    with open(path, 'rb') as disk:
        slots = []
        for slot in (0, 1):
            disk.seek((12288 + 4096 + 512 * slot) * 512)
            idx = bytearray(disk.read(421 * 512))
            magic, gen, *_, crc = struct.unpack_from('<8I', idx)
            struct.pack_into('<I', idx, 28, 0)
            if magic == 0x33534641 and zlib.crc32(idx) == crc:
                slots.append((gen, idx))
        if not slots:
            return None
        gen, idx = max(slots)
        for i in range(768):
            key, folder, kind = struct.unpack_from('<256s2I', idx, 512 + 280 * i)
            if kind and folder == 768 and key.split(b'\0')[0] in (b'proc', b'dev'):
                raise RuntimeError(f'Virtual mount accidentally persisted in inode {i}')
        parent = 768
        for part in ('home', 'guest', name):
            for i in range(768):
                key, folder, kind, n, bank, crc, flags = struct.unpack_from(
                    '<256s6I', idx, 512 + 280 * i)
                if (kind and not flags and folder == parent and
                        key.split(b'\0')[0] == part.encode('ascii')):
                    parent = i
                    break
            else:
                return None
        if kind != 1 or bank > 1 or n >= 131072:
            return None
        disk.seek((12288 + 5120 + (parent * 2 + bank) * 256) * 512)
        data = disk.read(n)
        if zlib.crc32(data) == crc:
            return gen, data
    return None


class Machine:
    def __init__(self, process, root, evidence):
        self.p, self.root, self.evidence = process, root, evidence
        if 'QMP' not in self.read():
            raise RuntimeError('No QMP greeting')
        self.run('qmp_capabilities')

    def read(self):
        line = self.p.stdout.readline()
        if not line:
            raise RuntimeError(f'VM exited with code {self.p.poll()}')
        return json.loads(line)

    def run(self, cmd, **args):
        self.p.stdin.write(json.dumps({'execute': cmd, 'arguments': args}) + '\n')
        self.p.stdin.flush()
        while True:
            result = self.read()
            if 'error' in result:
                raise RuntimeError(result['error'])
            if 'return' in result:
                return result['return']

    def key(self, key):
        response = self.run('human-monitor-command',
                            **{'command-line': f'sendkey {key} 45'})
        if response:
            raise RuntimeError(response)
        time.sleep(0.15)

    def type_line(self, text):
        keys = {' ': 'spc', '>': 'shift-dot', '|': 'shift-backslash', '/': 'slash'}
        for ch in text:
            self.key('shift-' + ch.lower() if ch.isupper() else keys.get(ch, ch))
        self.key('ret')

    def grab(self):
        path = self.root / 'screen.ppm'
        self.run('screendump', filename=str(path))
        return path

    def snapshot(self, tag):
        with Image.open(self.grab()) as im:
            im.save(self.evidence / f'{tag}.png')

    def prompt(self, pattern, tag, timeout=50):
        """Never type the confirmation while the blank-disk check is running."""
        last = ''
        end = time.monotonic() + timeout
        previous = None
        while time.monotonic() < end:
            path = self.grab()
            current = digest(path)
            if current != previous:
                previous = current
                last = sp.check_output(['tesseract', str(path), 'stdout', '-l', 'eng',
                                        '--psm', '6'], stderr=sp.DEVNULL, text=True,
                                       env=dict(os.environ, OMP_THREAD_LIMIT='1'))
                if re.search(pattern, last, re.I):
                    self.snapshot(tag)
                    print('screen', tag, flush=True)
                    return
            time.sleep(0.35)
        self.snapshot('failure-' + tag)
        raise TimeoutError(f'Missing {tag} prompt. Last OCR text {last!r}')

    def desktop(self):
        end = time.monotonic() + 60
        while time.monotonic() < end:
            with Image.open(self.grab()) as im:
                if im.width >= 1024 and im.height >= 720 and im.getcolors(2048) is None:
                    time.sleep(1.3)
                    return
            time.sleep(0.4)
        self.snapshot('failure-desktop')
        raise TimeoutError('No graphical desktop')

    def written(self, path, name, expected, tag):
        end = time.monotonic() + 18
        while time.monotonic() < end:
            item = read_file(path, name)
            if item and item[1] == expected:
                print(f'AFS3 /home/guest/{name} gen {item[0]} CRC OK', flush=True)
                time.sleep(0.65)
                self.snapshot(tag)
                return item[0]
            time.sleep(0.25)
        self.snapshot('failure-' + tag)
        raise RuntimeError(f'AFS3 missing or wrong data for {name}: {item!r}')


@contextlib.contextmanager
def machine(root, evidence, cd, index=0):
    nvram = root / 'vars.fd'
    shutil.copyfile(VARS, nvram)
    cmd = ['qemu-system-x86_64', '-machine', 'pc', '-cpu', 'max', '-m', '1536',
           '-display', 'none', '-vga', 'std', '-nic', 'none', '-qmp', 'stdio',
           '-monitor', 'none', '-serial', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={CODE}',
           '-drive', f'if=pflash,format=raw,file={nvram}',
           '-drive', f'file={root}/scratch.raw,format=raw,if=ide,index={index}']
    if cd:
        cmd += ['-boot', 'd', '-cdrom', ISO]
    else:
        cmd += ['-boot', 'c']
    with sp.Popen(cmd, stdin=sp.PIPE, stdout=sp.PIPE, text=True) as p:
        try:
            yield Machine(p, root, evidence)
        finally:
            if p.poll() is None:
                try:
                    p.stdin.write('{"execute":"quit"}\n')
                    p.stdin.flush()
                except BrokenPipeError:
                    pass
                try:
                    p.wait(timeout=8)
                except sp.TimeoutExpired:
                    p.kill()
                    p.wait()


def test(root, evidence):
    path = root / 'scratch.raw'
    with open(path, 'xb') as f:
        f.truncate(SIZE)
    print('ISO SHA256', digest(ISO), flush=True)
    with machine(root, evidence, True) as vm:
        vm.prompt(r'Safe graphics|Boot diagnostics', 'boot')
        vm.key('i')
        vm.prompt(r'in uppercase|other input cancels', 'confirm', 240)
        vm.type_line('INSTALL')
        vm.prompt(r'Installation verified|Eject ISO and restart', 'verified')
        vm.key('ret')
        if vm.p.wait(timeout=15) != 0:
            raise RuntimeError('UEFI shutdown failed')
    if digest(path) != digest('reference.raw'):
        raise RuntimeError('Installed disk differs from build reference')
    print('PASS disk matches entire 256 MiB build image', flush=True)

    # The second guest only sees the filename. The unique payload must be read
    # from the first guest's committed disk state, never from test input.
    payload = 'apertum' + secrets.token_hex(4)
    expected = (payload + '\n').encode()
    with machine(root, evidence, False) as vm:
        vm.prompt(r'Safe graphics|Boot diagnostics', 'disk-boot')
        vm.key('2')
        vm.key('ret')
        vm.desktop()
        vm.key('f4')
        time.sleep(0.8)
        vm.type_line(f'echo {payload} > proof')
        first = vm.written(path, 'proof', expected, 'disk-write')
    with machine(root, evidence, False) as vm:
        vm.prompt(r'Safe graphics|Boot diagnostics', 'cold-boot')
        vm.desktop()  # no keyboard input until the disk-only menu times out
        vm.key('f4')
        time.sleep(0.8)
        vm.type_line('cat proof')
        vm.type_line('cat proof | grep apertum > checked')
        second = vm.written(path, 'checked', expected, 'disk-read')
        vm.type_line('cat /proc/version > kernel')
        version = b'ApertumOS Unix 0.7.0.3-prev x86_64\n'
        third = vm.written(path, 'kernel', version, 'disk-vfs')
        if not first < second < third:
            raise RuntimeError('AFS3 generation did not advance')
    print('PASS cold boot without ISO and AFS3 round trip', flush=True)
    print('PASS guest copied /proc/version and AFS3 omitted /proc and /dev', flush=True)
    prior = digest(path)
    with machine(root, evidence, True) as vm:
        vm.prompt(r'Safe graphics|Boot diagnostics', 'reinstall')
        vm.key('i')
        vm.prompt(r'is not empty|Installation blocked', 'refused')
    if digest(path) != prior:
        raise RuntimeError('Non-blank disk changed on rejected install')
    print('PASS non-blank disk refused and SHA256 unchanged', flush=True)


def live(vm):
    vm.key('5')
    vm.key('ret')
    vm.prompt(r'boot services available|Graphics and disk checks', 'diagnostics')
    vm.key('ret')
    vm.prompt(r'Safe graphics|Boot diagnostics', 'return-menu')
    vm.key('up')  # one row above diagnostics is Safe graphics
    vm.key('ret')
    vm.desktop()
    with Image.open(vm.grab()) as im:
        if im.size != (1024, 768):
            raise RuntimeError(f'Unexpected safe graphics mode {im.size}')
    vm.key('f4')
    time.sleep(0.7)
    vm.type_line('echo zebracheck > volatile')
    vm.type_line('cat volatile')
    vm.prompt(r'zebracheck[\s\S]+zebracheck', 'live-write')
    print('PASS diagnostics, arrow navigation, safe mode 1024x768, live file', flush=True)


def guard(root, evidence, case):
    path = root / 'scratch.raw'
    with open(path, 'xb') as f:
        f.truncate(SIZE // 2 if case == 'size' else SIZE)
        if case == 'last':
            f.seek(SIZE - 1)
            f.write(b'X')
    print('ISO SHA256', digest(ISO), flush=True)
    prior = digest(path)
    with machine(root, evidence, True, 1 if case == 'port' else 0) as vm:
        vm.prompt(r'Safe graphics|Boot diagnostics', case + '-boot')
        if case != 'live':
            vm.key('i')
        if case == 'live':
            live(vm)
        elif case in ('port', 'size'):
            vm.prompt(r'No eligible disk|IDE0 master|IDEO master', case + '-blocked')
        elif case == 'last':
            vm.prompt(r'is not empty|Installation blocked', 'last-byte-blocked', 240)
        else:
            vm.prompt(r'in uppercase|other input cancels', 'cancel-confirm', 240)
            vm.key('i')  # lowercase must cancel, never accept as uppercase I
            vm.prompt(r'Cancelled|No writes', 'cancelled')
    if digest(path) != prior:
        raise RuntimeError(f'Disk changed during {case} check')
    print(f'PASS installer guard {case} and disk SHA256 unchanged', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--evidence', type=Path, default=Path('qa-install'))
    parser.add_argument('--guard', choices=('size', 'port', 'last', 'cancel', 'live'),
                        help='Run one extra no-write case instead of the full install.')
    args = parser.parse_args()
    args.evidence.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory() as temp:
        if args.guard:
            guard(Path(temp), args.evidence, args.guard)
        else:
            test(Path(temp), args.evidence)

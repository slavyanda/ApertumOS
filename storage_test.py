"""QEMU tests on private copies of AFS3 and Live media, with PS/2 disabled."""
import argparse
from hashlib import sha256
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import zlib

from disk import AFS3, DATA
from export import snapshot
from mouse_test import Monitor, boot_files
from pc.build.fat32 import make_image

DEVICES = {
    'ahci': 'ide-hd,drive=disk,bus=ide.0',
    'nvme': 'nvme,drive=disk,serial=APNATIVE03',
    'usb': 'usb-storage,drive=disk,bus=xhci.0,id=bootstick',
}
SAMPLE = bytes(range(256)) * 320 + b'wrapped'
LIVE = 'ApertumOS-0.7.7.1-Live-x86_64.iso'


def line(q, command):
    send={'@':'shift-2','.':'dot','/':'slash','-':'minus','_':'shift-minus','=':'equal',
          '+':'shift-equal','"':'shift-apostrophe',':':'shift-semicolon',
          '>':'shift-dot','<':'shift-comma','|':'shift-backslash',
          '*':'shift-8','(':'shift-9',')':'shift-0','^':'shift-6'}
    q.keys(*(send.get(c,c) for c in command), 'ret')


def verify_word(q):
    # Compare the result of "cat" against a freshly typed reference.
    q.keys(*'passed')
    def equal(p):
        def word(x, y):
            return [p((x+i, y+j)) for j in range(18) for i in range(54)]
        reference = word(500, 516)
        return len(set(reference)) > 2 and word(480, 476) == reference
    q.wait('readback', equal)
    q.keys(*(['backspace'] * 6))


def desktop(q, before=None):
    boot_files(q, before)
    q.keys('f4')


def exercise(q, kind):
    desktop(q)
    line(q, 'disks')
    if kind == 'fat':
        q.request('device_add', driver='usb-storage', bus='xhci.0', drive='disk', id='stick')
        time.sleep(1)
        line(q, 'usb ls')
        line(q, 'usb get hello.txt')
        line(q, 'cat hello.txt')
        verify_word(q)
        line(q, 'usb get large.bin')
        line(q, 'cp large.bin copy.bin')
        line(q, 'usb put copy.bin')
        line(q, 'write out.txt passed')
        line(q, 'usb put out.txt')
        line(q, 'write out.txt replace')
        line(q, 'usb put out.txt')
        q.detach('stick')
        time.sleep(1)
        line(q, 'cat hello.txt')
        verify_word(q)
    else:
        line(q, 'write proof passed')
        line(q, 'sync')
        if kind == 'unplug':
            time.sleep(.5)
            q.detach('bootstick')
            time.sleep(.8)
            q.request('device_add', driver='usb-storage', bus='xhci.0', drive='two', id='replacement')
            time.sleep(1)
            line(q, 'write after removal')
            line(q, 'sync')
            line(q, 'cat proof')
            verify_word(q)
            q.request('quit')
            return
        if kind in ('corrupt', 'ambiguous'):
            time.sleep(.5)
            q.request('quit')
            return
        before = q.resets
        line(q, 'reboot')
        q.keys('ret')
        desktop(q, before)
        line(q, 'cat proof')
        verify_word(q)
    line(q, 'shutdown')
    q.keys('ret')


def fat_check(raw, expected=None):
    # Independent FAT32 reader for the fixed layout in pc/build/fat32.py.
    fat = (2048+32)*512
    data = fat+2*993*512
    assert raw[fat:fat+993*512] == raw[fat+993*512:data]
    def cluster(c):
        assert 2 <= c < (len(raw)-data)//512+2
        offset = data+(c-2)*512
        return raw[offset:offset+512]
    root = cluster(2)
    files = {}
    seen = {2, 3, 4}
    for pos in range(0, 512, 32):
        entry = root[pos:pos+32]
        if not entry[0]:
            break
        if entry[11] != 32:
            continue
        name = entry[:11]
        assert name not in files
        c = struct.unpack_from('<H', entry, 20)[0] << 16 | struct.unpack_from('<H', entry, 26)[0]
        size = struct.unpack_from('<I', entry, 28)[0]
        contents = bytearray()
        while c < 0x0ffffff8:
            assert c not in seen
            seen.add(c)
            contents.extend(cluster(c))
            c = struct.unpack_from('<I', raw, fat+4*c)[0] & 0x0fffffff
        assert len(contents) == ((size+511)//512)*512
        files[name] = contents[:size]
    assert files == (expected or {b'HELLO   TXT': b'passed', b'LARGE   BIN': SAMPLE,
                     b'COPY    BIN': SAMPLE, b'OUT     TXT': b'passed'})


def run(kind, tmp):
    disk = tmp/'disk.raw'
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF'))
    cmd = ['qemu-system-x86_64', '-machine', 'q35,i8042=off', '-cpu', 'max', '-m', '1536',
           '-vga', 'std', '-display', 'none', '-net', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd',
           '-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0',
           '-device', 'usb-mouse,bus=xhci.0',
           '-drive', f'file={disk},format=raw,if=none,id=disk']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd += ['-L', os.environ[key]]
    if kind == 'fat':
        image = make_image({'HELLO.TXT': b'passed', 'LARGE.BIN': SAMPLE})
        image[450] = 12  # MBR FAT32 data partition
        disk.write_bytes(image)
        cmd += ['-cdrom', LIVE, '-boot', 'order=d']
    else:
        shutil.copyfile('reference.raw', disk)
        cmd += ['-device', DEVICES.get(kind, DEVICES['usb' if kind == 'unplug' else 'ahci'])]
        if kind == 'corrupt':
            with disk.open('r+b') as f:
                # OVMF may repair an invalid CRC before the kernel starts.
                # Make each header independently valid but disagree on GUID.
                f.seek(-512, 2)
                h = bytearray(f.read(512))
                h[56] ^= 1
                struct.pack_into('<I', h, 16, 0)
                struct.pack_into('<I', h, 16, zlib.crc32(h[:92]))
                f.seek(-512, 2)
                f.write(h)
        if kind in ('ambiguous', 'unplug'):
            other = tmp/'second.raw'
            shutil.copyfile(disk, other)
            cmd += ['-drive', f'file={other},format=raw,if=none,id=two']
            if kind == 'ambiguous':
                cmd += ['-device', 'nvme,drive=two,serial=APSECOND03']
        # Retain exactly the bytes about to be booted. A parallel build can
        # replace reference.raw while the guest is running.
        old = disk.read_bytes()
        before = sha256(old).digest()
    with socket.socket(socket.AF_UNIX) as server:
        path = str(tmp/'qmp.sock')
        server.bind(path)
        server.listen(1)
        server.settimeout(15)
        proc = subprocess.Popen(cmd + ['-qmp', 'unix:' + path])
        try:
            sock, _ = server.accept()
            with sock:
                sock.settimeout(15)
                q = Monitor(sock, tmp)
                try:
                    exercise(q, kind)
                    if proc.wait(timeout=15):
                        raise RuntimeError('Unexpected QEMU exit')
                except Exception:
                    if os.getenv('APERTUM_FRAMES') and proc.poll() is None:
                        frame = Path(os.environ['APERTUM_FRAMES']) / (kind+'.ppm')
                        q.request('screendump', filename=str(frame.resolve()))
                    raise
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)
    raw = disk.read_bytes()
    if kind == 'fat':
        fat_check(raw)
        assert raw[:2048*512] == image[:2048*512]
    elif kind in ('ambiguous', 'corrupt'):
        assert sha256(raw).digest() == before
        if kind == 'ambiguous':
            assert sha256(other.read_bytes()).digest() == before
    else:
        assert sha256(raw).digest() != before
        first = (DATA+4096)*512
        end = AFS3.data_offset(AFS3.count, 0)
        assert raw[:first] == old[:first] and raw[end:] == old[end:]
        copies = [snapshot(raw, i) for i in (0, 1)]
        assert all(copies)
        assert max(copies, key=lambda x: x[0])[1]['proof'] == b'passed'
        if kind == 'unplug':
            assert sha256(other.read_bytes()).digest() == before
    print('PASS', kind, flush=True)


if __name__ == '__main__':
    targets = (*DEVICES, 'fat', 'corrupt', 'ambiguous', 'unplug')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=(*targets, 'all'), default='all', nargs='?')
    target = parser.parse_args().target
    for name in targets if target == 'all' else [target]:
        with tempfile.TemporaryDirectory() as directory:
            run(name, Path(directory))

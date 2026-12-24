"""Install from the real Live media and cold boot private SATA/NVMe images."""
import argparse
from contextlib import contextmanager
from hashlib import file_digest
import mmap
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time
import zlib
from disk import check_afs4
from export import latest, snapshot
from grow import grow
from inbox import stage

from storage_test import LIVE, Monitor, desktop, line, verify_word, make_image, fat_check

USB = 'ApertumOS-Native13-USB.img'
MIB = 1 << 20
WIDE = bytes(range(256))*300
SAMPLE = bytes(range(256))*8192+b'final partial sector'
COLORS = {'list': '68aaf3', 'scan': '67d5e8', 'confirm': 'ffcb50',
          'done': '38d996', 'busy': 'f26879', 'format': 'b92945'}


def wait(q, state):
    # A full-device scan redraws its progress on the software framebuffer.
    # Allow for unaccelerated TCG on shared hosts, particularly on NVMe.
    timeout = 900 if state in ('confirm', 'busy') else 240
    q.wait(state, lambda p: p((295, 188)) == tuple(bytes.fromhex(COLORS[state])), timeout)
    print('Reached', state, flush=True)
    capture(q, state)


def capture(q, name):
    if os.getenv('APERTUM_FRAMES'):
        frame = Path(os.environ['APERTUM_FRAMES']) / (name+'.ppm')
        q.request('screendump', filename=str(frame.resolve()))


def digest(path):
    with path.open('rb') as f:
        return file_digest(f, 'sha256').digest()


@contextmanager
def guest(tmp, kind, disk, live=False, extra=None, flash=None, tablet=False, ps2=False, cores=1,
          graphics='std', bridged=False, sound=None, usb='direct'):
    ovmf = Path(os.environ.get('OVMF', '/usr/share/OVMF'))
    cmd = ['qemu-system-x86_64', '-machine', 'q35' if ps2 else 'q35,i8042=off', '-cpu', 'max', '-smp', str(cores), '-m', '1536',
           *(['-vga','none','-device','virtio-gpu-pci,xres=1280,yres=800']
             if graphics=='gpu' else ['-vga', graphics]),
           '-display', 'none', '-net', 'none',
           '-drive', f'if=pflash,readonly=on,format=raw,file={ovmf}/OVMF_CODE_4M.fd',
           '-drive', f'if=pflash,snapshot=on,format=raw,file={ovmf}/OVMF_VARS_4M.fd',
           *(['-device', 'pcie-root-port,id=io,slot=1,chassis=1',
              '-device', 'pcie-root-port,id=media,slot=2,chassis=2'] if bridged else []),
           '-device', 'qemu-xhci,id=xhci'+(',bus=io' if bridged else ''),
           ]
    if usb=='direct':
        if not ps2:
            cmd+=['-device','usb-kbd,bus=xhci.0']
        cmd+=['-device',('usb-tablet' if tablet else 'usb-mouse')+',bus=xhci.0']
    else:
        assert not ps2 and not live and not bridged and usb in ('split','hub','nested')
        if usb=='split':
            cmd+=['-device','qemu-xhci,id=more',
                  '-device','usb-kbd,id=keys,bus=xhci.0,port=1',
                  '-device','usb-tablet,id=pointer,bus=more.0,port=2']
        else:
            cmd+=['-device','usb-hub,id=parent,bus=xhci.0,port=1,ports=4,port-power=on']
            if usb=='nested':
                cmd+=['-device','usb-hub,id=child,bus=xhci.0,port=1.4,ports=4']
            prefix='1.4' if usb=='nested' else '1'
            cmd+=['-device','usb-kbd,id=keys,bus=xhci.0,port=1.1',
                  '-device','usb-tablet,id=pointer,bus=xhci.0,port='+prefix+'.2']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd += ['-L', os.environ[key]]
    if sound:
        cmd+=['-audiodev','none,id=null']
        if sound=='ac97':
            cmd+=['-device','AC97,audiodev=null']
        else:
            assert sound in ('output','duplex','micro')
            hda='intel-hda' if sound=='output' else 'ich9-intel-hda'
            cmd+=['-device',hda,'-device','hda-'+sound+',audiodev=null']
    if live and kind in ('nvme', 'usb-sata'):
        cmd += ['-drive', f'file={USB},format=raw,if=none,snapshot=on,id=usb',
                '-device', 'usb-storage,id=stick,drive=usb,bus=xhci.0,bootindex=1']
    elif live and kind!='fat32-live':
        cmd += ['-cdrom', LIVE, '-boot', 'order=d']
    if extra:
        cmd += ['-drive', f'file={extra},format=raw,if=none,id=other',
                '-device', 'nvme,drive=other,serial=KEEP']
    if flash:
        cmd += ['-drive', f'file={flash},format=raw,if=none,id=flash']
        if kind=='fat32-live':
            assert live and flash.parent==tmp
            cmd+=['-device','usb-storage,id=portable,drive=flash,bus=xhci.0,bootindex=1']
    dev = ('virtio-blk-pci,disable-legacy=on,drive=disk,serial=APERTUM-VB13' if kind == 'virtio'
           else 'nvme,drive=disk,serial=NVME04' if kind == 'nvme'
           else 'ide-hd,drive=disk,bus=ide.0,serial=SATA04')
    if bridged:
        assert kind in ('virtio','nvme')
        dev+=',bus=media'
    cmd += ['-drive', f'file={disk},format=raw,if=none,id=disk', '-device', dev]
    with socket.socket(socket.AF_UNIX) as server:
        path = tmp/'qmp.sock'
        path.unlink(missing_ok=True)
        server.bind(str(path))
        server.listen(1)
        server.settimeout(20)
        proc = subprocess.Popen(cmd + ['-qmp', 'unix:' + str(path)])
        try:
            sock, _ = server.accept()
            with sock:
                sock.settimeout(20)
                q = Monitor(sock, tmp)
                try:
                    yield q
                    if proc.wait(timeout=20):
                        raise RuntimeError('Unexpected QEMU exit')
                except Exception:
                    if proc.poll() is None:
                        capture(q, kind+'-error')
                    raise
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)


def install(tmp, kind, disk, extra=None):
    with guest(tmp, kind, disk, True, extra) as q:
        if kind == 'ahci':
            q.wait('Boot picker', lambda p: p((268, 410)) == (23, 49, 75), 90)
            q.keys('i')
        else:
            desktop(q)
            line(q, 'install')
        wait(q, 'list')
        if extra:
            q.keys('down')
            q.wait('second disk selected', lambda p: p((302,380)) == (18,101,197))
        q.keys('ret')
        wait(q, 'scan')
        if kind == 'cancel':
            q.keys('esc')
            wait(q, 'list')
            q.request('quit')
            return
        if kind == 'reject':
            wait(q, 'busy')
            q.request('quit')
            return
        wait(q, 'confirm')
        q.keys(*'instalx', 'ret')
        wait(q, 'confirm')
        q.keys('backspace', 'l', 'ret')
        wait(q, 'done')
        q.keys('ret')


def long_line(q, command):
    # Wait for the prompt to lose both the typed command and the transfer
    # percentage. A subsequent command can then depend on the result.
    def blank(p):
        return len({p((x, y)) for x in range(513, 554) for y in range(516, 534)}) == 1
    q.keys(*('dot' if c == '.' else c for c in command))
    q.wait('typed '+command, lambda p: not blank(p))
    q.keys('ret')
    q.wait('completed '+command, blank, 240)
    capture(q, command.split()[0])


def validate(disk, initial=False, wide=False):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        end = check_afs4(raw)
        assert end == ((disk.stat().st_size//512 - 33) & ~7)
        assert raw[450] == 238 and raw[510:512] == b'\x55\xaa'
        assert struct.unpack_from('<I', raw, 458)[0] == len(raw)//512-1
        esp = 2048*512
        assert raw[esp+82:esp+90] == b'FAT32   '
        assert raw[esp:esp+1024] == raw[esp+6*512:esp+8*512]
        fat = esp+32*512
        root = fat+2*1024*512
        assert raw[fat:fat+1024*512] == raw[fat+1024*512:root]
        assert raw[root+32:root+43] == b'EFI        '
        entry = root+2*512+64
        assert raw[entry:entry+11] == b'BOOTX64 EFI'
        payload = Path('payload.bin').read_bytes()
        assert struct.unpack_from('<HI', raw, entry+26) == (5, len(payload))
        assert raw[root+1536:root+1536+len(payload)] == payload
        # APU1 never rewrites the FAT or the boot directory during an update.
        used = (len(payload) + 511) // 512
        assert struct.unpack_from('<II',raw,esp+512+488)==(131072-2080-3-used-16386,5+used)
        serial, = struct.unpack_from('<I',raw,esp+67)
        assert serial and struct.unpack_from('<I', raw, 512+56)==(serial,)
        for i,(name,first,length) in enumerate(((b'APBANKA BIN',8192,8192),(b'APBANKB BIN',16384,8192),
                                                (b'APSTATEADAT',24576,1),(b'APSTATEBDAT',24640,1))):
            slot=entry+32*(i+1)
            assert raw[slot:slot+12]==name+b'\x07'
            assert struct.unpack_from('<HI',raw,slot+26)==(first,length*512)
            assert struct.unpack_from('<'+'I'*length,raw,fat+first*4)==(*range(first+1,first+length),0xfffffff)
            if initial and i>=2:
                loc=root+(first-2)*512
                assert struct.unpack_from('<III',raw,loc)==(0x31524241,i-1,serial)
                assert raw[loc+12:loc+508]==bytes(496)
                assert struct.unpack_from('<I',raw,loc+508)==(zlib.crc32(raw[loc:loc+508]),)
        assert all(snapshot(raw, i, locations=True) for i in range(2))
        generation, items = latest(raw)
        def contents(key):
            off, length = items[key]
            return raw[off:off+length]
        if initial:
            assert generation == 2 and len(items) == 6
            assert contents('welcome.txt').startswith(b'ApertumOS Native 13')
            return
        assert contents('proof') == b'passed' and items['proof'][0] > 256*MIB
        off, size = items['big']
        assert size == (2 if wide else 260)*MIB and off+size > 256*MIB
        for pos in range(off, off+size, MIB):
            assert raw[pos:pos+MIB] == b'z'*MIB
        assert 'over' not in items
        if wide:
            assert contents('inbox/wide.bin') == WIDE
            assert contents('chunk.bin') == contents('copy.bin') == SAMPLE
        print('Verified GPT, EFI, both AFS4 copies, file CRC and bytes', generation, flush=True)


def exercise(tmp, kind, disk):
    wide = kind == 'nvme'
    flash = None
    if wide:
        staged = tmp/'wide.bin'
        staged.write_bytes(WIDE)
        with disk.open('r+b') as f, mmap.mmap(f.fileno(), 0) as raw:
            stage(raw, [staged])
        flash = tmp/'exchange.raw'
        media = make_image({'CHUNK.BIN': SAMPLE})
        media[450] = 12
        flash.write_bytes(media)
    with guest(tmp, kind, disk, flash=flash) as q:
        desktop(q)
        line(q, 'write proof passed')
        long_line(q, 'mkfile big 2 z' if wide else 'mkfile big 260 z')
        long_line(q, 'verify big')
        line(q, 'mkfile over 900')
        if wide:
            q.request('device_add', driver='usb-storage', bus='xhci.0', drive='flash', id='exchange')
            time.sleep(1)
            long_line(q, 'usb get chunk.bin')
            long_line(q, 'cp chunk.bin copy.bin')
            long_line(q, 'usb put copy.bin')
            q.detach('exchange')
            time.sleep(.8)
        line(q, 'volume')
        capture(q, 'volume')
        line(q, 'sync')
        before = q.resets
        line(q, 'reboot')
        q.keys('ret')
        desktop(q, before)
        line(q, 'cat proof')
        verify_word(q)
        line(q, 'shutdown')
        q.keys('ret')
    validate(disk, wide=wide)
    if wide:
        fat_check(flash.read_bytes(), {b'CHUNK   BIN': SAMPLE, b'COPY    BIN': SAMPLE})
        # Boot a separate enlarged copy and require a real allocation in
        # the added space. The source must retain its old geometry and data.
        larger = tmp/'larger.raw'
        old = digest(disk)
        grow(disk, larger, 1025)
        assert digest(disk) == old
        with guest(tmp, kind, larger) as q:
            desktop(q)
            line(q, 'write grown passed')
            line(q, 'shutdown')
            q.keys('ret')
        validate(larger, wide=True)
        with larger.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
            off, size = latest(raw)[1]['grown']
            assert off >= disk.stat().st_size and raw[off:off+size] == b'passed'
        print('PASS FAT32 round trip, inbox and expanded NVMe copy', flush=True)


def run(tmp, kind):
    disk = tmp/'ssd.raw'
    extra = None
    with disk.open('xb') as f:
        f.truncate({'ahci': 512, 'virtio': 512, 'nvme': 769, 'reject': 129, 'cancel': 256}[kind]*MIB)
    if kind == 'reject':
        with disk.open('r+b') as f:
            f.seek(-1, 2)
            f.write(b'!')
    if kind in ('reject', 'cancel'):
        before = digest(disk)
    if kind == 'nvme':
        extra = tmp/'keep.raw'
        with extra.open('xb') as f:
            f.write(b'Keep this disk')
            f.truncate(160*MIB)
        before = digest(extra)
    install(tmp, kind, disk, extra)
    if kind in ('reject', 'cancel'):
        assert digest(disk) == before
    else:
        if extra:
            assert digest(extra) == before
        validate(disk, initial=True)
        exercise(tmp, kind, disk)
    print('PASS', kind, flush=True)


if __name__ == '__main__':
    targets = ('ahci', 'nvme', 'virtio', 'reject', 'cancel')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', choices=(*targets, 'all'), default='all', nargs='?')
    target = parser.parse_args().target
    for name in targets if target == 'all' else [target]:
        with tempfile.TemporaryDirectory() as directory:
            run(Path(directory), name)

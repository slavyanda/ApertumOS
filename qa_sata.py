"""Install ApertumOS through OVMF onto a new scratch q35 SATA0 image.

Run from the build directory after python3 build.py --setup. Dependencies match
qa_install.py plus a sparse-file-capable Linux filesystem. Defaults to 256 MiB.

  python3 -u qa_sata.py
  python3 -u qa_sata.py --gib 128 --profile101 --keep clean.raw --evidence qa-128

--keep is a new output file only. It never becomes a writable VM drive. The
saved image represents the verified installation BEFORE the first disk boot.
"""
import argparse
import contextlib
import errno
import hashlib
import os
from pathlib import Path
import re
import secrets
import shutil
import struct
import subprocess as sp
import tempfile
import time
from uuid import UUID
import zlib

from PIL import Image
from qa_desktop import Desktop
from qa_install import CODE, VARS, digest, read_file

ISO = 'ApertumOS-0.7.0.3-prev-Setup-x86_64.iso'
REFERENCE = Path('reference.raw')
BASE_SECTORS = 524288
AFS_FIRST, AFS_LAST = 12288, BASE_SECTORS - 34
ESP_FIRST, ESP_LAST = 2048, 10239
ESP_TYPE = UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le
AFS_TYPE = UUID('55a821db-006b-4e16-a4cc-140943e41234').bytes_le
MIB = 1 << 20


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def blocks(f, start, count=1):
    f.seek(512 * start)
    data = f.read(512 * count)
    require(len(data) == 512 * count, f'Short read at sector {start}')
    return data


def check_header(f, lba, sectors):
    hdr = bytearray(blocks(f, lba))
    (sig, rev, n, crc, reserved, current, other, first, last, guid, entries,
     count, width, array_crc) = struct.unpack_from('<8s4I4Q16sQ3I', hdr)
    require((sig, rev, n, reserved) == (b'EFI PART', 65536, 92, 0), 'GPT signature/header')
    struct.pack_into('<I', hdr, 16, 0)
    require(zlib.crc32(hdr[:n]) == crc, f'GPT header CRC at {lba}')
    require((current, other) == (lba, sectors - 1 if lba == 1 else 1), 'GPT reciprocal pointers')
    require((first, last) == (34, sectors - 34) and any(guid), 'GPT usable range or GUID')
    require((entries, count, width) == (2 if lba == 1 else sectors - 33, 128, 128),
            'GPT array location or entry size')
    table = blocks(f, entries, 32)
    require(zlib.crc32(table) == array_crc, f'GPT partition CRC at {entries}')
    return guid, table


def verify_layout(path, size, fresh):
    require(path.stat().st_size == size, 'Wrong disk length')
    sectors = size // 512
    with path.open('rb') as f, REFERENCE.open('rb') as ref:
        mbr = blocks(f, 0)
        require(mbr[510:] == b'\x55\xaa' and mbr[450] == 0xee and
                struct.unpack_from('<II', mbr, 454) == (1, sectors - 1), 'Invalid protective MBR')
        guid, table = check_header(f, 1, sectors)
        require((guid, table) == check_header(f, sectors - 1, sectors), 'GPT copies differ')
        ids = {guid}
        for slot, expected in enumerate(((ESP_TYPE, ESP_FIRST, ESP_LAST),
                                         (AFS_TYPE, AFS_FIRST, AFS_LAST))):
            kind, uid, lo, hi = struct.unpack_from('<16s16sQQ', table, 128 * slot)
            require((kind, lo, hi) == expected, f'Unexpected GPT partition {slot+1}: {lo}..{hi}')
            require(any(uid) and uid not in ids, 'Invalid partition GUID')
            ids.add(uid)
        require(not any(table[256:]), 'Unexpected extra partitions')
        esp = blocks(f, ESP_FIRST, ESP_LAST - ESP_FIRST + 1)
        require(esp == blocks(ref, ESP_FIRST, ESP_LAST - ESP_FIRST + 1),
                'Installed ESP differs from reference.raw')
        require(blocks(f, AFS_FIRST)[:16] == b'APERTUM-VOLUME43', 'Missing AFS marker')
        if fresh:
            require(blocks(f, AFS_FIRST + 4096, 1024) == bytes(512 * 1024),
                    'AFS3 index not empty before initial boot')
        if sectors > BASE_SECTORS:
            require(not any(blocks(f, BASE_SECTORS - 33, 33)), 'Stale 256 MiB backup GPT')
        print('PASS protective MBR, both GPT CRCs and arrays, partition bounds, AFS marker, '
              'exact ESP', hashlib.sha256(esp).hexdigest(), flush=True)
        return guid, table


def extents(path):
    """Yield allocated regions only, skipping sparse holes even on 128 GiB."""
    size = path.stat().st_size
    with path.open('rb', buffering=0) as f:
        pos = 0
        while pos < size:
            try:
                offset = os.lseek(f.fileno(), pos, os.SEEK_DATA)
            except OSError as exc:
                if exc.errno == errno.ENXIO:
                    break
                raise
            end = min(size, os.lseek(f.fileno(), offset, os.SEEK_HOLE))
            require(offset < end, 'Invalid sparse extent')
            f.seek(offset)
            while offset < end:
                buf = f.read(min(MIB, end - offset))
                require(buf, 'Short sparse read')
                yield offset, buf
                offset += len(buf)
            pos = end


def fingerprint(path, copy_to=None):
    """Hash non-zero pages with their offsets and virtual size. Not a raw SHA256."""
    h = hashlib.sha256(struct.pack('<Q', path.stat().st_size))
    for pos, buf in extents(path):
        require(pos % 4096 == 0 and len(buf) % 4096 == 0, 'Unaligned host extents')
        if copy_to is not None:
            copy_to.seek(pos)
            copy_to.write(buf)
        for i in range(0, len(buf), 4096):
            page = buf[i:i+4096]
            if page != bytes(4096):
                h.update(struct.pack('<Q', pos+i))
                h.update(page)
    return h.digest()


def keep_fresh(path, dest):
    # Stage on the destination filesystem. Hard-linking a finished regular
    # file creates an exclusive output name and cannot overwrite a symlink.
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp) / 'new.raw'
        with stage.open('xb') as f:
            f.truncate(path.stat().st_size)
            expected = fingerprint(path, f)
            f.flush()
            os.fsync(f.fileno())
        require(fingerprint(stage) == expected, 'Saved image verification failed')
        os.link(stage, dest)
    print('PASS new sparse copy, before first boot:', dest, flush=True)


class SataGuest(Desktop):
    def snapshot(self, tag):
        with Image.open(self.grab()) as im, (self.evidence / (tag+'.png')).open('xb') as f:
            im.save(f, format='PNG')

    def io(self):
        return next(d['stats'] for d in self.run('query-blockstats') if d['device']=='sataqa')

    def confirmation(self, timeout, size):
        start = time.monotonic()
        last_progress = -30
        previous = None
        text = ''
        while (elapsed := time.monotonic() - start) < timeout:
            frame = self.grab()
            sha = digest(frame)
            if sha != previous:
                previous = sha
                text = sp.check_output(['tesseract', str(frame), 'stdout', '-l', 'eng',
                                        '--psm', '6'], stderr=sp.DEVNULL, text=True,
                                       env=dict(os.environ, OMP_THREAD_LIMIT='1'))
                if re.search('in uppercase|other input cancels|type INSTALL', text, re.I):
                    self.snapshot('confirm')
                    stats = self.io()
                    require(stats['wr_bytes'] == 0, 'Write before confirmation')
                    require(stats['rd_bytes'] >= size,'Incomplete preflight read')
                    print(f'PASS confirmation after {elapsed:.1f}s, SATA0 read '
                          f'{stats["rd_bytes"]} B, no writes', flush=True)
                    return
                if elapsed>10 and re.search('Boot Manager',text,re.I) and not re.search('Checking every sector|Checked',text,re.I):
                    self.snapshot('unexpected-reset')
                    raise RuntimeError('Unexpected return to the boot menu during disk scan')
                if re.search('no eligible|not empty|blocked|read error|no writes|cancelled',
                             text, re.I):
                    self.snapshot('rejected')
                    raise RuntimeError('Installer declined scratch SATA disk: '+text)
            if elapsed - last_progress >= 30:
                last_progress = elapsed
                stats = self.io()
                print(f'Scan {elapsed:.0f}s, cumulative SATA0 reads '
                      f'{stats["rd_bytes"] / MIB:.1f} MiB, disk {size//MIB} MiB', flush=True)
            time.sleep(0.7 if elapsed < 12 else 2)
        self.snapshot('timeout')
        raise TimeoutError('No installer confirmation: '+text)

    def shutdown(self):
        self.key('f9')
        self.key('4')
        self.key('ret')
        require(self.p.wait(timeout=20) == 0, 'Guest shutdown failed')


@contextlib.contextmanager
def guest(disk, args, cd):
    # Fresh OVMF variables in every process. No boot entry or RAM is shared.
    with tempfile.TemporaryDirectory(dir=disk.parent) as td:
        root = Path(td)
        nvram = root / 'vars.fd'
        shutil.copyfile(VARS, nvram)
        cmd = ['qemu-system-x86_64', '-cpu', 'max', '-display', 'none', '-vga', 'std',
               '-nic', 'none', '-qmp', 'stdio', '-monitor', 'none', '-serial', 'none',
               '-drive', f'if=pflash,readonly=on,format=raw,file={CODE}',
               '-drive', f'if=pflash,format=raw,file={nvram}',
               '-drive', f'if=ide,index=0,id=sataqa,format=raw,file={disk}']
        if args.profile101:
            cmd += ['-machine', 'q35,accel=tcg,memory-backend=guest', '-object',
                    'memory-backend-file,id=guest,size=16448M,prealloc=off,share=on,'
                    f'mem-path={root}/ram', '-m', '16448', '-smp', '8,sockets=2,cores=4,threads=1']
        else:
            cmd += ['-machine', 'q35,accel=tcg', '-m', '2048', '-smp', '2']
        cmd += ['-boot', 'd', '-cdrom', str(args.iso)] if cd else ['-boot','c']
        with sp.Popen(cmd, stdin=sp.PIPE, stdout=sp.PIPE, text=True) as p:
            try:
                vm = SataGuest(p, root, args.evidence)
                devices = vm.run('query-pci')[0]['devices']
                require(any(d['id']['vendor'] == 0x8086 and d['id']['device'] == 0x2922 and
                            d['class_info']['class'] == 0x106 for d in devices),
                        'Expected ICH9 AHCI in q35')
                mounted = [d['device'] for d in vm.run('query-block') if d.get('inserted')
                           and d['device'] not in ('pflash0', 'pflash1')]
                if not cd:
                    require(mounted == ['sataqa'], f'Unexpected disk-only media {mounted}')
                print('PCI 8086:2922 AHCI, media', mounted, flush=True)
                yield vm
            finally:
                if p.poll() is None:
                    p.terminate()
                    try:
                        p.wait(timeout=10)
                    except sp.TimeoutExpired:
                        p.kill()
                        p.wait()


def test(root, args, size):
    disk = root / 'scratch.raw'
    with disk.open('xb') as f:
        f.truncate(size)
    require(not disk.stat().st_blocks and next(extents(disk), None) is None,
            'Requires sparse files and SEEK_DATA/SEEK_HOLE')
    print('ISO SHA256', digest(args.iso), flush=True)
    print('SATA0', size//MIB, 'MiB,', '8 vCPU 16448 MiB' if args.profile101 else '2 vCPU 2048 MiB',
          flush=True)
    with guest(disk, args, True) as vm:
        vm.prompt('Safe graphics|Boot diagnostics','boot',120)
        vm.key('i')
        vm.confirmation(args.timeout, size)
        vm.type_line('INSTALL')
        vm.prompt('Installation verified|Eject ISO and restart','verified',120)
        vm.key('ret')
        require(vm.p.wait(timeout=20) == 0, 'Installer shutdown failed')
    layout = verify_layout(disk, size, fresh=True)
    if size == BASE_SECTORS * 512:
        require(digest(disk) == digest(REFERENCE), '256 MiB disk does not match full reference')
        print('PASS entire 256 MiB RAW matches reference.raw', flush=True)
    if args.keep:
        keep_fresh(disk, args.keep)

    payload = 'sata' + secrets.token_hex(4)
    expected = (payload + '\n').encode()
    with guest(disk, args, False) as vm:
        vm.prompt('Safe graphics|Boot diagnostics', 'disk-boot', 120)
        vm.key('2')
        vm.key('ret')
        vm.desktop()
        frame = vm.shot()
        w, h = frame.size
        vm.x, vm.y = w * 5 // 6, h * 2 // 3
        vm.snapshot('disk-desktop')
        # Open the terminal solely by mouse, then verify its keyboard input.
        vm.click((w - 560)//2 + 90 + 48*3, h - 38)
        vm.type_line('mouse')
        vm.prompt('PS/2: wheel|4-byte packets|PS/2: standard|PS/2:.*packets',
                  'disk-mouse', 15)
        print('PASS PS/2 pointer, click, terminal input', flush=True)
        vm.key('f4')
        vm.type_line('volume')
        time.sleep(0.65)
        vm.snapshot('disk-volume')
        vm.type_line(f'echo {payload} > proof')
        first = vm.written(disk, 'proof', expected, 'disk-write')
        vm.shutdown()

    with guest(disk, args, False) as vm:
        vm.prompt('Safe graphics|Boot diagnostics', 'cold-boot', 120)
        vm.desktop()
        vm.key('f4')
        time.sleep(0.8)
        vm.type_line('cat proof')
        vm.type_line('cat proof | grep sata > checked')
        second = vm.written(disk, 'checked', expected, 'disk-read')
        require(second > first, 'AFS3 generation did not advance')
        vm.shutdown()
    require(read_file(disk, 'proof')[1] == read_file(disk, 'checked')[1] == expected,
            'AFS3 data changed at shutdown')
    require(verify_layout(disk, size, fresh=False) == layout, 'GPT changed after disk boots')
    if Path(__file__).with_name('check_disk.py').is_file():
        from check_disk import verify
        verify(disk, require_afs3=True)
    print('PASS two disk-only boots and persisted AFS3 file across cold boot', flush=True)

    prior = fingerprint(disk)
    with guest(disk, args, True) as vm:
        vm.prompt('Safe graphics|Boot diagnostics', 'reinstall', 120)
        vm.key('i')
        vm.prompt('is not empty|Installation blocked|non.empty disk', 'refused', 90)
        require(vm.io()['wr_bytes'] == 0, 'SATA writes during rejected reinstall')
    require(fingerprint(disk) == prior, 'Disk changed on rejected reinstall')
    print('PASS nonblank reinstall refused, zero SATA0 writes, sparse content unchanged', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--gib', type=int, help='Scratch capacity in GiB, default 256 MiB')
    parser.add_argument('--profile101', action='store_true', help='8 vCPU, 16448 MiB RAM')
    parser.add_argument('--keep', type=Path, help='New sparse file with the pristine installed disk')
    parser.add_argument('--iso', type=Path, default=Path(ISO))
    parser.add_argument('--timeout', type=int, default=3600, help='Blank scan timeout, seconds')
    parser.add_argument('--evidence', type=Path, default=Path('qa-sata'))
    args = parser.parse_args()
    if args.gib is not None and not 1 <= args.gib <= 128:
        parser.error('Use 1..128 GiB or omit --gib for 256 MiB')
    if args.keep and (os.path.lexists(args.keep) or not args.keep.parent.is_dir()):
        parser.error('--keep must name a NEW file in an existing directory')
    if not args.iso.is_file() or not REFERENCE.is_file():
        parser.error('Run python3 build.py --setup first')
    args.evidence.mkdir(exist_ok=True, parents=True)
    if any(args.evidence.glob('*.png')):
        parser.error('Use a new evidence directory, existing screenshots will not be overwritten')
    with tempfile.TemporaryDirectory() as td:
        test(Path(td), args, (args.gib << 30) if args.gib else 256 * MIB)


if __name__ == '__main__':
    main()

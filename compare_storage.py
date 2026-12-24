"""Measure identical 96 MiB writes and verified reads under QEMU TCG.

Provide an x86-64 Linux kernel with built-in NVMe, ext4, devtmpfs and serial
console support. No distribution or vendor kernel is bundled. The mini Linux
guest is only a comparison fixture. The test only attaches temporary files.
Apertum timings include screen polling, Linux timings include serial I/O.
Run these experiments without competing guests or compilations.
"""
import argparse
from hashlib import file_digest
import json
import mmap
import os
from pathlib import Path
import selectors
import stat
import statistics
import subprocess
import tempfile
import time
import zlib

from account_test import output
from export import latest
from ssd_test import desktop, guest, line, MIB
from workload_test import extract, run_command

SIZE = 96
BLOCK = b'z'*MIB
CRC = 0
for _ in range(SIZE):
    CRC = zlib.crc32(BLOCK, CRC)


def ramfs(directory):
    """Make a small newc initramfs with just the static verifier and a console."""
    init = directory/'bench-init'
    subprocess.run(['cc', '-std=c17', '-static', '-O2', '-Werror', '-Wall', '-Wextra',
                    '-Wno-unused-function', 'benchmarks/ext4_init.c', '-o', init], check=True)
    data = bytearray()
    for ino, (name, mode, content, dev) in enumerate((
            ('dev', stat.S_IFDIR|0o755, b'', 0),
            ('dev/console', stat.S_IFCHR|0o600, b'', 5),
            ('work', stat.S_IFDIR|0o755, b'', 0),
            ('apertum-comparison', stat.S_IFREG|0o400, b'1', 0),
            ('init', stat.S_IFREG|0o755, init.read_bytes(), 0),
            ('TRAILER!!!', 0, b'', 0)), 1):
        header = [ino, mode, 0, 0, 1, 0, len(content), 0, 0, dev, int(bool(dev)), len(name)+1, 0]
        data.extend(('070701'+''.join(f'{v:08x}' for v in header)+name+'\0').encode())
        data.extend(bytes(-len(data) % 4))
        data.extend(content)
        data.extend(bytes(-len(data) % 4))
    data.extend(bytes(-len(data) % 512))
    archive = directory/'bench.cpio'
    archive.write_bytes(data)
    return archive


def check_bytes(contents):
    assert len(contents) == MIB*SIZE
    for pos in range(0, MIB*SIZE, MIB):
        assert contents[pos:pos+MIB] == BLOCK


def native(folder, args):
    disk = folder/'afs4.raw'
    extract(args.image, disk)
    with guest(folder, 'nvme', disk, cores=args.cores) as q:
        desktop(q)
        q.key_delay = .2
        line(q, 'write started yes')
        output(q, 'OK')
        write, _ = run_command(q, f'mkfile first {SIZE} z')
        read, _ = run_command(q, 'verify first')
        q.request('quit')
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        _, files = latest(data)
        pos, n = files['first']
        check_bytes(data[pos:pos+n])
    return write, read


def linux_payload(proc, trace=False):
    pending = bytearray()
    with selectors.DefaultSelector() as selector:
        selector.register(proc.stdout, selectors.EVENT_READ)

        def expect(message):
            end = time.monotonic()+300
            while True:
                while b'\n' not in pending:
                    if not selector.select(max(0, end-time.monotonic())):
                        raise TimeoutError(message, bytes(pending[-500:]))
                    buf = os.read(proc.stdout.fileno(), 4096)
                    if not buf:
                        raise EOFError(message, bytes(pending[-500:]))
                    pending.extend(buf)
                row, _, rest = pending.partition(b'\n')
                pending[:] = rest
                if trace:
                    print(row.decode(errors='replace').rstrip(), flush=True)
                if b'APTEST ' in row:
                    actual = row.split(b'APTEST ', 1)[1].strip()
                    if actual != message.encode():
                        raise ValueError(message, actual)
                    return
                if b'Kernel panic' in row or time.monotonic() > end:
                    raise RuntimeError(row)

        def phase(first, last):
            expect(first)
            start = time.monotonic()
            proc.stdin.write(b'x\n')
            proc.stdin.flush()
            expect(last)
            return time.monotonic()-start

        write = phase('WRITE', 'WRITTEN')
        read = phase('READ', f'VERIFIED {CRC:08x}')
        expect('DONE')
    return write, read


def linux(folder, args, initrd):
    disk = folder/'ext4.raw'
    with disk.open('xb') as f:
        f.truncate(512*MIB)
    env = os.environ.copy()
    if args.e2root:
        prefix = args.e2root.resolve()
        env.update(PATH=str(prefix/'usr/sbin')+':'+env['PATH'],
                   LD_LIBRARY_PATH=str(prefix/'usr/lib/x86_64-linux-gnu'),
                   MKE2FS_CONFIG=str(prefix/'etc/mke2fs.conf'))
    subprocess.run(['mke2fs', '-q', '-t', 'ext4', '-b', '4096', '-E',
                    'lazy_itable_init=0,lazy_journal_init=0', disk], check=True, env=env)
    cmd = ['qemu-system-x86_64', '-machine', 'q35,i8042=off', '-cpu', 'max',
           '-smp', str(args.cores), '-m', '1536', '-vga', 'std', '-display', 'none',
           '-net', 'none', '-device', 'qemu-xhci,id=xhci',
           '-device', 'usb-kbd,bus=xhci.0', '-device', 'usb-mouse,bus=xhci.0',
           '-drive', f'file={disk},format=raw,if=none,id=disk', '-device',
           'nvme,drive=disk,serial=NVME04', '-kernel', args.kernel,
           '-initrd', initrd, '-append', 'console=ttyS0,115200 panic=1'+
           (' earlycon=uart,io,0x3f8,115200' if args.trace else ' quiet'),
           '-serial', 'stdio', '-monitor', 'none', '-no-reboot']
    for key in ('BIOS', 'QDIR'):
        if os.getenv(key):
            cmd.extend(['-L', os.environ[key]])
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            result = linux_payload(proc, args.trace)
            assert proc.wait(timeout=30) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
    with (folder/'first').open('xb') as extracted:
        subprocess.run(['debugfs', '-R', 'cat /first', disk], env=env, stdout=extracted, check=True)
    with (folder/'first').open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        check_bytes(data)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel', required=True, type=Path)
    parser.add_argument('--e2root', type=Path, help='optional extracted e2fsprogs tree')
    parser.add_argument('--image', type=Path, default=Path('dist/native-14/ApertumOS-Native14-Disk.zip'))
    parser.add_argument('--cores', type=int, choices=[1, 2, 4], default=4)
    parser.add_argument('--trials', type=int, choices=range(1, 11), default=3)
    parser.add_argument('--trace', action='store_true', help='show Linux boot and serial messages')
    parser.add_argument('--linux-only', action='store_true', help='check the reference guest only')
    args = parser.parse_args()
    if not __debug__ or os.environ.get('PYTHONOPTIMIZE'):
        parser.error('test assertions must be enabled')
    systems = ['Linux'] if args.linux_only else ['Apertum', 'Linux']
    results = {name: [] for name in systems}
    with args.kernel.open('rb') as f:
        digest = file_digest(f, 'sha256').hexdigest()
    print(json.dumps(dict(cores=args.cores, kernel=digest, MiB=SIZE, crc32=f'{CRC:08x}')), flush=True)
    with tempfile.TemporaryDirectory() as work:
        initrd = ramfs(Path(work))
        for trial in range(1, 1+args.trials):
            for system in systems[::1 if trial%2 else -1]:
                with tempfile.TemporaryDirectory() as tmp:
                    folder = Path(tmp)
                    if system == 'Linux':
                        write, read = linux(folder, args, initrd)
                    else:
                        write, read = native(folder, args)
                    row = dict(write_s=round(write, 3), verify_s=round(read, 3),
                               write_MiBs=round(SIZE/write, 2), verify_MiBs=round(SIZE/read, 2))
                    results[system].append(row)
                    print(json.dumps(dict(system=system, trial=trial, **row)), flush=True)
    for system, rows in results.items():
        median = {k: statistics.median(row[k] for row in rows) for k in rows[0]}
        print(json.dumps(dict(system=system, median=median)), flush=True)


if __name__ == '__main__':
    main()

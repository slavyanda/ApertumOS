"""Reinstall on temporary nonempty SATA and NVMe images and verify isolation."""
from pathlib import Path
import tempfile
import mmap

from disk import A4_BASE
from export import latest
from ssd_test import MIB, desktop, digest, guest, line, validate, verify_word, wait


def run(folder, kind):
    target = folder/'reinstall.raw'
    extra = folder/'keep.raw' if kind in ('nvme','usb-sata') else None
    if extra:
        with extra.open('xb') as f:
            f.write(b'KEEP THIS DISK')
            f.truncate(128*MIB)
        keep = digest(extra)
    with target.open('xb') as f:
        f.write(b'old partition table')
        f.truncate(163*MIB)
        for pos in (2048*512, (A4_BASE+2304)*512, (A4_BASE+5120)*512, 163*MIB-512):
            f.seek(pos)
            f.write(b'old data')
    before = digest(target)
    with guest(folder, kind, target, True, extra, tablet=True) as q:
        desktop(q)
        line(q,'install')
        wait(q,'list')
        if extra:
            q.keys('down')
            q.wait('second disk selected', lambda p: p((302,380)) == (18,101,197))
        q.keys('ret')
        wait(q,'busy')
        q.move(610,601,True)
        q.click()
        wait(q,'format')
        q.keys(*'format 9','ret')
        wait(q,'format')
        q.keys('esc')
        wait(q,'list')
        assert digest(target)==before
        if extra:
            q.keys('down')
            q.wait('second disk selected', lambda p: p((302,380)) == (18,101,197))
        q.keys('f')
        wait(q,'format')
        q.keys(*('format 2' if extra else 'format 1'), 'ret')
        wait(q,'done')
        q.keys('ret')
    if extra:
        assert digest(extra)==keep
    validate(target,initial=True)
    with target.open('rb') as f:
        for pos in (2304,5120):
            f.seek((A4_BASE+pos)*512)
            assert f.read(512)==bytes(512)
    with guest(folder, kind, target) as q:
        desktop(q)
        line(q,'write proof passed')
        before=q.resets
        line(q,'reboot')
        q.keys('ret')
        desktop(q,before)
        line(q,'cat proof')
        verify_word(q)
        line(q,'shutdown')
        q.keys('ret')
    with target.open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        off,size=latest(raw)[1]['proof']
        assert raw[off:off+size]==b'passed'
    print('PASS',kind,'format, cancel, identity, clean inbox, reboot and readback',flush=True)


if __name__ == '__main__':
    for device in ('usb-sata','ahci','nvme'):
        with tempfile.TemporaryDirectory() as work:
            run(Path(work),device)

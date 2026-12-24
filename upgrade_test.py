"""Cold-boot Native 13, install Native 14 from the FAT32 ZIP and migrate a private disk.

Run from the root of a built Native 14 tree. The signing key and disk are
temporary. No USB device or physical drive is opened.
"""
import argparse
from hashlib import file_digest, sha256
import mmap
from pathlib import Path
import shutil
import tempfile
import time
from zipfile import ZipFile

import aps
import apu
from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from apu_test import BANKS, ROOT, journal, status
from export import latest, snapshot
from pc.build.fat32 import make_image
from ssd_test import capture, desktop, guest, long_line
from switch_test import expect
from test_aps import ephemeral


def checksum(path):
    with path.open('rb') as f:
        return file_digest(f, 'sha256').hexdigest()


def manifest(folder):
    pairs = [row.split() for row in (folder/'SHA256SUMS').read_text().splitlines()]
    result = {name: digest for digest, name in pairs}
    assert len(result) == len(pairs)
    return result


def test(work, previous, current, kind):
    old = manifest(previous)
    new = manifest(current)
    base = previous/'ApertumOS-Native13-Disk.zip'
    disk = work/'migration.raw'
    assert checksum(base) == old[base.name]
    with ZipFile(base) as archive:
        image = 'ApertumOS-Native13-Disk.img'
        assert archive.getinfo(image).file_size == 512*1024*1024
        with archive.open(image) as src, disk.open('xb') as dest:
            shutil.copyfileobj(src, dest)
    assert checksum(disk) == old[image] and journal(disk) == (0, 0, 0, 0, 0)
    bundle = current/'ApertumOS-Native14-FAT32.zip'
    target = apu.archive_payload(bundle, new[bundle.name])
    assert target == Path('payload.bin').read_bytes()
    original = previous/'ApertumOS-Native13-FAT32.zip'
    factory = apu.archive_payload(original, old[original.name])
    assert target != factory
    key = work/'private.pem'
    ephemeral(key)
    pin = aps.fingerprint(aps.public_key(key))
    packet = apu.sign(target, key, 14)
    flash = work/'upgrade.raw'
    media = make_image({'APERTUM.UPD': packet})
    media[450] = 12
    flash.write_bytes(media)
    options = dict(cores=2, tablet=True)

    def signin(q):
        q.wait('cold boot requires login', prompt, 150)
        q.key_delay = .22
        login(q, ADMIN, 'alice')
        expect(q, 'cat keep', 'retained')

    with guest(work, kind, disk, flash=flash, **options) as q:
        desktop(q)
        q.key_delay = .22
        status(q, 0, 0, 0)
        enroll(q, 'users init alice', ADMIN, False)
        enroll(q, 'users add bob', USER, False)
        expect(q, 'write keep retained', 'OK')
        logout(q)
        q.keys('tab')
        login(q, USER, 'bob')
        expect(q, 'write keep secondary', 'OK')
        logout(q)
        login(q, ADMIN, 'alice')
        q.request('device_add', driver='usb-storage', bus='xhci.0', drive='flash', id='updates')
        time.sleep(1.0)
        long_line(q, 'update check')
        output(q, 'Valid signature / confirm key offline')
        output(q, 'USB revision    14', 1)
        capture(q, 'upgrade-from-13')
        long_line(q, 'update try '+pin)
        output(q, 'Restart to activate')
        q.request('quit')
    assert journal(disk) == (0, 0, 1, 1, 14)
    assert checksum(flash) == sha256(media).hexdigest()
    print('PASS Native 13 disk, real user files, Native 14 ZIP, signed update and USB readback')
    with guest(work, kind, disk, **options) as q:
        signin(q)
        status(q, 1, 14, 0, 'Trial / update confirm to keep')
        expect(q, 'heap', 'User pages         0')
        expect(q, 'users expand confirm', 'Confirm the trial and reboot before migration')
        capture(q, 'upgrade-trial')
        expect(q, 'update confirm', 'System update confirmed')
        expect(q, 'users expand confirm', 'Confirm the trial and reboot before migration')
        q.request('quit')
    assert journal(disk) == (1, 0, 0, 0, 14)
    print('PASS new kernel, old credentials, trial and pre-reboot AID2 guards')
    with guest(work, kind, disk, **options) as q:
        signin(q)
        status(q, 1, 14, 1)
        expect(q, 'users capacity', 'Four-user format')
        expect(q, 'users expand confirm', 'AID2 enabled')
        expect(q, 'update rollback', 'Cannot verify AID2 support for rollback')
        capture(q, 'upgrade-guard')
        q.request('quit')
    with guest(work, kind, disk, **options) as q:
        signin(q)
        status(q, 1, 14, 1)
        expect(q, 'users capacity', 'AID2 extended profiles')
        output(q, 'Profile capacity  32', 1)
        logout(q)
        q.keys('tab')
        login(q, USER, 'bob')
        expect(q, 'cat keep', 'secondary')
        capture(q, 'upgrade-bob')
        q.request('quit')
    assert journal(disk) == (1, 0, 0, 0, 14)
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        assert raw[ROOT+1536:ROOT+1536+len(factory)] == factory
        assert raw[BANKS[0]:BANKS[0]+len(packet)] == packet
        assert all(snapshot(raw, i, locations=True) for i in (0, 1))
        _, files = latest(raw)
        for owner, value in [('alice', b'retained'), ('bob', b'secondary')]:
            pos, size = files[owner+'/keep']
            assert raw[pos:pos+size] == value
    print('PASS confirmed AID2, incompatible rollback refused, both files and EFI images intact')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--previous', type=Path, default=Path('dist/native-13'))
    parser.add_argument('--current', type=Path, default=Path('dist/native-14'))
    parser.add_argument('--kind', choices=['ahci', 'nvme', 'virtio'], default='nvme')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        test(Path(work), args.previous, args.current, args.kind)

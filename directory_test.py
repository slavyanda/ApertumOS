"""AID2 account directory through the USB keyboard and tablet, including cold boot."""
import argparse
import hashlib
import mmap
from pathlib import Path
import shutil
import struct
import tempfile
from zipfile import ZipFile
import zlib

from account_test import ADMIN, BLUE, LIGHT, USER, enroll, login, logout, output, prompt, submit
from desktop_test import click
from disk import AFS3, A4_SIZE, a4_index
from export import DIRECTORY_BYTES, DIRECTORY_SECTOR, export_raw, latest, snapshot
from ssd_test import capture, desktop, guest, install, line, MIB
from switch_test import expect, resume

STAFF = [('alice', ADMIN), ('bob', USER), ('carol', 'stafftest3'),
         ('dave', 'stafftest4'), ('eve', 'stafftest5')]


def login_tablet(q, secret, name):
    q.keys(*secret)
    q.wait('masked input', lambda p: p((410+len(secret)*12, 389)) == BLUE)
    click(q, 808, 493)
    q.wait('signed in by click', lambda p: p((100, 744)) == LIGHT, 60)
    q.move(1132, 601, True)
    q.keys('f2', 'f4')
    line(q, 'whoami')
    output(q, name, 1)


def inspect(disk, native):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_COPY) as raw:
        for i in range(2):
            assert snapshot(raw, i, locations=True)
            index = a4_index(i) if native else AFS3.index_offset(i)
            start = index + DIRECTORY_SECTOR*512
            assert raw[index+36:index+40] == raw[start:start+4] == b'AID2'
            assert not any(raw[index+40:index+512])
            for uid, (user, secret) in enumerate(STAFF):
                pos = start+4+uid*64
                assert raw[pos:pos+16].rstrip(b'\0') == user.encode()
                salt = raw[pos+16:pos+32]
                digest = hashlib.pbkdf2_hmac('sha256', secret.encode(), salt, 100000)
                assert raw[pos+32:pos+64] == digest and raw.find(secret.encode()) < 0
            assert raw[start+3069] == 1 and struct.unpack_from('<I', raw, start+3116)[0] == 2
            # A syntactically valid CRC cannot make malformed owner tables valid.
            size = A4_SIZE if native else AFS3.index_size
            saved_crc = raw[index+28:index+32]
            for at, val in [(3068, 1), (3069, 2), (2052, 32), (3117, 3), (3228, 7)]:
                old = raw[start+at]
                raw[start+at] = val
                assert snapshot(raw, i, locations=True) is None
                raw[index+28:index+32] = bytes(4)
                mid = index+AFS3.index_size
                check = zlib.crc32(raw[start:start+DIRECTORY_BYTES], zlib.crc32(raw[index:mid]))
                struct.pack_into('<I', raw, index+28, zlib.crc32(raw[mid:index+size], check))
                assert snapshot(raw, i, locations=True) is None, (i, at)
                raw[start+at] = old
                raw[index+28:index+32] = saved_crc
            assert snapshot(raw, i, locations=True)
        generation, files = latest(raw)
        for name, value in [('alice/item', b'private'), ('eve/item', b'guest')]:
            offset, n = files[name]
            assert raw[offset:offset+n] == value
        slot = next(i for i in range(2) if snapshot(raw, i, locations=True)[0] == generation)
        base = a4_index(slot) if native else AFS3.index_offset(slot)
        raw[base+DIRECTORY_SECTOR*512+3070] ^= 1
        assert latest(raw)[0] == generation-1
    backup = disk.with_suffix('.zip')
    export_raw(disk, backup)
    with ZipFile(backup) as z:
        assert z.testzip() is None and z.read('eve/item') == b'guest'
        assert z.read('alice/item') == b'private'
        assert not any(name.endswith('excess') for name in z.namelist())
    print('PASS AID2 export, 10 corrupt directories, password verifiers, owner IDs and fallback')


def check(folder, source, native):
    disk = folder/'directory.raw'
    if native:
        with disk.open('xb') as f:
            f.truncate(160*MIB)
        install(folder, 'ahci', disk)
    else:
        shutil.copyfile(source, disk)
    with guest(folder, 'ahci', disk, tablet=True, cores=2) as q:
        desktop(q)
        q.key_delay = .2
        enroll(q, 'users init alice', ADMIN, False)
        expect(q, 'write item private', 'OK')
        for user, secret in STAFF[1:4]:
            enroll(q, 'users add '+user, secret, False)
        expect(q, 'users add eve', 'Account limit reached')
        expect(q, 'users expand', 'One-way migration')
        expect(q, 'users disable bob', 'AID2 required')
        expect(q, 'users expand confirm', 'AID2 enabled')
        expect(q, 'users capacity', 'AID2 extended profiles')
        output(q, 'Profile capacity  32', 1)
        enroll(q, 'users add eve', STAFF[4][1], False)
        expect(q, 'users disable alice', 'Specify an existing standard user')
        expect(q, 'users disable bob', 'Directory updated')
        expect(q, 'users quota eve 2', 'Directory updated')
        expect(q, 'users list', 'User   eve')
        output(q, 'User   bob  disabled', 3)
        capture(q, 'directory')
        print('PASS migration, five users, administrator protection and two-entry quota')
        q.keys('meta_l-l')
        q.wait('Win+L', lambda p: p((100, 744)) != LIGHT and p((480, 386)) == LIGHT)
        click(q, 480, 500)
        q.wait('lock-screen user switch', prompt, 60)
        click(q, 514, 645)
        submit(q, USER)
        q.wait('disabled profile rejected', prompt, 60)
        output(q, 'Учётная запись отключена', left=394, bottom=436, channel=2, threshold=140)
        capture(q, 'disabled')
        click(q, 1045, 644)
        q.wait('next profile page', lambda p: p((356, 678)) == BLUE)
        capture(q, 'fifth')
        login_tablet(q, STAFF[4][1], 'eve')
        expect(q, 'cat item', 'Not text')
        expect(q, 'users enable bob', 'Administrator required')
        expect(q, 'write item guest', 'OK')
        expect(q, 'write excess failed', 'Check path')
        expect(q, 'cat item', 'guest')
        logout(q)
        resume(q, ADMIN)
        expect(q, 'users quota eve 1', 'Limit must cover current usage')
        expect(q, 'users quota eve', 'Maximum entries 2')
        expect(q, 'cat item', 'private')
        logout(q)
        q.request('quit')
        print('PASS tablet login, paging, lock switch, private roots and quota enforcement')
    inspect(disk, native)
    with guest(folder, 'ahci', disk, tablet=True) as q:
        q.wait('cold boot requires login', prompt, 100)
        q.key_delay = .22
        q.keys('up')
        login(q, STAFF[4][1], 'eve')
        expect(q, 'cat item', 'guest')
        logout(q)
        login(q, ADMIN, 'alice')
        expect(q, 'users enable bob', 'Directory updated')
        logout(q)
        q.keys('tab')
        login(q, USER, 'bob')
        expect(q, 'cat item', 'Not text')
        q.request('quit')
    print('PASS cold boot, reverse navigation, re-enable and access as bob')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk', type=Path, default=Path('reference.raw'))
    parser.add_argument('mode', nargs='?', default='afs3', choices=['afs3', 'afs4'])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work), args.disk, args.mode == 'afs4')

"""Black-box login / authorization checks through the QEMU USB keyboard."""
import argparse
import hashlib
import mmap
from pathlib import Path
import shutil
import tempfile
import time
from zipfile import ZipFile

from disk import AFS3, a4_index
from export import export_raw, latest, snapshot
from ssd_test import capture, desktop, guest, install, line, MIB

# Test-only inputs. Only the private test copies ever receive credentials.
ADMIN, USER, NEW = 'locksmith1', 'guesttest2', 'newguest33'
BLUE = (18, 101, 197)
LIGHT = (228, 237, 247)
glyphs = []


def glyph(char):
    if char == 'Ё':
        return 320
    if 'А' <= char <= 'ё':
        return ord(char)-784
    return ord(char)


def output(q, expected, above=0, left=480, bottom=476, threshold=130, channel=0):
    # Compare interior glyph pixels of an actual terminal response with
    # the font used to compile this build. No debug channel from the guest.
    if not glyphs:
        with open('font.h') as src:
            next(src)
            for _ in range(322):
                glyphs.append(list(map(int, next(src).strip('{},\n').split(','))))
    points = [(9*i+j%10, j//10, value > 160)
              for i, char in enumerate(expected) for j, value in enumerate(glyphs[glyph(char)])
              if j%10 in range(1, 9) and (value > 160 or value == 0)]
    def match(p):
        return all((p((left+x, bottom+y-26*above))[channel] < threshold) == dark for x, y, dark in points)
    q.wait('read terminal output '+expected, match, 30)


def prompt(p):
    return p((410, 389)) == BLUE and p((856, 395)) == LIGHT


def submit(q, secret):
    q.keys(*secret)
    q.wait('masked input', lambda p: p((410+len(secret)*12, 389)) == BLUE)
    q.keys('ret')


def panel(q):
    q.keys('meta_l-r')
    line(q, 'users')
    q.wait('profile panel', lambda p: p((732, 460)) == BLUE and p((352, 462)) == BLUE)


def enroll(q, command, secret, graphical):
    if graphical:
        panel(q)
        line(q, command.split()[-1])
    else:
        line(q, command)
    q.wait('credential prompt', prompt)
    submit(q, secret)
    q.wait('confirmation', prompt, 60)
    submit(q, secret)
    q.wait('return from enrollment', lambda p: p((100, 744)) == LIGHT, 60)
    output(q, 'Account saved')


def login(q, secret, name):
    submit(q, secret)
    q.wait('signed in', lambda p: p((100, 744)) == LIGHT, 60)
    q.keys('f2', 'f4')
    line(q, 'whoami')
    output(q, name, 1)


def logout(q):
    line(q, 'logout')
    q.keys('ret')
    q.wait('login after logout', prompt, 30)


def test(q, graphical):
    desktop(q)
    q.key_delay = .24
    line(q, 'isolation')
    output(q, 'A1 ring 3', 4)
    output(q, 'Self-test error  0', 3)
    capture(q, 'isolation')
    line(q, 'write private ownerdata')
    line(q, 'write welcome.txt ownernote')
    enroll(q, 'users init alice', ADMIN, graphical)
    print('PASS isolation self-test and admin enrollment', flush=True)
    enroll(q, 'users add bob', USER, graphical)
    if graphical:
        panel(q)
        capture(q, 'users')
        q.keys('esc')
    logout(q)
    capture(q, 'login')
    q.keys('esc', 'f4', 'meta_l-e', 'backspace')
    q.wait('shortcuts must stay locked', prompt)
    submit(q, USER)
    q.wait('wrong password rejected', prompt, 60)
    q.keys('tab')
    login(q, USER, 'bob')
    line(q, 'cat private')
    output(q, 'Not text')
    line(q, 'users add chris')
    output(q, 'Administrator required')
    line(q, 'usb ls')
    output(q, 'Administrator required')
    line(q, 'svc stop apps')
    output(q, 'Service control requires administrator rights')
    capture(q, 'permissions')
    line(q, 'write private userdata')
    output(q, 'OK')
    line(q, 'write welcome.txt usernote')
    output(q, 'OK')
    print('PASS login, denial across accounts, USB and service privileges', flush=True)
    if graphical:
        q.keys('meta_l-l')
        q.wait('Win+L', lambda p: p((100, 744)) != LIGHT and p((480, 386)) == LIGHT)
        q.keys('tab', 'esc', *USER, 'ret')
        q.wait('unlock same user', lambda p: p((100, 744)) == LIGHT, 60)
        line(q, 'whoami')
        output(q, 'bob', 1)
    line(q, 'passwd')
    q.wait('verify old password', prompt)
    submit(q, USER)
    q.wait('new password', prompt, 60)
    submit(q, NEW)
    q.wait('confirm password', prompt, 60)
    submit(q, NEW)
    q.wait('changed password', lambda p: p((100, 744)) == LIGHT, 60)
    output(q, 'Account saved')
    logout(q)
    login(q, ADMIN, 'alice')
    line(q, 'cat private')
    output(q, 'ownerdata')
    line(q, 'cat welcome.txt')
    output(q, 'ownernote')
    q.request('quit')


def verify(disk, native):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        for i in range(2):
            assert snapshot(raw, i, locations=True)
            index = a4_index(i) if native else AFS3.index_offset(i)
            for uid, secret in enumerate([ADMIN, NEW]):
                pos = index + 40 + uid*64
                salt = raw[pos+16:pos+32]
                assert raw[pos+32:pos+64] == hashlib.pbkdf2_hmac('sha256', secret.encode(), salt, 100000)
        for secret in ADMIN, USER, NEW:
            assert raw.find(secret.encode()) < 0
        _, data = latest(raw)
        for key, value in [('alice/private', b'ownerdata'), ('bob/private', b'userdata'),
                           ('alice/welcome.txt', b'ownernote'), ('bob/welcome.txt', b'usernote')]:
            offset, n = data[key]
            assert raw[offset:offset+n] == value
    backup = disk.with_suffix('.zip')
    export_raw(disk, backup)
    with ZipFile(backup) as z:
        assert z.testzip() is None
        assert z.read('alice/private') == b'ownerdata' and z.read('bob/private') == b'userdata'
        assert z.read('alice/welcome.txt') == b'ownernote' and z.read('bob/welcome.txt') == b'usernote'
        assert all(path.split('/')[0] in ('alice', 'bob') for path in z.namelist())
    print('PASS both generations, independent verifiers, export and four private files', flush=True)


def run(mode):
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        disk = folder/'profiles.raw'
        if mode == 'afs4':
            with disk.open('xb') as f:
                f.truncate(160*MIB)
            install(folder, 'ahci', disk)
        else:
            shutil.copyfile('reference.raw', disk)
        with guest(folder, 'ahci', disk, live=mode=='live') as q:
            test(q, mode != 'afs3')
        if mode == 'live':
            print('PASS temporary Live profiles', flush=True)
            return
        verify(disk, mode=='afs4')
        with guest(folder, 'ahci', disk) as q:
            q.wait('cold boot requires login', prompt, 100)
            q.key_delay = .24
            q.keys('tab')
            submit(q, USER)
            q.wait('old password rejected', prompt, 60)
            time.sleep(2)
            login(q, NEW, 'bob')
            line(q, 'cat private')
            output(q, 'userdata')
            line(q, 'cat welcome.txt')
            output(q, 'usernote')
            q.request('quit')
        print('PASS cold boot, old password rejected and private profile restored', mode)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['afs3', 'afs4', 'live'], nargs='?', default='afs3')
    run(parser.parse_args().mode)

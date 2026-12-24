"""Mix sessions, AFS4 streams, service restarts and private HTTP in one long boot.

Only a temporary copy of a clean Native 14 Disk image is attached. All
network traffic passes through the local allowlist in svc_net_test.py.
"""
from argparse import ArgumentParser
import mmap
from pathlib import Path
import tempfile
import time

from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from export import latest, snapshot
from ssd_test import capture, desktop, digest, guest, line, long_line, MIB, validate
from svc_net_test import MODELS, check_lease, get, run
from switch_test import expect, resume, suspend

PROFILES = [('alice', ADMIN, 'a'), ('bob', USER, 'b')]
FILE_MIB = 4


def verify_disk(disk, rounds):
    with disk.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        assert all(snapshot(data, i, locations=True) for i in (0, 1))
        generation, files = latest(data)
        extents = []
        for name, _, char in PROFILES:
            for n in range(rounds):
                pos, size = files[f'{name}/data{n}']
                assert size == FILE_MIB*MIB
                for off in range(pos, pos+size, MIB):
                    assert data[off:off+MIB] == char.encode()*MIB
                extents.append((pos, pos+size))
        extents.sort()
        assert all(b <= c for (_, b), (c, _) in zip(extents, extents[1:]))
        return generation


def exercise(q, events, adapter, rounds):
    desktop(q)
    q.key_delay = .22
    check_lease(q, events, 0, adapter)
    enroll(q, 'users init alice', ADMIN, False)
    enroll(q, 'users add bob', USER, False)
    expect(q, 'users expand confirm', 'AID2 enabled')
    expect(q, f'users storage bob {rounds*FILE_MIB}', 'Directory updated')
    for n in range(rounds):
        for uid, (user, secret, char) in enumerate(PROFILES):
            if uid or n:
                suspend(q, 'terminal')
                q.keys('tab')
                if uid and n == 0:
                    login(q, secret, user)
                else:
                    resume(q, secret)
            line(q, 'whoami')
            output(q, user, 1)
            if uid:
                expect(q, 'svc stop net', 'Service control requires administrator rights')
            elif n % 3 == 0:
                line(q, 'svc stop net')
                get(q)
                output(q, 'HTTP disabled')
                start = len(events)
                line(q, 'svc start net')
                check_lease(q, events, start, adapter)
            # Same names, different private file content on both sides.
            expect(q, f'stat data{n}', 'Check path')
            long_line(q, f'mkfile data{n} {FILE_MIB} {char}')
            output(q, 'OK')
            start = len(events)
            get(q)
            output(q, 'GET complete')
            output(q, 'local-ok', 1)
            assert 'dns' in events[start:] and 'get' in events[start:]
            long_line(q, f'verify data{n}')
            output(q, 'CRC OK')
            if n:
                long_line(q, f'verify data{n//2}')
                output(q, 'CRC OK')
        print('PASS round', n+1, 'of', rounds, 'GETs', events.count('get'),
              'DHCP replies', events.count('dhcp-rx'), flush=True)
    expect(q, 'mem', 'Memory check passed')
    capture(q, 'soak-bob')
    logout(q)
    resume(q, ADMIN)
    expect(q, 'mem', 'Memory check passed')
    capture(q, 'soak-alice')
    logout(q)
    q.request('quit')


def test(work, args):
    if not args.disk.is_file() or args.disk.is_symlink():
        raise ValueError('Use a regular file, never a device')
    initial = digest(args.disk)
    validate(args.disk, initial=True)
    start = time.monotonic()
    run(work, args.adapter, source=args.disk, cores=4,
        scenario=lambda q, e, a: exercise(q, e, a, args.rounds))
    disk = work/'network.raw'
    generation = verify_disk(disk, args.rounds)
    with guest(work, 'ahci', disk, cores=2) as q:
        q.wait('login after cold boot', prompt, 150)
        q.key_delay = .22
        for uid, (name, secret, _) in enumerate(PROFILES):
            if uid:
                q.keys('tab')
            login(q, secret, name)
            long_line(q, 'verify data0')
            output(q, 'CRC OK')
            long_line(q, f'verify data{args.rounds-1}')
            output(q, 'CRC OK')
            logout(q)
        q.request('quit')
    assert verify_disk(disk, args.rounds) >= generation
    assert digest(args.disk) == initial
    print('PASS cold boot, both indexes, per-owner CRC and data, source unchanged,',
          round(time.monotonic()-start, 1), 'seconds')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--disk', required=True, type=Path)
    parser.add_argument('--adapter', choices=MODELS, default='virtio')
    parser.add_argument('--rounds', type=int, choices=range(2, 33), default=12)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        test(Path(work), args)

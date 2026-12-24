"""Install four A1 packages, exercise IPC and observe an isolated fault on AFS3."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output
from inbox import stage
from sdk import pack
from ssd_test import capture, desktop, guest, line


def setup(folder):
    disk = folder/'ipc.raw'
    shutil.copyfile('reference.raw', disk)
    packages = []
    for name in ['ipc', 'fault', 'receiver', 'sender']:
        if name in ('ipc', 'fault'):
            data = json.loads(Path(name+'.json').read_text(encoding='utf-8-sig'))
        else:
            # The first two test processes use PIDs 100 and 101.
            code = (['wait', ['recv', 0, 1], ['jz', 0, 0, 0, 'wait'],
                     ['number', 0, 0], ['number', 1, 1]] if name == 'receiver' else
                    [['set', 0, 0, 0, 102], ['set', 1, 0, 0, 763], ['send', 2, 0, 1],
                     ['number', 0, 2]])
            data = dict(id=name, name=name, author='Apertum', version='1',
                        description='IPC test',
                        code=code+['idle', ['sleep', 0, 0, 0, 100], ['jump', 0, 0, 0, 'idle']])
        package = folder/(name+'.ospkg')
        package.write_bytes(pack(data))
        packages.append(package)
    with disk.open('r+b') as f, mmap.mmap(f.fileno(), 0) as raw:
        stage(raw, packages)
    return disk


def check(q):
    desktop(q)
    q.key_delay = .24
    for name in ['ipc', 'fault', 'receiver', 'sender']:
        line(q, 'pkg install '+name)
        output(q, 'Installed')
    line(q, 'run ipc')
    output(q, 'PASS', left=266, bottom=214)
    output(q, '100', left=266, bottom=257)
    output(q, '42', left=266, bottom=300)
    capture(q, 'ipc')
    for name in ('fault', 'receiver', 'sender'):
        q.keys('f4')
        line(q, 'run '+name)
    # First 58 pixels of each overlapped window remain visible.
    output(q, '1', left=440, bottom=370)
    output(q, '103', left=382, bottom=318)
    output(q, '763', left=382, bottom=361)
    capture(q, 'mailboxes')
    q.keys('f4')
    line(q, 'ps')
    output(q, '101 FAULT', 2)
    line(q, 'isolation')
    output(q, 'A1 faults  1')
    capture(q, 'fault')
    print('PASS 4 A1 processes, self, send, recv, kernel-assigned PID, payload and local fault')

    # End a session with all four slots occupied. Check both the process
    # table and the package resolver after signing in as someone else.
    enroll(q, 'users init alice', ADMIN, False)
    enroll(q, 'users add bob', USER, False)
    logout(q)
    q.keys('tab')
    login(q, USER, 'bob')
    line(q, 'ps')
    output(q, 'PID STATE NAME')
    line(q, 'kill 100')
    output(q, 'No such PID')
    line(q, 'pkg verify ipc')
    output(q, 'Invalid package')
    line(q, 'run ipc')
    output(q, 'Not installed or no process slot')
    capture(q, 'private-apps')
    logout(q)
    login(q, ADMIN, 'alice')
    line(q, 'ps')
    output(q, 'PID STATE NAME')
    line(q, 'run ipc')
    output(q, 'PASS', left=266, bottom=214)
    output(q, '104', left=266, bottom=257)
    output(q, '42', left=266, bottom=300)
    print('PASS logout cleared slots, private apps stayed private and relaunch got a fresh PID')
    q.request('quit')


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cores',type=int,choices=[1,2,4,8],default=1)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        with guest(folder, 'ahci', setup(folder), cores=args.cores) as q:
            check(q)

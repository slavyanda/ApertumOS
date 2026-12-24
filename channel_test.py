"""Process-pair isolation and binary-channel exercise from the shipping desktop."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import tempfile

import aps
import apx
from account_test import ADMIN, USER, enroll, login, logout, output
from desktop_test import click
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from switch_test import expect, suspend, resume
from test_aps import ephemeral


def check(folder,source):
    key=folder/'session.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    upper=folder/'upper.apx'
    data=apx.build(Path('examples/upper.c'),json.loads(Path('examples/upper.json').read_text()),key,1)
    assert apx.verify(data,pin)==('upper',1)
    upper.write_bytes(data)
    disk=folder/'channel.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[upper])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'pkg trustx upper.apx '+pin,'Publisher pinned')
        expect(q,'pkg install upper.apx','Installed')
        line(q,'talk')
        row(q,'APM1    Ожидание соединения',0,0)
        q.keys('f4')
        line(q,'run upper')
        row(q,'Waiting for link',1,2)
        q.keys('f4')
        expect(q,'link 100 100','Need free channel')
        expect(q,'link 100 101','Channel connected')
        expect(q,'link 101 100','Need free channel')
        expect(q,'links','Channels  1')
        output(q,'100 <-> 101',1)
        click(q,273,263)
        q.move(1153,618,True)
        row(q,'APM1    Собеседник PID 101',0,0)
        line(q,'hello')
        row(q,'Я    hello',0,1)
        row(q,'Вход HELLO',0,2)
        q.keys('alt-shift',*'ghbdtn','alt-shift','ret')
        row(q,'Вход ПРИВЕТ',0,4)
        capture(q,'talk')
        print('PASS signed Upper, explicit pairing, duplicate and self-rejection, English and Cyrillic')
        suspend(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'links','Channels  0')
        expect(q,'unlink 100','Need free channel')
        expect(q,'link 100 101','Need free channel')
        expect(q,'kill 100','No such PID')
        line(q,'talk')
        row(q,'APM1    Ожидание соединения',0,0)
        q.keys('f4')
        line(q,'talk')
        row(q,'APM1    Ожидание соединения',1,0)
        q.keys('f4')
        expect(q,'link 102 103','Channel connected')
        expect(q,'links','Channels  1')
        output(q,'102 <-> 103',1)
        logout(q)
        resume(q,ADMIN)
        row(q,'Вход ПРИВЕТ',0,4)
        line(q,'resumed')
        row(q,'Вход RESUMED',0,6)
        q.keys('f4')
        expect(q,'links','Channels  1')
        expect(q,'unlink 101','Channel closed')
        expect(q,'link 101 100','Channel connected')
        expect(q,'kill 101','OK')
        expect(q,'links','Channels  0')
        line(q,'journal')
        row(q,'> ',1,9)
        q.keys('f4')
        expect(q,'link 100 104','Need free channel')
        expect(q,'kill 104','OK')
        expect(q,'kill 100','OK')
        expect(q,'runtime','Faults      0')
        q.request('quit')
        print('PASS session switch, preserved channel, restricted endpoint, revocation and slot reuse')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

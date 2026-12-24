"""Verify the document service through the desktop, then inspect the disk offline."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output
from export import latest
from inbox import stage
from ssd_test import capture, desktop, guest, line


def row(q,text,slot,number):
    output(q,text,left=266+64*slot,bottom=196+48*slot+24*number,threshold=155)


def check(folder,source):
    disk=folder/'search.raw'
    shutil.copyfile(source,disk)
    paths=[]
    before=b'a'*32765
    for i in range(12):
        path=folder/('row%02d.txt'%i)
        path.write_bytes((before if not i else b'')+b'NeeDLe\n')
        paths.append(path)
    path=folder/'russian.txt'
    path.write_bytes(before+'ПрИвЕт'.encode())
    paths.append(path)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,paths)
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.23
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        q.keys('meta_l-f')
        row(q,'> _',0,0)
        line(q,'needle')
        row(q,'Найдено    12',0,1)
        row(q,'> Текст    row00.txt',0,2)
        capture(q,'matches')
        q.keys('end')
        row(q,'> Текст    row11.txt',0,9)
        q.move(610,290,True)
        q.click('wheel-up')
        q.move(1150,660,True)
        row(q,'> Текст    row03.txt',0,2)
        q.keys('home')
        row(q,'> Текст    row00.txt',0,2)
        q.keys('ret','x','ctrl-w')
        row(q,'> needle',0,0)
        q.keys('alt-shift',*'ghbdtn','alt-shift','ret')
        row(q,'> привет',0,0)
        row(q,'Найдено    1 ',0,1)
        row(q,'> Текст    russian.txt',0,2)
        capture(q,'unicode')
        q.keys('ret','z','ctrl-w')
        row(q,'> привет',0,0)
        q.keys('ctrl-w','f4')
        print('PASS 12 hits, scrolling, mixed case ASCII and Cyrillic across 32 KiB windows')
        line(q,'find row11')
        row(q,'> Имя      row11.txt',0,2)
        q.keys('ctrl-w','f4')
        line(q,'svc status search')
        output(q,'search  running',7)
        output(q,'Worker faults   0')
        line(q,'svc stop search')
        output(q,'search  stopped',7)
        line(q,'find needle')
        output(q,'Служба поиска недоступна.',left=266,bottom=220,channel=1,threshold=160)
        q.keys('ctrl-w','f4')
        line(q,'svc restart search')
        output(q,'search  running',7)
        output(q,'Worker faults   0')
        capture(q,'restarted')
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        line(q,'find needle')
        row(q,'Найдено    0 ',0,1)
        capture(q,'no-cross-user-results')
        q.keys('ctrl-w','f4')
        line(q,'svc stop search')
        output(q,'Service control requires administrator rights')
        logout(q)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for path in paths:
            name=next(k for k in files if k.startswith('alice/') and k.endswith('/'+path.name))
            start,n=files[name]
            expected=path.read_bytes()
            if path.name in ('row00.txt','russian.txt'):
                expected=before+(b'x' if path.name=='row00.txt' else b'z')+expected[len(before):]
            assert raw[start:start+n]==expected, name
    print('PASS service stop/restart, private profiles, caret placement and exact disk contents')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

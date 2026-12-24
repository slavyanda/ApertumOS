"""Install a private-storage APX1 app and verify CAS, drafts and cold-boot data."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import struct
import tempfile

import aps
import apx
from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from desktop_test import click
from export import AKV_HEADER, latest, state_record
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from test_aps import ephemeral


def fixture(folder):
    key=folder/'first.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    source=Path('examples/tasks.c')
    spec=json.loads(Path('examples/tasks.json').read_text())
    for name in ['tasks','second']:
        data=apx.build(source,dict(spec,id=name),key,1)
        assert apx.verify(data,pin)==(name,1)
        (folder/(name+'.apx')).write_bytes(data)
    return pin


def inspect(disk,pin,items,revision):
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        name='alice/apps/@state-'+pin+'-tasks'
        matches=[n for n in files if '/@state-' in n]
        assert matches==[name+'.akv'],matches
        pos,n=files[matches[0]]
        data=raw[pos:pos+n]
    assert state_record(data,name,0)
    assert not state_record(data,name,1) and not state_record(data,name+'2',0)
    assert not state_record(data[:-1],name,0)
    assert not state_record(data[:-1]+bytes([data[-1]^1]),name,0)
    assert AKV_HEADER.unpack_from(data)[2]==revision
    body=data[AKV_HEADER.size:]
    assert struct.unpack_from('<4sI',body)==(b'TSK1',len(items))
    assert body[8:]==b''.join(struct.pack('<I92s',done,text.encode()) for done,text in items)


def check(folder,source):
    pin=fixture(folder)
    disk=folder/'tasks.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[folder/'tasks.apx',folder/'second.apx'])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.20
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        line(q,'pkg trustx tasks.apx '+pin)
        output(q,'Publisher pinned')
        for app in ('tasks','second'):
            line(q,'pkg install '+app+'.apx')
            output(q,'Installed')
        line(q,'run tasks')
        row(q,'Выполнено    0 из 0',0,1)
        line(q,'first')
        row(q,'> [ ]  first',0,2)
        q.keys('f4')
        line(q,'run tasks')
        row(q,'> [ ]  first',1,2)
        line(q,'second')
        row(q,'> [ ]  second',1,3)
        click(q,370,116)
        q.move(1150,660,True)
        line(q,'third')
        row(q,'> third_',0,0)
        output(q,'Список обновлён',left=266,bottom=220,channel=1,threshold=160)
        capture(q,'write-conflict')
        q.keys('ret')
        row(q,'> [ ]  third',0,4)
        q.keys('alt-shift',*'ghbdtn','alt-shift','ret')
        row(q,'> [ ]  привет',0,5)
        click(q,605,259)
        q.move(1150,660,True)
        row(q,'> [ ]  first',0,2)
        q.keys('ret')
        row(q,'> [x]  first',0,2)
        q.keys('down','delete')
        output(q,'Нажмите Delete',left=266,bottom=220,channel=1,threshold=160)
        q.keys('delete')
        row(q,'> [ ]  third',0,3)
        print('PASS two independent processes, optimistic conflict, draft, UTF-8, mouse and delete')
        for i in range(7):
            line(q,'n'+str(i))
        row(q,'> [ ]  n6',0,9)
        q.keys('home')
        row(q,'> [x]  first',0,2)
        capture(q,'checklist')
        q.keys('f4')
        line(q,'run second')
        row(q,'Выполнено    0 из 0',2,1)
        q.keys('f4')
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        line(q,'run tasks')
        output(q,'Not installed or no process slot')
        q.request('quit')
    files=[(1,'first'),(0,'third'),(0,'привет')]+[(0,'n'+str(i)) for i in range(7)]
    inspect(disk,pin,files,13)
    with guest(folder,'ahci',disk,cores=1) as q:
        q.wait('cold boot requires login',prompt,100)
        q.key_delay=.23
        login(q,ADMIN,'alice')
        line(q,'run tasks')
        row(q,'Выполнено    1 из 10',0,1)
        row(q,'> [x]  first',0,2)
        q.keys('end')
        row(q,'> [ ]  n6',0,9)
        capture(q,'reloaded')
        q.request('quit')
    inspect(disk,pin,files,13)
    print('PASS separate app and user, 13 commits, cold boot, exact independent AKV1 export')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

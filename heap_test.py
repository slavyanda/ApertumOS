"""AHM1 end-to-end allocator and cross-session resource tests."""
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
from switch_test import expect, resume, suspend
from test_aps import ephemeral


def check(folder,source):
    key=folder/'first.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    spec=json.loads(Path('examples/memcheck.json').read_text())
    program=folder/'memcheck.apx'
    data=apx.build(Path('examples/memcheck.c'),spec,key,1)
    assert apx.verify(data,pin)==('memcheck',1)
    program.write_bytes(data)
    disk=folder/'heap.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[program])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'pkg trustx memcheck.apx '+pin,'Publisher pinned')
        expect(q,'pkg install memcheck.apx','Installed')
        expect(q,'heap','User pages         0')
        line(q,'run memcheck')
        row(q,'Выберите объём памяти',0,8)
        q.keys('1')
        row(q,'Область выделена',0,8)
        row(q,'В памяти            0 КиБ',0,3)
        q.keys('v')
        row(q,'Страницы обнулены',0,8)
        q.keys('t')
        row(q,'Шаблон записан',0,8)
        q.keys('v')
        row(q,'Данные совпадают',0,8)
        q.keys('z')
        row(q,'Данные сброшены',0,8)
        row(q,'В памяти            0 КиБ',0,3)
        q.keys('v')
        row(q,'Страницы обнулены',0,8)
        q.keys('s')
        row(q,'Защита от записи включена',0,8)
        q.keys('z')
        row(q,'Сброс запрещён',0,8)
        q.keys('f')
        row(q,'Память освобождена',0,8)
        print('PASS signed application reserve, zero-fill, data, reset, seal and release')
        q.keys('3')
        row(q,'Область выделена',0,8)
        q.keys('t')
        row(q,'Шаблон записан',0,8)
        row(q,'В памяти            131072 КиБ',0,3)
        q.keys('v')
        row(q,'Данные совпадают',0,8)
        capture(q,'memory')
        q.keys('f4')
        line(q,'run memcheck')
        row(q,'Выберите объём памяти',1,8)
        q.keys('3')
        row(q,'Область выделена',1,8)
        q.keys('f4')
        expect(q,'heap','User pages         65536')
        output(q,'Resident pages     32768',6)
        output(q,'Promised pages     32768',5)
        line(q,'run memcheck')
        row(q,'Выберите объём памяти',2,8)
        q.keys('1')
        row(q,'Недостаточно памяти',2,8)
        capture(q,'quota')
        q.keys('f4')
        suspend(q,'terminal')
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'heap','User pages         0')
        logout(q)
        resume(q,ADMIN)
        expect(q,'heap','User pages         65536')
        click(q,336,112)
        q.move(1153,615,True)
        q.keys('v')
        row(q,'Данные совпадают',0,8)
        q.keys('ctrl-w','f4')
        expect(q,'heap','User pages         32768')
        output(q,'Resident pages     0',6)
        expect(q,'kill 101','OK')
        expect(q,'heap','User pages         0')
        output(q,'Promised pages     0',5)
        expect(q,'runtime','Faults      0')
        logout(q)
        q.request('quit')
    print('PASS 128 MiB touched, second reservation, 256 MiB quota, switch, close and forced cleanup')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

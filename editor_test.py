"""One-file APT1 grants, text editing, concurrent saves and a signed editor."""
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
from export import latest
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from switch_test import expect, resume, suspend
from test_aps import ephemeral


def fixture(folder):
    key=folder/'first.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    spec=json.loads(Path('examples/editor.json').read_text())
    data=apx.build(Path('native/editor.c'),spec,key,1)
    assert apx.verify(data,pin)==('editor',1)
    path=folder/'editor.apx'
    path.write_bytes(data)
    return pin,path


def check(folder,source):
    pin,app=fixture(folder)
    disk=folder/'editors.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[app])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'write draft first','OK')
        line(q,'edit draft')
        row(q,'first',0,1)
        q.keys('ctrl-a','ctrl-c','end','spc','ctrl-v')
        row(q,'first first',0,1)
        q.keys('ctrl-z')
        row(q,'first ',0,1)
        q.keys('ctrl-y')
        row(q,'first first',0,1)
        q.keys('ret','alt-shift',*'ghbdtn','alt-shift','ctrl-s')
        row(q,'Сохранено',0,10)
        row(q,'привет',0,2)
        q.move(267,224,True)
        q.button('left', True)
        q.move(311,224,True)
        q.button('left', False)
        q.move(1153,615,True)
        q.keys('ctrl-c')
        row(q,'Скопировано',0,10)
        q.keys('ctrl-end','ret','ctrl-v','ctrl-s')
        row(q,'first',0,3)
        q.keys('ctrl-f','alt-shift',*'ghbdtn','alt-shift','ret')
        row(q,'Найдено',0,10)
        capture(q,'editor')
        print('PASS mouse positioning, private clipboard, undo, redo, Russian, selection and find')
        q.keys('f4')
        line(q,'edit draft')
        row(q,'first first',1,1)
        q.keys('ctrl-a',*'conflict')
        row(q,'conflict',1,1)
        q.keys('f4')
        expect(q,'write draft newer','OK')
        click(q,391,273)
        q.move(1148,631,True)
        q.keys('ctrl-s')
        row(q,'Конфликт версий',1,10)
        capture(q,'conflict')
        q.keys('ctrl-w','esc')
        row(q,'conflict',1,1)
        q.keys('f4')
        expect(q,'saveas 101 draft','Use saveas PID NEWFILE')
        expect(q,'saveas 101 recovered','Draft copied')
        expect(q,'cat recovered','conflict')
        expect(q,'cat draft','newer')
        suspend(q,'terminal')
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'saveas 101 leaked','Use saveas PID NEWFILE')
        expect(q,'edit draft','Select an editable text file')
        logout(q)
        resume(q,ADMIN)
        click(q,391,273)
        q.move(1148,631,True)
        q.keys('ctrl-r')
        row(q,'Повторите Ctrl',1,10)
        q.keys('ctrl-r')
        row(q,'newer',1,1)
        q.keys('ctrl-w','f4')
        expect(q,'kill 100','OK')
        print('PASS concurrent write conflict, close protection, save as, user switch and reload')
        expect(q,'pkg trustx editor.apx '+pin,'Publisher pinned')
        expect(q,'pkg install editor.apx','Installed')
        expect(q,'run editor','Not installed or no process slot')
        line(q,'openwith editor draft')
        row(q,'Только чтение',0,10)
        q.keys('ctrl-a',*'denied','ctrl-s')
        row(q,'newer',0,1)
        row(q,'Только чтение',0,10)
        q.keys('ctrl-w','f4')
        line(q,'editwith editor draft')
        row(q,'newer',0,1)
        q.keys('ctrl-a','alt-shift',*'ghbdtn','alt-shift','ctrl-s')
        row(q,'Сохранено',0,10)
        q.keys('ctrl-w','f4')
        expect(q,'cat draft','привет')
        expect(q,'runtime','Faults      0')
        logout(q)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for key,text in [('alice/draft','привет'),('alice/recovered','conflict')]:
            pos,n=files[key]
            assert raw[pos:pos+n]==text.encode()
        assert 'bob/leaked' not in files
    print('PASS signed editor read-only and explicit write grants, byte-exact persisted text')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

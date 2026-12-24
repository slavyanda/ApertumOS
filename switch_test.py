"""Freeze and restore independent authenticated desktops without logging out."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import ADMIN, USER, LIGHT, enroll, login, logout, output, prompt, submit
from export import latest
from inbox import stage
from native_apps_test import row
from sdk import pack
from windows_test import current
from desktop_test import click
from ssd_test import capture, desktop, guest, line


def suspend(q,method='lock'):
    if method=='lock':
        q.keys('meta_l-l')
        q.wait('Win+L',lambda p:p((100,744))!=LIGHT and p((480,386))==LIGHT)
        q.keys('f2')
    elif method=='run':
        q.keys('meta_l-r')
        line(q,'switchuser')
    else:
        line(q,'switch')
    q.wait('suspended sign-in screen',prompt,60)


def resume(q,secret):
    submit(q,secret)
    q.wait('restored session',lambda p:p((100,744))==LIGHT,90)


def expect(q,command,text):
    line(q,command)
    output(q,text)


def check(folder,source,rounds):
    disk=folder/'session-switch.raw'
    shutil.copyfile(source,disk)
    package=folder/'saved.ospkg'
    package.write_bytes(pack(dict(id='saved',name='Saved',version='1',
        author='Apertum',description='PID stored in an A1 private page',
        code=[['pid',1],['store',1,0],'loop',['load',2,0],
              ['number',0,2],['sleep',0,0,0,20],['jump',0,0,0,'loop']])))
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[package])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.22
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'write private ownerdata','OK')
        expect(q,'pkg install saved','Installed')
        line(q,'run saved')
        output(q,'100',left=266,bottom=214)
        q.keys('f4')
        # Seven taskbar buttons after launching Saved. Centre of Terminal.
        click(q,727,772,'right')
        q.wait('terminal menu',lambda p:p((828,701))==p((828,661))==LIGHT)
        click(q,718,661)
        current(q,lambda contents:contents==())
        # An extra Terminal owns its own backing allocation and history.
        q.keys('a')
        draft=current(q,lambda contents:bool(contents))
        q.keys('meta_l-r')
        line(q,'journal')
        row(q,'> ',0,9)
        q.keys(*'alicepending')
        row(q,'> alicepending',0,9)
        capture(q,'owner-draft')
        suspend(q)
        capture(q,'suspended')
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'ps','PID STATE NAME')
        expect(q,'kill 100','No such PID')
        expect(q,'run saved','Not installed or no process slot')
        expect(q,'cat private','Not text')
        expect(q,'write private guestdata','OK')
        expect(q,'users list','User   bob  *')
        output(q,'Admin  alice  suspended',1)
        capture(q,'separate')
        line(q,'journal')
        row(q,'> ',0,9)
        q.keys(*'bobpending')
        row(q,'> bobpending',0,9)
        suspend(q,'run')
        q.keys('tab')
        for turn in range(rounds):
            resume(q,ADMIN)
            row(q,'> alicepending',0,9)
            capture(q,'resumed')
            if turn==rounds-1:
                q.keys('ret')
                row(q,'alicepending',0,1)
                q.keys('f4')
                current(q,lambda contents:contents==draft)
                q.keys('ctrl-w','f4')
                current(q,lambda contents:contents==())
                line(q,'ps')
                output(q,'101 SLEEP ',0)
                output(q,'100 SLEEP Saved',1)
                expect(q,'cat private','ownerdata')
                expect(q,'kill 102','No such PID')
                capture(q,'own-pids')
                suspend(q,'terminal')
            else:
                suspend(q,'lock')
            q.keys('tab')
            resume(q,USER)
            row(q,'> bobpending',0,9)
            if turn!=rounds-1:
                suspend(q,'run')
                q.keys('tab')
        print('PASS two independent drafts, A1/native PIDs, ownership, switches',2*rounds+2)
        q.keys('ret')
        row(q,'bobpending',0,1)
        q.keys('f4')
        expect(q,'cat private','guestdata')
        line(q,'ps')
        output(q,'102 SLEEP ')
        output(q,'PID STATE NAME',1)
        logout(q)
        resume(q,ADMIN)
        expect(q,'kill 100','OK')
        expect(q,'kill 101','OK')
        expect(q,'ps','PID STATE NAME')
        expect(q,'mem','Memory check passed')
        output(q,'Lazy pages     0',5)
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'ps','PID STATE NAME')
        expect(q,'cat journal.txt','bobpending')
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for user,content in [('alice',b'ownerdata'),('bob',b'guestdata')]:
            pos,n=files[user+'/private']
            assert raw[pos:pos+n]==content
            pos,n=files[user+'/journal.txt']
            assert raw[pos:pos+n]==user.encode()+b'pending\n'
    print('PASS logout destroys only the foreground session, pages reclaimed and disk export exact')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    parser.add_argument('--rounds',type=int,default=1)
    args=parser.parse_args()
    if args.rounds<1:
        parser.error('rounds must be positive')
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk,args.rounds)

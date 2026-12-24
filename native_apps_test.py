"""Exercise the CPL3 journal and monitor via the public desktop and AFS."""
from pathlib import Path
import mmap
import shutil
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output
from export import latest
from ssd_test import capture, desktop, guest, line


def row(q, text, slot, number):
    output(q, text, left=266+64*slot, bottom=196+48*slot+24*number)


def check(q):
    desktop(q)
    q.key_delay=.24
    q.keys('meta_l-r')
    line(q,'journal')
    row(q,'> ',0,9)
    line(q,'entry')
    row(q,'entry',0,1)
    for i in range(10):
        line(q,'r'+str(i))
    row(q,'r9',0,8)
    capture(q,'journal')
    q.keys('home')
    row(q,'entry',0,1)
    q.move(612,309,True)
    q.click('wheel-down')
    row(q,'r0',0,1)
    q.keys('end')
    row(q,'r9',0,8)
    q.keys('f4')
    line(q,'read journal.txt')
    row(q,'entry',1,1)
    q.keys(*'unsafe','ret')
    row(q,'entry',1,1)
    q.keys('meta_l-r')
    line(q,'monitor')
    row(q,'100',2,2)
    row(q,'101',2,3)
    row(q,'102',2,4)
    capture(q,'monitor')
    q.keys('f4')
    line(q,'runtime')
    output(q,'Faults      0')
    print('PASS native journal, keys, wheel, viewer and monitor',flush=True)
    enroll(q,'users init alice',ADMIN,False)
    enroll(q,'users add bob',USER,False)
    logout(q)
    q.keys('tab')
    login(q,USER,'bob')
    line(q,'ps')
    output(q,'PID STATE NAME')
    line(q,'read journal.txt')
    output(q,'Cannot launch')
    line(q,'journal')
    row(q,'> ',0,9)
    line(q,'myentry')
    row(q,'myentry',0,1)
    q.keys('f4')
    line(q,'cat journal.txt')
    output(q,'myentry')
    logout(q)
    login(q,ADMIN,'alice')
    line(q,'read journal.txt')
    row(q,'entry',0,1)
    q.keys('end')
    row(q,'r9',0,8)
    capture(q,'viewer')
    q.request('quit')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        folder=Path(work)
        disk=folder/'native.raw'
        shutil.copyfile('reference.raw',disk)
        with guest(folder,'ahci',disk,tablet=True) as q:
            check(q)
        with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
            _,items=latest(raw)
            for name,data in [('alice',b'entry\n'+b''.join(b'r%d\n'%i for i in range(10))),
                              ('bob',b'myentry\n')]:
                off,n=items[name+'/journal.txt']
                assert raw[off:off+n]==data
        print('PASS process cleanup on logout, private files and exact journal bytes')

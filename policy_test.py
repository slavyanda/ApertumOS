"""ASB1 next-boot policy and ASC1 runtime controls through the normal desktop."""
import argparse
import mmap
from pathlib import Path
import shutil
import struct
import tempfile

from account_test import ADMIN, BLUE, USER, enroll, login, logout, output, prompt
from desktop_test import click
from export import latest, snapshot
from ssd_test import capture, desktop, guest, line
from switch_test import expect


def check_share(q,command,expected):
    line(q,command)
    output(q,'units  automatic' if command=='svc policy' else 'units  running')
    output(q,expected,1)


def check(folder,source):
    disk=folder/'svc-start.raw'
    shutil.copyfile(source,disk)
    with guest(folder,'ahci',disk,tablet=True,cores=2) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        check_share(q,'svc policy','share  automatic')
        expect(q,'svc disable share','Startup policy saved for next boot')
        check_share(q,'svc list','share  running')
        check_share(q,'svc policy','share  manual')
        line(q,'svc')
        q.wait('service panel',lambda p:p((280,275))==p((280,339))==BLUE)
        # Auto/manual for the search worker, distinct from immediate stop.
        click(q,467,469)
        capture(q,'autostart')
        q.keys('esc')
        q.move(1150,600,True)
        check_share(q,'svc policy','share  manual')
        output(q,'search  manual',2)
        output(q,'Startup revision  2',8)
        check_share(q,'svc list','share  running')
        output(q,'search  running',2)
        expect(q,'pkg remove @services','Remove failed')
        logout(q)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        for i in range(2):
            generation,files=snapshot(raw,i,locations=True)
            pos,n=files['alice/apps/@services.asb']
            assert n==16 and struct.unpack_from('<4sIII',raw,pos)==(b'ASB1',2,96,0xffffffff^96)
            assert 'bob/apps/@services.asb' not in files
    print('PASS startup through CLI and panel, immediate services unaffected, durable ASB1')
    with guest(folder,'ahci',disk,tablet=True) as q:
        q.wait('cold boot login',prompt,100)
        q.key_delay=.21
        q.keys('tab')
        login(q,USER,'bob')
        check_share(q,'svc list','share  stopped')
        output(q,'search  stopped',2)
        expect(q,'svc enable share','Service control requires administrator rights')
        expect(q,'svc reset confirm','Service control requires administrator rights')
        expect(q,'share list','Sharing service unavailable')
        line(q,'svc')
        q.wait('read-only service panel',lambda p:p((280,275))==BLUE)
        click(q,467,469)
        q.keys('esc')
        q.move(1141,629,True)
        check_share(q,'svc policy','share  manual')
        output(q,'search  manual',2)
        logout(q)
        login(q,ADMIN,'alice')
        line(q,'svc start share')
        output(q,'share  running',4)
        check_share(q,'svc policy','share  manual')
        expect(q,'svc enable search','Startup policy saved for next boot')
        check_share(q,'svc list','share  running')
        output(q,'search  stopped',2)
        expect(q,'svc reset confirm','Startup policy saved for next boot')
        check_share(q,'svc policy','share  automatic')
        output(q,'Startup revision  4',8)
        logout(q)
        q.request('quit')
    with guest(folder,'ahci',disk) as q:
        q.wait('second reboot',prompt,100)
        q.key_delay=.21
        login(q,ADMIN,'alice')
        check_share(q,'svc list','share  running')
        output(q,'search  running',2)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        pos,n=files['alice/apps/@services.asb']
        assert struct.unpack_from('<4sIII',raw,pos)==(b'ASB1',4,0,0xffffffff)
    print('PASS access control, startup before login, independent manual start and two cold boots')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

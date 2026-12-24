"""A signed Counter upgrade and rollback in the x86-64 guest. Offline only."""
import mmap
from pathlib import Path
import shutil
import tempfile

import aps
from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from export import latest
from inbox import stage
from ssd_test import capture, desktop, guest, line
from test_aps import fixtures


def verify_app(q,current,other):
    line(q,'pkg verify counter')
    output(q,'APS1 signature and publisher OK')
    output(q,'Revision        '+str(current),2)
    output(q,'Alternate       '+str(other),1)


def check(folder):
    disk=folder/'updates.raw'
    pin=fixtures(folder)
    shutil.copyfile('reference.raw',disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[folder/(name+'.aps') for name in ('one','two','three','bad','other')]+
              [folder/'plain.ospkg'])
    with guest(folder,'ahci',disk,cores=2) as q:
        desktop(q)
        q.key_delay=.19
        line(q,'pkg verify one.aps')
        output(q,'Signature OK / untrusted publisher')
        line(q,'pkg install one.aps')
        output(q,'Invalid or missing package')
        line(q,'pkg verify bad.aps')
        output(q,'Invalid signature')
        capture(q,'untrusted')
        line(q,'pkg trust one.aps '+pin)
        output(q,'Publisher pinned')
        line(q,'pkg install counter')
        output(q,'Invalid or missing package')
        line(q,'pkg install one.aps')
        output(q,'Installed')
        verify_app(q,11,0)
        line(q,'pkg upgrade two.aps')
        output(q,'Installed')
        verify_app(q,12,11)
        capture(q,'signed')
        print('PASS signed install, upgrade, untrusted key, damaged signature and unsigned rejection')
        line(q,'run counter')
        q.wait('A1 moved to front',lambda p:p((300,102))==(234,241,248))
        capture(q,'counter')
        q.keys('f4')
        line(q,'pkg rollback counter')
        output(q,'Version activated')
        verify_app(q,11,12)
        line(q,'pkg install two.aps')
        output(q,'Invalid or missing package')
        line(q,'pkg install other.aps')
        output(q,'Invalid or missing package')
        verify_app(q,11,12)
        capture(q,'rollback')
        q.request('quit')
    with guest(folder,'ahci',disk) as q:
        desktop(q)
        q.key_delay=.23
        verify_app(q,11,12)
        line(q,'pkg restore counter')
        output(q,'Version activated')
        verify_app(q,12,11)
        line(q,'pkg upgrade three.aps')
        output(q,'Installed')
        verify_app(q,13,12)
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        line(q,'pkg revoke '+pin)
        output(q,'Administrator required')
        line(q,'run counter')
        output(q,'Not installed or no process slot')
        line(q,'pkg policy')
        output(q,'Pinned publisher SHA-256',2)
        capture(q,'restricted')
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for name,revision in [('counter.aps',13),('counter.alternate.aps',12)]:
            pos,n=files['alice/apps/'+name]
            assert aps.verify(raw[pos:pos+n],pin)==('counter',revision)
        assert not any(name.startswith('bob/apps/counter') for name in files)
    with guest(folder,'ahci',disk) as q:
        q.wait('admin login',prompt,100)
        q.key_delay=.23
        login(q,ADMIN,'alice')
        verify_app(q,13,12)
        line(q,'pkg revoke '+pin)
        output(q,'Publisher revoked')
        line(q,'run counter')
        output(q,'Not installed or no process slot')
        capture(q,'revoked')
        q.request('quit')
    print('PASS restart after rollback, replay denial, restore, export, user scope and revocation')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        check(Path(work))

"""Four authenticated sessions, explicit copies, application storage and revocation."""
import argparse
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from export import latest, ASR_HEADER, AKV_HEADER, share_record, state_record
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from state_test import fixture
from switch_test import expect, resume, suspend

CAROL,DAVE='stafftest3','stafftest4'


def verify(raw,pin,signed):
    _,files=latest(raw)
    def read(name):
        pos,n=files[name]
        return raw[pos:pos+n]
    assert read('alice/secret')==b'later'
    assert read('bob/inbox/note')==b'original'
    assert read('bob/inbox/tasks.apx')==signed
    assert read('bob/apps/tasks.apx')==signed
    assert 'alice/apps/@share-1-note.asr' not in files
    name='alice/apps/@share-1-tasks.apx'
    data=read(name+'.asr')
    assert share_record(data,name,0) and data[ASR_HEADER.size:]==signed
    assert not share_record(data,name,2) and not share_record(data[:-1],name,0)
    for uid,name in enumerate(['alice','bob']):
        key=name+'/apps/@state-'+pin+'-tasks'
        data=read(key+'.akv')
        assert state_record(data,key,uid) and not state_record(data,key,1-uid)
        assert data[AKV_HEADER.size+12:].rstrip(b'\0')==name.encode()
    assert read('carol/journal.txt')==b'caroldraft\n'
    assert read('dave/journal.txt')==b'davedraft\n'


def check(folder,source):
    pin=fixture(folder)
    disk=folder/'four-users.raw'
    shutil.copyfile(source,disk)
    package=folder/'tasks.apx'
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[package])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        for name,secret in [('bob',USER),('carol',CAROL),('dave',DAVE)]:
            enroll(q,'users add '+name,secret,False)
        expect(q,'users add fifth','Account limit reached')
        expect(q,'pkg trustx tasks.apx '+pin,'Publisher pinned')
        expect(q,'pkg install tasks.apx','Installed')
        expect(q,'write secret original','OK')
        expect(q,'share send bob secret note','Copy offered')
        expect(q,'share send bob secret note','Cannot share this file')
        expect(q,'write secret later','OK')
        expect(q,'share send bob tasks.apx','Copy offered')
        expect(q,'share send bob apps/tasks','Cannot share this file')
        expect(q,'share out','bob  tasks.apx')
        output(q,'bob  note',1)
        capture(q,'share-out')
        line(q,'run tasks')
        line(q,'alice')
        row(q,'> [ ]  alice',0,2)
        suspend(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'cat secret','Not text')
        expect(q,'share list','alice  tasks.apx')
        output(q,'alice  note',1)
        expect(q,'share get alice note','Saved in inbox')
        expect(q,'share get alice note','Unavailable or name in use')
        expect(q,'cat inbox/note','original')
        expect(q,'share get alice tasks.apx','Saved in inbox')
        expect(q,'share send dave tasks.apx','Cannot share this file')
        expect(q,'pkg install tasks.apx','Installed')
        capture(q,'share-in')
        line(q,'run tasks')
        row(q,'Выполнено    0 из 0',0,1)
        line(q,'bob')
        row(q,'> [ ]  bob',0,2)
        q.keys('f4')
        start=q.resets
        line(q,'reboot')
        q.keys('ret','esc')
        expect(q,'cat inbox/note','original')
        assert q.resets==start
        suspend(q,'terminal')
        print('PASS frozen offer, accepted file, administrator-only signed distribution and guarded reboot')
        for name,secret in [('carol',CAROL),('dave',DAVE)]:
            q.keys('tab')
            login(q,secret,name)
            expect(q,'share list','No shared files')
            expect(q,'share get alice note','Unavailable or name in use')
            expect(q,'run tasks','Not installed or no process slot')
            line(q,'journal')
            q.keys(*(name+'draft'))
            row(q,'> '+name+'draft',0,9)
            suspend(q)
        q.keys('tab')
        resume(q,ADMIN)
        row(q,'> [ ]  alice',0,2)
        q.keys('f4')
        expect(q,'users list','User   dave  suspended')
        output(q,'User   carol  suspended',1)
        output(q,'User   bob  suspended',2)
        output(q,'Admin  alice  *',3)
        capture(q,'four-sessions')
        expect(q,'share revoke bob note','Offer revoked')
        line(q,'svc stop share')
        output(q,'share  stopped',4)
        expect(q,'share list','Sharing service unavailable')
        line(q,'svc start share')
        output(q,'share  running',4)
        expect(q,'pkg revokex '+pin,'Publisher revoked')
        expect(q,'ps','PID STATE NAME')
        suspend(q,'terminal')
        q.keys('tab')
        resume(q,USER)
        expect(q,'ps','PID STATE NAME')
        expect(q,'run tasks','Not installed or no process slot')
        expect(q,'share get alice note another','Unavailable or name in use')
        expect(q,'share get alice tasks.apx again.apx','Unavailable or name in use')
        expect(q,'cat inbox/note','original')
        logout(q)
        for index,name,secret in [(2,'carol',CAROL),(3,'dave',DAVE)]:
            q.keys(*(['tab']*index))
            resume(q,secret)
            row(q,'> '+name+'draft',0,9)
            q.keys('ret')
            row(q,name+'draft',0,1)
            q.keys('f4')
            logout(q)
        resume(q,ADMIN)
        expect(q,'mem','Memory check passed')
        output(q,'Lazy pages     0',5)
        logout(q)
        q.request('quit')
        print('PASS four sessions, revocation on resume, service control, independent drafts and reclamation')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        verify(raw,pin,package.read_bytes())
    with guest(folder,'ahci',disk) as q:
        q.wait('login after cold boot',prompt,100)
        q.key_delay=.23
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'cat inbox/note','original')
        expect(q,'run tasks','Not installed or no process slot')
        q.request('quit')
    print('PASS independent account records and ASR1 export, durable revocation and accepted copy')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

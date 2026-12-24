"""Signed, windowless processes. Client binding, supervisor, policy and cold boots."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import tempfile
import time

import aps
import apx
from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from desktop_test import click
from export import latest, unit_record
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from switch_test import expect, resume, suspend
from test_aps import ephemeral


def fixtures(folder):
    key=folder/'first.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    files=[]
    for name,src,revision in [('mathd','examples/mathd',1),('mathdesk','examples/mathdesk',1),
                              ('next','examples/mathd',2),('probe','native/test_unit',1),
                              ('broken','native/test_unit_bad',1)]:
        spec=json.loads(Path('examples/mathd.json' if src.startswith('native/') else src+'.json').read_text())
        if src.startswith('native/'):
            spec.update(id=name,name=name)
        spec.update(version=str(revision))
        data=apx.build(Path(src+'.c'),spec,key,revision)
        assert apx.verify(data,pin)==(spec['id'],revision)
        path=folder/(name+'.apx')
        path.write_bytes(data)
        files.append(path)
    return pin,files


def check(folder,source):
    pin,apps=fixtures(folder)
    disk=folder/'headless.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,apps)
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.18
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'unit list','No private services')
        expect(q,'pkg trustx mathd.apx '+pin,'Publisher pinned')
        for app in ('mathd','mathdesk','probe','broken'):
            expect(q,'pkg install '+app+'.apx','Installed')
        expect(q,'run mathd','Not installed or no process slot')
        expect(q,'unit enable mathdesk','Signed service required')
        expect(q,'unit enable mathd','Startup approved for this exact version')
        expect(q,'unit status mathd','mathd  ready  automatic')
        expect(q,'unit call mathd sqrt(81)+2^6','Request queued')
        expect(q,'unit call mathd 8','Read the previous reply first')
        expect(q,'unit result mathd','73')
        expect(q,'unit result mathd','No reply')
        expect(q,'unit call mathd 1/0','Request queued')
        expect(q,'unit result mathd','Invalid service input')
        expect(q,'unit call mathd 8/7','Request queued')
        expect(q,'unit result mathd','1.142857')
        print('PASS signed headless service, request ordering, explicit replies and validation')
        line(q,'run mathdesk')
        output(q,'Нет подключения',left=266,bottom=244,threshold=155,channel=1)
        q.keys('f4')
        expect(q,'unit bind mathd 100','Client connected')
        expect(q,'unit bind mathd 100','Need an unbound local client')
        click(q,343,112)
        q.move(1153,615,True)
        row(q,'Служба подключена',0,2)
        line(q,'12*20-1')
        row(q,'= 239',0,6)
        capture(q,'client')
        q.keys('f4')
        expect(q,'unit status mathd','mathd  ready  automatic')
        output(q,'Handled       4',3)
        capture(q,'worker')
        suspend(q,'terminal')
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'unit list','No private services')
        expect(q,'unit bind mathd 100','Unknown local service')
        expect(q,'unit enable mathd','Signed service required')
        logout(q)
        resume(q,ADMIN)
        expect(q,'unit list','mathd  ready  automatic')
        click(q,343,112)
        q.move(1153,615,True)
        output(q,'Нет подключения',left=266,bottom=244,threshold=155,channel=1)
        q.keys('ctrl-w','f4')
        print('PASS client binding, reply wakeup, disconnected after a profile switch')
        expect(q,'unit start probe','Service requested')
        for cause,test in [('protocol','bad'),('timeout','wait'),('exception','fault'),('exit','exit')]:
            expect(q,'unit restart probe','Service requested')
            expect(q,'unit call probe '+test,'Request queued')
            time.sleep(1.7)
            expect(q,'unit status probe','probe  ready  manual')
            output(q,'Last fault    '+cause,1)
            expect(q,'unit result probe','No reply')
            expect(q,'unit call mathd 3*5','Request queued')
            expect(q,'unit result mathd','15')
        expect(q,'unit start broken','Service requested')
        time.sleep(4)
        expect(q,'unit status broken','broken  failed  manual')
        output(q,'Faults        4',2)
        output(q,'Starts        4',4)
        capture(q,'backoff')
        expect(q,'unit disable broken','Service disabled and stopped')
        expect(q,'unit disable probe','Service disabled and stopped')
        print('PASS protocol error, CPU timeout, exception, exit and restart limit')
        expect(q,'pkg upgrade next.apx','Installed')
        expect(q,'unit status mathd','mathd  changed  automatic')
        expect(q,'unit start mathd','New approval required')
        expect(q,'unit call mathd 1','Service unavailable')
        logout(q)
        q.request('quit')
    with guest(folder,'ahci',disk) as q:
        q.wait('login after upgrade',prompt,100)
        q.key_delay=.19
        login(q,ADMIN,'alice')
        expect(q,'unit status mathd','mathd  changed  automatic')
        expect(q,'unit enable mathd','Startup approved for this exact version')
        expect(q,'unit status mathd','mathd  ready  automatic')
        output(q,'Revision      2',5)
        line(q,'svc stop apps')
        expect(q,'unit list','User services unavailable')
        line(q,'svc start apps')
        expect(q,'unit list','mathd  ready  automatic')
        expect(q,'unit stop mathd','Service stopped')
        expect(q,'unit status mathd','mathd  stopped  automatic')
        logout(q)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        assert 'bob/apps/@units.aup' not in files
        pos,n=files['alice/apps/@units.aup']
        policy=raw[pos:pos+n]
        assert unit_record(policy,0) and not unit_record(policy,1)
        assert policy[16:22]==b'mathd\0'
    with guest(folder,'ahci',disk) as q:
        q.wait('login after approval',prompt,100)
        q.key_delay=.19
        login(q,ADMIN,'alice')
        expect(q,'unit status mathd','mathd  ready  automatic')
        expect(q,'unit call mathd 17+4','Request queued')
        expect(q,'unit result mathd','21')
        expect(q,'pkg revokex '+pin,'Publisher revoked')
        expect(q,'unit list','mathd  changed  automatic')
        expect(q,'unit restart mathd','New approval required')
        expect(q,'unit disable mathd','Service disabled and stopped')
        expect(q,'unit list','No private services')
        expect(q,'runtime','Faults      0')
        q.request('quit')
    print('PASS new version approval, dependencies, revocation and two cold boots')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

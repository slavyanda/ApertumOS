"""Install native APX1 applications through xHCI and the inbox. Use only a scratch disk."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import tempfile
import time

import apx
from account_test import output
from export import latest
from inbox import stage
from native_apps_test import row
from ssd_test import capture, desktop, guest, line, make_image
from test_apx import fixtures


def expect(q,command,text):
    line(q,command)
    output(q,text)


def check(folder,source):
    pin=fixtures(folder)
    spec=json.loads(Path('examples/units.json').read_text())
    spec.update(id='probe',name='Probe')
    (folder/'probe.apx').write_bytes(
        apx.build(Path('native/test_client.c'),spec,folder/'first.pem',1))
    disk=folder/'signed.raw'
    flash=folder/'delivery.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[folder/(name+'.apx') for name in ('next','bad','other','extra','probe')])
    media=make_image({'UNITS.APX':(folder/'units.apx').read_bytes(),
                      'WRONG.APS':(folder/'units.apx').read_bytes()})
    media[450]=12
    flash.write_bytes(media)
    with guest(folder,'ahci',disk,cores=4,flash=flash) as q:
        desktop(q)
        q.key_delay=.2
        q.request('device_add',driver='usb-storage',bus='xhci.0',drive='flash',id='delivery')
        time.sleep(1)
        expect(q,'usb get wrong.aps','Malformed signed package')
        expect(q,'usb get units.apx','Imported')
        q.detach('delivery')
        expect(q,'pkg policyx','APX1 blocked / no native publisher')
        expect(q,'pkg verify units.apx','Signature OK / untrusted publisher')
        expect(q,'pkg install units.apx','Invalid or missing package')
        expect(q,'pkg trustx units.apx '+pin,'Publisher pinned')
        expect(q,'pkg verify bad.apx','Invalid signature')
        expect(q,'pkg install other.apx','Invalid or missing package')
        expect(q,'pkg install units.apx','Installed')
        expect(q,'pkg install probe.apx','Installed')
        expect(q,'pkg upgrade extra.apx','Invalid or missing package')
        expect(q,'pkg upgrade next.apx','Installed')
        expect(q,'pkg verify units','APX1 signature and publisher OK')
        output(q,'Revision        2',2)
        output(q,'Alternate       1',1)
        capture(q,'apx-signed')
        line(q,'run units')
        row(q,'> 0 MiB',0,2)
        q.keys('2','5','6')
        row(q,'268435456 B',0,8)
        row(q,'262144.000 KiB',0,5)
        q.keys('up')
        row(q,'274877906944 B',0,8)
        q.keys('down')
        row(q,'268435456 B',0,8)
        capture(q,'units')
        q.keys('f4')
        for slot in (1,2):
            line(q,'run probe')
            row(q,'Restricted PID '+str(100+slot),slot,0)
            row(q,'No file, process table or IPC access',slot,1)
            q.keys('b','f4')
        line(q,'run probe')
        row(q,'Restricted PID 103',3,0)
        q.keys('x','f4')
        expect(q,'runtime','Faults      1')
        expect(q,'ps','103 FAULT Probe')
        output(q,'102 READY Probe',1)
        output(q,'101 READY Probe',2)
        output(q,'100 SLEEP Units',3)
        capture(q,'apx-fault')
        for pid in (101,102,103):
            expect(q,'kill '+str(pid),'OK')
        expect(q,'pkg rollback units','Version activated')
        expect(q,'ps','PID STATE NAME')
        expect(q,'pkg install next.apx','Invalid or missing package')
        print('PASS native USB install, declaration, preemption, private fault, live peer and rollback')
        q.request('quit')
    assert flash.read_bytes()==media
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for name,revision in [('units.apx',1),('units.alternate.apx',2)]:
            pos,n=files['apps/'+name]
            assert apx.verify(raw[pos:pos+n],pin)==('units',revision)
        assert 'apps/@native.pin' in files
    with guest(folder,'ahci',disk,cores=1) as q:
        desktop(q)
        q.key_delay=.21
        expect(q,'pkg verify units','APX1 signature and publisher OK')
        output(q,'Revision        1',2)
        expect(q,'pkg restore units','Version activated')
        line(q,'run units')
        row(q,'> 0 MiB',0,2)
        q.keys('f4')
        expect(q,'pkg revokex '+pin,'Publisher revoked')
        expect(q,'ps','PID STATE NAME')
        expect(q,'run units','Not installed or no process slot')
        expect(q,'pkg policy','SDK mode / unsigned A1 enabled')
        capture(q,'apx-revoked')
        q.request('quit')
    print('PASS export, persisted policy, cold restart, restore and live revocation independent of A1')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

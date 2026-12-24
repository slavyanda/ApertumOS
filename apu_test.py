"""End-to-end APU1 trial, lost power, confirmation and fallback on a private disk."""
import argparse
from contextlib import contextmanager
from hashlib import sha256
import mmap
from pathlib import Path
import shutil
import struct
import tempfile
import time
import zlib

import aps
from account_test import output
from desktop_test import BLUE, click
from export import latest
from pc.build.fat32 import make_image
from ssd_test import capture, desktop, guest, line, long_line, validate
from test_apu import fixtures

ROOT=(2048+32+2048)*512
BANKS=[ROOT+(n*8192-2)*512 for n in (1,2)]
SECTORS=[ROOT+(24576-2+offset)*512 for offset in (0,64)]


def journal(disk):
    with disk.open('rb') as f:
        records=[]
        for pos in SECTORS:
            f.seek(pos)
            record=f.read(512)
            assert zlib.crc32(record[:508])==struct.unpack_from('<I',record,508)[0]
            assert record[:4]==b'ABR1'
            records.append(struct.unpack_from('<7I',record,4))
    return max(records)[2:]


def status(q,running,revision,stable,mode='Stable'):
    line(q,'update')
    output(q,'Running bank    '+str(running),6)
    output(q,'Running revision '+str(revision),5)
    output(q,'Confirmed bank  '+str(stable),4)
    output(q,mode)


def test(folder,source,kind):
    disk=folder/'trial.raw'
    flash=folder/'source.raw'
    shutil.copyfile(source,disk)
    validate(disk,initial=True)
    assert journal(disk)==(0,0,0,0,0)
    pin=fixtures(folder,Path('payload.bin'))
    original=Path('payload.bin').read_bytes()
    package=aps.sign(Path('dist/counter.ospkg').read_bytes(),folder/'other.pem',17)

    @contextmanager
    def boot(label=None):
        media=None
        if label:
            media=make_image({'APERTUM.UPD':(folder/(label+'.upd')).read_bytes(),
                              'SIGNED.APS':package})
            media[450]=12
            flash.write_bytes(media)
        with guest(folder,kind,disk,flash=flash if label else None,cores=2,tablet=True) as q:
            desktop(q)
            q.key_delay=.22
            if label:
                q.request('device_add',driver='usb-storage',bus='xhci.0',drive='flash',id='updates')
                time.sleep(1.0)
            yield q
            q.request('quit')
        if label:
            assert sha256(flash.read_bytes()).digest()==sha256(media).digest()
        with disk.open('rb') as f:
            f.seek(ROOT+1536)
            assert f.read(len(original))==original

    with boot('one') as q:
        status(q,0,0,0)
        line(q,'write keep retained')
        output(q,'OK')
        long_line(q,'usb get signed.aps')
        output(q,'Imported')
        line(q,'pkg verify signed.aps')
        output(q,'Signature OK / untrusted publisher')
        long_line(q,'update check')
        output(q,'Valid signature / confirm key offline')
        output(q,'USB revision    41',1)
        capture(q,'update-check')
        q.keys('f5','5')
        q.wait('update page',lambda p:p((570,497))==BLUE)
        click(q,1012,449)
        q.wait('USB build number',lambda p:p((570,497))==BLUE and
               any(p((x,y))[0]<130 for x in range(940,1060) for y in range(396,414)),60)
        capture(q,'update-settings')
        q.keys('f4')
        long_line(q,'update try '+pin)
        output(q,'Restart to activate')
        line(q,'update')
        output(q,'Trial on next boot')
        capture(q,'update-scheduled')
    assert journal(disk)==(0,0,1,1,41)
    print('PASS native USB verification, app import, first bank and durable trial token')
    with boot() as q:
        status(q,1,41,0,'Trial / update confirm to keep')
        capture(q,'update-trial')
        # Power cut. The desktop has not confirmed the trial.
    assert journal(disk)==(0,0,1,0,41)
    with boot() as q:
        status(q,0,0,0)
        capture(q,'update-recovered')
        line(q,'update confirm')
        output(q,'Confirmation refused')
        line(q,'update retry')
        output(q,'Restart to activate')
    with boot() as q:
        status(q,1,41,0,'Trial / update confirm to keep')
        line(q,'update confirm')
        output(q,'System update confirmed')
        capture(q,'update-confirm')
    assert journal(disk)==(1,0,0,0,41)
    print('PASS power loss on trial, recovery to factory, retry and confirmation')
    with boot('two') as q:
        status(q,1,41,1)
        long_line(q,'update try')
        output(q,'Restart to activate')
    assert journal(disk)==(1,0,2,1,42)
    with boot() as q:
        status(q,2,42,1,'Trial / update confirm to keep')
        q.keys('f5','5')
        q.wait('trial page',lambda p:p((570,497))==BLUE and p((735,495))==BLUE)
        capture(q,'update-settings-trial')
        click(q,907,502)
        q.wait('confirmed',lambda p:p((570,497))==BLUE and p((735,495))!=BLUE,60)
        q.keys('f4')
        status(q,2,42,2)
    assert journal(disk)==(2,1,0,0,42)
    with boot('other') as q:
        status(q,2,42,2)
        long_line(q,'update check')
        output(q,'Wrong system publisher')
        long_line(q,'update try')
        output(q,'Update rejected')
        line(q,'update rollback')
        output(q,'Restart to activate')
    assert journal(disk)==(1,2,0,0,42)
    with boot() as q:
        status(q,1,41,1)
        capture(q,'update-old')
        line(q,'update rollback')
        output(q,'Restart to activate')
    assert journal(disk)==(2,1,0,0,42)
    print('PASS second bank, changed issuer refused, explicit rollback and return')
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        raw[BANKS[1]+512]^=1
    with boot() as q:
        status(q,1,41,2,'Fallback or reboot pending')
        capture(q,'update-fallback')
        line(q,'cat keep')
        output(q,'retained')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        pos,n=files['keep']
        assert raw[pos:pos+n]==b'retained'
    print('PASS corrupt active bank, verified fallback, user file and original EFI unchanged')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('disk',type=Path)
    parser.add_argument('--kind',choices=['ahci','nvme','virtio'],default='ahci')
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        test(Path(work),args.disk,args.kind)

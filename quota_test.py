"""Install AFS4 and verify per-owner limits for large asynchronous files."""
from argparse import ArgumentParser
import mmap
from pathlib import Path
import shutil
import struct
import tempfile

from account_test import ADMIN, USER, enroll, login, logout, output, prompt
from disk import a4_index
from export import DIRECTORY_SECTOR, latest, snapshot
from ssd_test import capture, desktop, guest, install, line, MIB
from switch_test import expect


def check(folder,source,kind):
    disk=folder/'stream-quota.img'
    if source:
        if not source.is_file() or source.is_symlink():
            raise ValueError('A regular test image is required')
        shutil.copyfile(source,disk)
    else:
        with disk.open('xb') as f:
            f.truncate(192*MIB)
        install(folder,kind,disk)
    with guest(folder,kind,disk,cores=4) as q:
        desktop(q)
        q.key_delay=.2
        enroll(q,'users init alice',ADMIN,False)
        enroll(q,'users add bob',USER,False)
        expect(q,'users expand confirm','AID2 enabled')
        expect(q,'users storage bob 999999','Limit must cover usage')
        expect(q,'users storage bob 4','Directory updated')
        expect(q,'users storage bob','Limit MiB         4')
        logout(q)
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'users storage bob 8','Administrator required')
        expect(q,'quota','Limit MiB         4')
        expect(q,'mkfile payload 2 x','OK')
        expect(q,'cp payload clone','OK')
        expect(q,'verify payload','CRC OK')
        expect(q,'quota','Limit MiB         4')
        output(q,'Large file bytes  4194304',1)
        capture(q,'quota')
        line(q,'mkfile extra 1 y')
        expect(q,'stat extra','Check path')
        expect(q,'rm clone','OK')
        line(q,'cp payload second')
        expect(q,'stat second','Check path')
        expect(q,'quota','Limit MiB         4')
        output(q,'Large file bytes  4194304',1)
        logout(q)
        login(q,ADMIN,'alice')
        expect(q,'stat payload','Check path')
        expect(q,'users storage bob 3','Limit must cover usage')
        expect(q,'users storage bob 6','Directory updated')
        logout(q)
        q.request('quit')
        print('PASS asynchronous stream allowance, copying, trash, administrator limits and privacy',kind)
    with guest(folder,kind,disk,cores=2) as q:
        q.wait('login after cold boot',prompt,100)
        q.key_delay=.21
        q.keys('tab')
        login(q,USER,'bob')
        expect(q,'quota','Limit MiB         6')
        output(q,'Large file bytes  4194304',1)
        expect(q,'cp payload second','OK')
        expect(q,'verify second','CRC OK')
        expect(q,'quota','Limit MiB         6')
        output(q,'Large file bytes  6291456',1)
        logout(q)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        for i in range(2):
            assert snapshot(raw,i,locations=True)
            at=a4_index(i)+DIRECTORY_SECTOR*512
            assert struct.unpack_from('<I',raw,at+3232)[0]==6
        _,files=latest(raw)
        assert not any(key in files for key in ('bob/clone','bob/extra','alice/payload'))
        assert files['bob/payload'][0]!=files['bob/second'][0]
        for name in ('bob/payload','bob/second'):
            at,n=files[name]
            assert n==2*MIB and raw[at:at+n]==b'x'*n
    print('PASS both directories, persistent increase and byte-exact private stream export',kind)


if __name__=='__main__':
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path)
    parser.add_argument('--kind',default='nvme',choices=['ahci','nvme','virtio'])
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk,args.kind)

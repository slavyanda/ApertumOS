"""Exercise asynchronous stream I/O, cancellation and reset on disposable AFS4 copies."""
from argparse import ArgumentParser
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import output
from export import latest, snapshot
from ssd_test import capture, desktop, guest, install, line, long_line, MIB, validate


def check_disk(disk):
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        assert all(snapshot(raw,i,locations=True) for i in range(2))
        generation,files=latest(raw)
        assert not {'cancelled','unfinished','duplicate'}.intersection(files)
        assert files['first'][0]!=files['copy'][0]
        for name in ['first','copy']:
            at,n=files[name]
            assert n==16*MIB
            for offset in range(at,at+n,MIB):
                assert raw[offset:offset+MIB]==b'w'*MIB
        at,n=files['other']
        assert raw[at:at+n]==b'kept'
        return generation


def exercise(folder,disk,kind,cores):
    with guest(folder,kind,disk,cores=cores) as q:
        desktop(q)
        q.key_delay=.23
        line(q,'cpu')
        output(q,f'CPUs online      {cores}',2)
        line(q,'mkfile cancelled 300 x')
        output(q,'I/O started')
        capture(q,'transfer')
        q.keys('ctrl-c')
        output(q,'I/O cancelled')
        line(q,'io status')
        output(q,'I/O  cancelled',4)
        long_line(q,'mkfile first 16 w')
        output(q,'OK')
        long_line(q,'cp first copy')
        output(q,'OK')
        long_line(q,'verify copy')
        output(q,'CRC OK')
        line(q,'io')
        output(q,'I/O  complete',4)
        output(q,'Bytes done     16777216',3)
        output(q,'Worker chunks  '+('32' if cores>1 else '0'))
        capture(q,'finished')
        line(q,'write other kept')
        output(q,'OK')
        q.request('quit')
    before=check_disk(disk)

    # Cut power after the first in-flight request. No index may point at
    # a partial stream, even though its unpublished sectors may be nonzero.
    with guest(folder,kind,disk,cores=cores) as q:
        desktop(q)
        q.key_delay=.23
        line(q,'mkfile unfinished 300 p')
        output(q,'I/O started')
        q.request('quit')
    assert before==check_disk(disk)
    with guest(folder,kind,disk,cores=cores) as q:
        desktop(q)
        q.key_delay=.23
        line(q,'cat other')
        output(q,'kept')
        long_line(q,'verify first')
        output(q,'CRC OK')
        q.request('quit')
    print(f'PASS {kind}, {cores} CPUs, cancel, generate, copy, verify, power loss and restart')


if __name__=='__main__':
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('kind',choices=['ahci','nvme','virtio'])
    parser.add_argument('--cores',type=int,choices=[1,2,4,8],default=4)
    parser.add_argument('--disk',type=Path,help='clean installed Disk IMG, always copied first')
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        folder=Path(work)
        disk=folder/'test.raw'
        if args.disk:
            shutil.copyfile(args.disk,disk)
        else:
            with disk.open('xb') as f:
                f.truncate(512*MIB)
            install(folder,args.kind,disk)
        validate(disk,initial=True)
        exercise(folder,disk,args.kind,args.cores)

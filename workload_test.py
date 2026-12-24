"""Measure a mixed AFS4 workload through the same public UI for both releases.

Use installed Disk ZIPs or a pristine installed IMG. The image is never
opened for writing, only disposable copies. Run versions serially under
identical QEMU CPU, RAM, VGA and USB settings. Results include QMP overhead.
"""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import statistics
import tempfile
import time
from zipfile import ZipFile

from account_test import BLUE, output
from export import latest
from ssd_test import capture, desktop, guest, line, MIB


def extract(source,dest):
    if source.suffix.lower()=='.zip':
        with ZipFile(source) as z:
            name,=[n for n in z.namelist() if n.endswith('-Disk.img')]
            with z.open(name) as src,dest.open('xb') as f:
                shutil.copyfileobj(src,f)
    else:
        shutil.copyfile(source,dest)
    with dest.open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        generation,files=latest(raw)
        assert generation==2 and len(files)==6 and len(raw)==512*MIB


def idle(p):
    return len({p((x,y)) for x in range(513,554) for y in range(516,534)})==1


def run_command(q,command,menu=False):
    q.keys(*command)
    q.wait('typed '+command,lambda p:not idle(p))
    t0=time.monotonic()
    q.hmp('sendkey ret 65')
    latency=None
    if menu:
        time.sleep(.25)
        click=time.monotonic()
        q.hmp('sendkey home 65')
        q.wait('launcher while writing',lambda p:p((640,207))==BLUE,240)
        latency=time.monotonic()-click
        capture(q,'overlap')
        time.sleep(.1)
        q.keys('esc')
        q.wait('launcher closed',lambda p:p((640,207))!=BLUE)
    q.wait('completed '+command,idle,240)
    elapsed=time.monotonic()-t0
    output(q,'CRC OK' if command.startswith('verify ') else 'OK')
    return elapsed,latency


def check(folder,disk,kind,cores,mib):
    with guest(folder,kind,disk,cores=cores) as q:
        desktop(q)
        q.key_delay=.2
        line(q,'write started yes')
        output(q,'OK')
        write,_=run_command(q,f'mkfile first {mib} z')
        read,_=run_command(q,'verify first')
        total,latency=run_command(q,f'mkfile second {mib} y',True)
        q.request('quit')
    with disk.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as raw:
        _,files=latest(raw)
        for name,value in [('first',b'z'),('second',b'y')]:
            at,n=files[name]
            assert n==mib*MIB
            for i in range(at,at+n,MIB):
                assert raw[i:i+MIB]==value*MIB
    return dict(write_s=round(write,3),verify_s=round(read,3),
                write_MiBs=round(mib/write,2),verify_MiBs=round(mib/read,2),
                mixed_s=round(total,3),launcher_ms=round(latency*1000))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images',nargs='+',type=Path)
    parser.add_argument('--cores',type=int,choices=(1,2,4,8),default=4)
    parser.add_argument('--kind',choices=('ahci','nvme','virtio'),default='ahci')
    parser.add_argument('--mib',type=int,choices=range(16,193),metavar='16..192',default=96)
    parser.add_argument('--trials',type=int,choices=range(1,11),default=3)
    args=parser.parse_args()
    runs={str(p):[] for p in args.images}
    print(json.dumps(dict(cores=args.cores,disk=args.kind,mib=args.mib)),flush=True)
    for t in range(args.trials):
        for p in args.images[::(-1 if t%2 else 1)]:
            with tempfile.TemporaryDirectory() as work:
                folder=Path(work)
                disk=folder/'session.raw'
                extract(p,disk)
                result=check(folder,disk,args.kind,args.cores,args.mib)
                runs[str(p)].append(result)
                print(json.dumps(dict(image=p.name,trial=t+1,**result)),flush=True)
    for name,rows in runs.items():
        median={k:statistics.median(r[k] for r in rows) for k in rows[0]}
        print(json.dumps(dict(image=Path(name).name,median=median)),flush=True)


if __name__=='__main__':
    main()

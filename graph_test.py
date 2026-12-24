"""Use the real APG1 framebuffer and mouse. Verify coordinates against the curve."""
import argparse
import json
import mmap
from pathlib import Path
import shutil
import tempfile

import aps
import apx
from account_test import output
from desktop_test import click
from inbox import stage
from search_test import row
from ssd_test import capture, desktop, guest, line
from test_aps import ephemeral


def trace(p,x,y):
    # The central stroke is opaque and neighbouring samples are antialiased.
    r,g,b=p((x,y))
    return r<95 and g>200 and b>150


def check(folder,source):
    key=folder/'first.pem'
    ephemeral(key)
    pin=aps.fingerprint(aps.public_key(key))
    path=folder/'graph.apx'
    spec=json.loads(Path('examples/graph.json').read_text())
    path.write_bytes(apx.build(Path('native/graph.c'),spec,key,1))
    disk=folder/'graph.raw'
    shutil.copyfile(source,disk)
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[path])
    with guest(folder,'ahci',disk,tablet=True,cores=4) as q:
        desktop(q)
        q.key_delay=.23
        q.keys('meta_l-r')
        line(q,'plot')
        row(q,'y = sin(x)+cos(2*x)/2',0,0)
        q.wait('default f(0)=0.5',lambda p:trace(p,546,316))
        capture(q,'graph')
        q.keys('x','shift-6','2','ret')
        row(q,'y = x^2',0,0)
        q.wait('f(0)=0, f(+/-1)=1',lambda p:trace(p,546,340) and trace(p,594,292)
               and trace(p,498,292))
        click(q,594,292)
        q.move(1160,658,True)
        row(q,'x = 1.00       y = 1.00',0,11)
        capture(q,'graph-point')
        q.keys('equal')
        row(q,'x = 0.50       y = 0.25',0,11)
        q.keys('home','1','slash','x','ret')
        row(q,'y = 1/x',0,0)
        q.wait('gap at 0, f(-1)=-1',lambda p:not trace(p,546,340) and trace(p,498,388))
        click(q,546,340)
        q.move(1160,658,True)
        row(q,'x = 0.00       y = нет значения',0,11)
        q.keys('x','slash','ret')
        output(q,'Проверьте формулу',left=266,bottom=460,threshold=160,channel=1)
        q.keys('f7')
        row(q,'y = 1/x',0,0)
        q.keys('f4')
        line(q,'plot x')
        row(q,'y = x',1,0)
        q.wait('second y=x',lambda p:trace(p,610,388) and trace(p,562,436))
        q.keys('ctrl-w','f4')
        print('PASS graph, sample pixels, zoom, singularity, invalid formula and second window')
        line(q,'pkg trustx graph.apx '+pin)
        output(q,'Publisher pinned')
        line(q,'pkg install graph.apx')
        output(q,'Installed')
        line(q,'run graph')
        row(q,'y = sin(x)+cos(2*x)/2',1,0)
        q.wait('signed graph',lambda p:trace(p,610,364))
        q.keys('x','ret')
        row(q,'y = x',1,0)
        q.wait('signed y=x',lambda p:trace(p,610,388) and trace(p,562,436))
        capture(q,'graph-apx')
        q.keys('ctrl-w','f4')
        line(q,'kill 100')
        output(q,'OK')
        line(q,'runtime')
        output(q,'Faults      0')
        line(q,'mem')
        output(q,'Memory check passed')
        output(q,'Lazy pages     0',5)
        q.request('quit')
        print('PASS signed APX1 graphics, close, kill and memory reuse')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disk',type=Path,default=Path('reference.raw'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.disk)

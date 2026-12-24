"""Use the real VirtIO 2D scanout and a VirtIO system disk in QEMU."""
import argparse
from pathlib import Path
import shutil
import tempfile
from PIL import Image

from account_test import BLUE, output
from mouse_test import wait_pointer
from ssd_test import capture, desktop, guest, line


def test(folder,graphics):
    disk=folder/'session.raw'
    shutil.copyfile('reference.raw',disk)
    with guest(folder,'virtio',disk,tablet=True,cores=2,graphics=graphics) as q:
        desktop(q)
        q.key_delay=.25
        line(q,'video')
        output(q,'Present: VirtIO 2D',8)
        output(q,'1280 x 800 BGR',4)
        capture(q,graphics+'-display')
        # Sample a non-window region, paint over it with the cursor, move
        # and verify that the exact previous pixels are visible again.
        x,y=212,512
        q.request('screendump',filename=q.frame)
        with Image.open(q.frame) as image:
            region=[(i,j,image.getpixel((x+i,y+j))) for i in range(11) for j in range(21)]
        q.move(x,y,True)
        wait_pointer(q,x,y)
        q.move(444,588,True)
        wait_pointer(q,444,588)
        q.wait('cursor erased',lambda p:all(p((x+i,y+j))==c for i,j,c in region))
        q.keys('home')
        q.wait('launcher',lambda p:p((640,207))==BLUE)
        capture(q,graphics+'-menu')
        q.keys('esc')
        line(q,'disks')
        output(q,'VirtIO Block',6)
        output(q,'APERTUM-VB13',5)
        output(q,'Active AFS3',3)
        capture(q,graphics+'-disk')
        line(q,'write graphics alive')
        output(q,'OK')
        q.request('quit')
    with guest(folder,'virtio',disk,graphics=graphics) as q:
        desktop(q)
        line(q,'cat graphics')
        output(q,'alive')
        q.request('quit')
    print(f'PASS {graphics} scanout, damage at cursor, launcher, VirtIO Block and restart')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('model',nargs='?',choices=['gpu','virtio','all'],default='all')
    args=parser.parse_args()
    for model in (['gpu','virtio'] if args.model=='all' else [args.model]):
        with tempfile.TemporaryDirectory() as work:
            test(Path(work),model)

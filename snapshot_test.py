"""Check read-only APC1 pages and their reported resident size in a real GUI."""
import mmap
from pathlib import Path
import shutil
import struct
import tempfile

from account_test import output
from inbox import stage
from native_apps_test import row
from ssd_test import capture, desktop, guest, line


def verify_usage(q,pages):
    q.keys('meta_l-r')
    line(q,'monitor')
    row(q,'100',1,2)
    # Private page tables, exchange, arguments, initial stack, APN text and
    # constants, 5 pages touched by the row index, current file snapshot.
    code,constants=struct.unpack_from('<II',Path('journal.apn').read_bytes(),4)
    image_pages=(code+4095)//4096+(constants+4095)//4096
    kib=(14+image_pages+5+pages)*4
    output(q,str(kib),left=266+64+9*31,bottom=196+48+24*2)
    capture(q,'snapshot'+str(pages))
    q.keys('ctrl-w')
    return kib


def run(folder):
    disk=folder/'session.raw'
    shutil.copyfile('reference.raw',disk)
    book=folder/'book.txt'
    book.write_bytes(b'First\n'+b'\n'*(131071-10)+b'Last')
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[book])
    with guest(folder,'ahci',disk,cores=2) as q:
        desktop(q)
        q.key_delay=.26
        q.keys(*'cp inbox','slash',*'book','dot',*'txt doc','ret')
        output(q,'OK')
        line(q,'read doc')
        row(q,'First',0,1)
        q.keys('end')
        row(q,'Last',0,8)
        before=verify_usage(q,32)
        q.keys('f4')
        line(q,'write doc short')
        output(q,'OK')
        q.keys('alt-tab')
        row(q,'Last',0,8)
        q.keys('ret')
        row(q,'short',0,1)
        after=verify_usage(q,1)
        assert before-after==124
        q.keys('ctrl-w','f4')
        line(q,'mem')
        output(q,'Lazy pages     0',5)
        line(q,'runtime')
        output(q,'Faults      0')
        q.request('quit')
    print(f'PASS 131071 bytes, old snapshot until Enter, {before} to {after} KiB, clean exit')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        run(Path(work))

"""Cross-runtime IPC on a private disk, including revocation after exit."""
import mmap
from pathlib import Path
import shutil
import tempfile

from account_test import output
from inbox import stage
from desktop_test import click
from native_apps_test import row
from sdk import pack
from ssd_test import capture, desktop, guest, line


def setup(folder):
    disk=folder/'mixed.raw'
    shutil.copyfile('reference.raw',disk)
    code=[['set',0,0,0,100],['set',1,0,0,937],['send',2,0,1],['number',0,2],
          'receive',['recv',3,4],['jz',3,0,0,'receive'],['number',1,3],['number',2,4],
          'idle',['sleep',0,0,0,100],['jump',0,0,0,'idle']]
    package=folder/'ping.ospkg'
    package.write_bytes(pack(dict(id='ping',name='Ping',author='Apertum',version='1',
                                  description='APC1 round trip',code=code)))
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[package])
    return disk


def check(q):
    desktop(q)
    q.key_delay=.24
    line(q,'pkg install ping')
    output(q,'Installed')
    line(q,'top')
    row(q,'100',0,2)
    q.keys('f4')
    line(q,'run ping')
    output(q,'1',left=266,bottom=214)
    output(q,'100',left=266,bottom=257)
    output(q,'937',left=266,bottom=300)
    capture(q,'echo-a1')
    q.keys('ctrl-w')
    click(q,330,259)
    output(q,'IPC  PID 101    937    Echo OK',left=266,bottom=436,threshold=160)
    capture(q,'echo-native')
    q.keys('ctrl-w','f4')
    line(q,'ps')
    output(q,'PID STATE NAME')
    line(q,'journal')
    row(q,'> ',0,9)
    q.keys('f4')
    line(q,'run ping')
    output(q,'0',left=266,bottom=214)
    q.keys('ctrl-w','f4')
    line(q,'runtime')
    output(q,'Faults      0')
    print('PASS A1 to APC1 round trip, trusted PIDs, process exit and stale destination')
    q.request('quit')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        folder=Path(work)
        with guest(folder,'ahci',setup(folder),tablet=True) as q:
            check(q)

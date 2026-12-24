"""Check the real desktop, user tasks and reclamation on a multi-CPU VM."""
from pathlib import Path
import shutil
import sys
import tempfile

from account_test import output
from native_apps_test import row
from ssd_test import capture, desktop, guest, line


def test(folder,cores):
    disk=folder/'session.raw'
    shutil.copyfile('reference.raw',disk)
    with guest(folder,'ahci',disk,tablet=True,cores=cores) as q:
        desktop(q)
        q.key_delay=.26
        line(q,'cpu')
        output(q,f'CPL3 CPUs        {cores}',7)
        output(q,f'CPUs online      {cores}',2)
        output(q,'Failed starts/IPIs 0',1)
        output(q,'Completed AP jobs '+str(2*(cores-1)))
        capture(q,'cpu')
        line(q,'mem')
        output(q,'Lazy pages     0',5)
        output(q,'Memory check passed')
        for _ in range(3):
            line(q,'journal')
            row(q,'> ',0,9)
            q.keys('ctrl-w')
            line(q,'mem')
            output(q,'Lazy pages     0',5)
        line(q,'runtime')
        output(q,'Faults      0')
        line(q,'monitor')
        row(q,'103',0,2)
        capture(q,'processes')
        q.request('quit')
    print(f'PASS {cores} CPUs, worker count, three private heaps released and clean runtime')


if __name__=='__main__':
    for cores in map(int,sys.argv[1:] or (1,4)):
        with tempfile.TemporaryDirectory() as work:
            test(Path(work),cores)

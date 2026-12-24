"""Exercise four busy A1 processes in the production graphical scheduler."""
from pathlib import Path
import mmap
import shutil
import tempfile

from account_test import glyphs, output
from inbox import stage
from sdk import pack
from ssd_test import capture, desktop, guest, line


def positive(q, label, above):
    output(q,label,above)
    left=480+len(label)*9
    top=476-above*26
    def digit(p):
        return any(all((p((left+j%10,top+j//10))[0]<130)==(v>160)
                       for j,v in enumerate(glyphs[ord(c)])
                       if 1<=j%10<=8 and (v>160 or v==0)) for c in '123456789')
    q.wait('positive '+label,digit)


def run(folder):
    disk=folder/'session.raw'
    shutil.copyfile('reference.raw',disk)
    app=folder/'worker.ospkg'
    # All instances use address zero in their private A1 memory. A shared
    # mapping would replace the PID read back by one of the four windows.
    app.write_bytes(pack(dict(id='worker',name='Worker',version='1',
        author='Apertum',description='Concurrent private memory check',
        code=[['pid',1],['store',1,0],'loop',['load',2,0],
              ['number',0,2],['inc',3,0,0,1],['jump',0,0,0,'loop']])))
    with disk.open('r+b') as f,mmap.mmap(f.fileno(),0) as raw:
        stage(raw,[app])
    with guest(folder,'ahci',disk,cores=4) as q:
        desktop(q)
        q.key_delay=.25
        line(q,'pkg install worker')
        output(q,'Installed')
        for index in range(4):
            line(q,'run worker')
            output(q,str(index+100),left=266+58*index,bottom=214+52*index)
            if index!=3:
                q.keys('f4')
        for index in range(4):
            output(q,str(index+100),left=266+58*index,bottom=214+52*index)
        capture(q,'workers')
        q.keys('f4')
        line(q,'cpu')
        output(q,'CPL3 CPUs        4',7)
        positive(q,'AP A1 quanta     ',6)
        output(q,'AP timeouts      0',4)
        output(q,'Failed starts/IPIs 0',1)
        capture(q,'dispatch')
        line(q,'mem')
        output(q,'Lazy pages     4',5)
        line(q,'nice 102 4')
        output(q,'OK')
        line(q,'kill 101')
        output(q,'OK')
        line(q,'ps')
        for pid,at in [(100,2),(102,1),(103,0)]:
            output(q,f'{pid} READY Worker',at)
        line(q,'run worker')
        output(q,'104',left=324,bottom=266)
        q.keys('f4')
        for pid in (104,103,102,100):
            line(q,'kill '+str(pid))
            output(q,'OK')
        line(q,'mem')
        output(q,'Lazy pages     0',5)
        output(q,'Memory check passed')
        line(q,'isolation')
        output(q,'A1 faults  0')
        capture(q,'reclaimed')
        q.request('quit')
    print('PASS 4 busy A1 workers at CPL3, positive AP work, unique PIDs, replacement and reclamation')


if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        run(Path(work))

"""Inject faults only into throwaway copies of the reference SATA disk."""
from pathlib import Path
import shutil
import struct
import tempfile
import sys
import time
from qa_video import boot
from qa_desktop import expect, digest
from qa_install import read_file
from check_disk import verify


def change_byte(disk,offset):
    with disk.open('r+b') as f:
        f.seek(offset)
        b=f.read(1)
        if not b:
            raise ValueError('outside image')
        f.seek(offset)
        f.write(bytes([b[0]^0x80]))


def test(evidence):
    print('RAW SHA256', digest('reference.raw'))
    with tempfile.TemporaryDirectory() as td:
        disk=Path(td)/'sample.raw'
        shutil.copyfile('reference.raw',disk)
        with boot(disk,evidence/'prepare') as vm:
            vm.start(2)
            vm.key('f4')
            time.sleep(.8)
            vm.write('echo older > proof')
            g1=vm.written(disk,'proof',b'older\n','one')
            vm.write('echo newer > proof')
            g2=vm.written(disk,'proof',b'newer\n','two')
        expect(g2==g1+1,'adjacent AFS3 generations')
        headers=[(12288+4096+512*i)*512 for i in [0,1]]
        with disk.open('rb') as f:
            gens=[]
            for pos in headers:
                f.seek(pos+4)
                gens.append(struct.unpack('<I', f.read(4))[0])
        expect(sorted(gens)==[g1,g2],'two different generations on disk')
        change_byte(disk,headers[gens.index(g2)]+28)
        expect(read_file(disk,'proof')==(g1,b'older\n'),'external reader rejects broken latest CRC')
        with boot(disk,evidence/'recover') as vm:
            vm.start(2)
            vm.key('f4')
            time.sleep(.8)
            vm.write('cat proof > recovered')
            vm.written(disk,'recovered',b'older\n','read')
        verify(disk,require_afs3=True)
        expect(read_file(disk,'proof')[1]==b'older\n','fallback file kept after next sync')
        change_byte(disk,12288*512)
        before=digest(disk)
        with boot(disk,evidence/'unknown',unmounted=True) as vm:
            vm.start(2)
            vm.key('f4')
            time.sleep(.8)
            vm.write('echo skip > unmounted')
            vm.prompt('no writable volume','no-volume',15)
        expect(before==digest(disk),'missing marker refuses disk writes on power-off attempt')


if __name__=='__main__':
    test(Path(sys.argv[1] if len(sys.argv)>1 else 'qa-recovery'))

"""Test a clean installed QCOW2 copy in q35. Never write into the original image."""
import argparse
import json
from pathlib import Path
import shutil
import stat
import tempfile
import subprocess as sp
import time
from qa_desktop import CODE, VARS, Desktop, digest, expect
from qa_install import read_file
from check_disk import verify


def check(path, evidence):
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('Expected a regular clean QCOW2 image')
    image_hash = digest(path)
    print('QCOW2 SHA256',image_hash)
    evidence.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        root=Path(work)
        disk=root/'test.qcow2'
        shutil.copyfile(path,disk)
        desc=json.loads(sp.check_output(['qemu-img','info','-f','qcow2','--output=json',disk]))
        expect(not desc.get('backing-filename') and not desc.get('snapshots'),
               'independent QCOW2')
        expect(256<<20 <= desc['virtual-size'] <= 128<<30,'supported capacity')
        sp.run(['qemu-img','check','-f','qcow2',disk],check=True)
        for cycle in range(2):
            shutil.copyfile(VARS,root/'vars.fd')
            cmd=['qemu-system-x86_64','-machine','q35,accel=tcg','-cpu','max','-m','2048',
                 '-smp','2','-display','none','-vga','std','-nic','none','-qmp','stdio',
                 '-monitor','none','-serial','none','-boot','c',
                 '-drive',f'if=pflash,readonly=on,format=raw,file={CODE}',
                 '-drive',f'if=pflash,format=raw,file={root}/vars.fd',
                 '-drive',f'file={disk},format=qcow2,if=ide,index=0']
            with sp.Popen(cmd, stdin=sp.PIPE,stdout=sp.PIPE,text=True) as p:
                try:
                    src=evidence/str(cycle)
                    src.mkdir(exist_ok=True)
                    vm=Desktop(p,root,src)
                    vm.start(3 if cycle==0 else 1)
                    vm.key('f4')
                    time.sleep(.8)
                    if cycle==0:
                        vm.write('volume')
                        vm.prompt('AHCI','ahci',20)
                        vm.write('echo qcowdisk > storage')
                        vm.write('video 1600x900')
                        vm.prompt('StdVGA|Apertum VGA','video',20)
                    else:
                        expect((vm.W,vm.H)==(1600,900),'video preference on QCOW2')
                        vm.write('cat storage > checked')
                        vm.write('cat checked')
                        vm.prompt('qcowdisk','persistent',20)
                    vm.key('f9')
                    vm.key('4')
                    vm.key('ret')
                    expect(p.wait(timeout=20)==0,'clean shutdown')
                finally:
                    if p.poll() is None:
                        p.terminate()
                        p.wait(timeout=10)
        raw=root/'post-test.raw'
        sp.run(['qemu-img','check','-f','qcow2',disk],check=True)
        sp.run(['qemu-img','convert','-f','qcow2','-O','raw',disk,raw],check=True)
        verify(raw,require_afs3=True)
        for name in ['storage','checked']:
            item=read_file(raw,name)
            expect(item is not None and item[1]==b'qcowdisk\n',name+' CRC and bytes')
    expect(digest(path)==image_hash,'distribution image unchanged')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image',type=Path)
    parser.add_argument('--evidence',type=Path,default=Path('qa-qcow'))
    args=parser.parse_args()
    check(args.image,args.evidence)

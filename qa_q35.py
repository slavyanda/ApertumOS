"""Optional high-RAM Live profile with a disposable sparse SATA drive.
Only test on a filesystem that supports sparse files and with enough host RAM.
No physical devices or network are attached. Uses direct input to the emulated PS/2 mouse.
"""
from qa_desktop import *
ISO = 'ApertumOS-0.7.0.3-prev-Setup-x86_64.iso'
def profile(out):
    target=Path(out)
    target.mkdir(exist_ok=True,parents=True)
    if any(target.glob('*.png')):raise RuntimeError('Use a new screenshot directory')
    print("ISO SHA256",digest(ISO))
    with tempfile.TemporaryDirectory() as td:
        root=Path(td)
        disk=root/'blank.raw'
        with disk.open('xb') as f:
            f.truncate(128<<30)
        initial=disk.stat()
        if initial.st_blocks:raise RuntimeError('Expected a sparse image')
        shutil.copyfile(VARS,root/'vars.fd')
        cmd=['qemu-system-x86_64','-machine','q35,accel=tcg,memory-backend=guest','-object',f'memory-backend-file,id=guest,size=16448M,prealloc=off,share=on,mem-path={root}/ram','-cpu','max','-m','16448',
             '-smp','8,sockets=2,cores=4,threads=1','-vga','std','-display','none','-nic','none',
             '-qmp','stdio','-monitor','none','-serial','none',
             '-drive',f'if=pflash,readonly=on,format=raw,file={CODE}',
             '-drive',f'if=pflash,format=raw,file={root}/vars.fd',
             '-drive',f'file={disk},format=raw,if=ide,index=0',
             '-boot','d','-cdrom',ISO]
        with sp.Popen(cmd, stdin=sp.PIPE,stdout=sp.PIPE,text=True) as p:
            try:
                vm=Desktop(p,root,target)
                vm.prompt('Safe graphics|Boot diagnostics', 'boot')
                # Live only. Never invoke the installer from this test.
                vm.key('ret');vm.desktop()
                frame=vm.shot('desktop')
                w,h=frame.size
                vm.x=w*5//6;vm.y=h*2//3
                print('Auto',w,h)
                vm.click((w-560)//2+90+48*3,h-38)
                vm.write('mouse');vm.write('info')
                vm.prompt('PS/2: wheel|4-byte packets|PS/2: standard|PS/2:.*packets','info',timeout=10)
                vm.write('echo livedata > probe');vm.write('cat probe')
                vm.prompt('livedata[\\s\\S]+livedata','live',timeout=10)
                vm.key('f9');vm.key('4');vm.key('ret')
                expect(p.wait(timeout=12)==0,'power off')
            finally:
                if p.poll() is None:p.terminate();p.wait(timeout=8)
        expect(not disk.stat().st_blocks and disk.stat().st_mtime_ns==initial.st_mtime_ns,
               'q35 / 16448 MiB / 8 vCPU / 128 GiB SATA, Live left disk untouched')
if __name__=='__main__':profile(sys.argv[1] if len(sys.argv)>1 else 'qa-q35')

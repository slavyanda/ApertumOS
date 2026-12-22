"""Frame and input tests for the shipped EFI. Boot a new, writable copy only."""
import contextlib
import re
import shutil
import subprocess as sp
import sys
import tempfile
import time
from pathlib import Path
from qa_desktop import Desktop, CODE, VARS, ISO, digest, at, expect


@contextlib.contextmanager
def boot(disk, folder, model='VGA,vgamem_mb=16', *, unmounted=False):
    folder.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory() as work:
        root=Path(work)
        shutil.copyfile(VARS,root/'vars.fd')
        cmd=['qemu-system-x86_64','-machine','q35,accel=tcg','-cpu','max','-m','2048',
             '-smp','2','-display','none','-vga','none','-device',model,'-nic','none',
             '-qmp','stdio','-monitor','none','-serial','none',
             '-drive',f'if=pflash,readonly=on,format=raw,file={CODE}',
             '-drive',f'if=pflash,format=raw,file={root}/vars.fd']
        if disk is None:
            cmd+=['-boot','d','-cdrom',ISO]
        else:
            cmd+=['-boot','c','-drive',f'file={disk},format=raw,if=ide,index=0']
        with sp.Popen(cmd, stdin=sp.PIPE,stdout=sp.PIPE,text=True) as p:
            try:
                vm=Desktop(p,root,folder)
                yield vm
                vm.key('f9')
                vm.key('4')
                vm.key('ret')
                if unmounted:
                    # A failed sync intentionally blocks power off. Confirm the
                    # error dialog has Cancel but no affirmative button.
                    frame=vm.shot('blocked-power',1.4)
                    expect(frame.size==(1024,768) and at(frame,(536,548),'e7effb')
                           and at(frame,(310,430),'ffffff'),'sync failure stops power-off')
                    vm.run('quit')
                expect(p.wait(timeout=20)==0, 'test monitor exit' if unmounted else 'power off')
            finally:
                if p.poll() is None:
                    p.terminate()
                    p.wait(timeout=10)


def current(vm,name,expected,menu=False):
    end=time.monotonic()+15
    while time.monotonic()<end:
        im=vm.shot(delay=.26)
        w,h=im.size
        if im.size!=expected:continue
        if not at(im,(w//2-48,14),'74ecd1'):continue
        if menu and not at(im,(w//2-158,h//2+186),'2659bf'):continue
        break
    else:
        im.save(vm.evidence/('failed-'+name+'.png'))
        raise RuntimeError(f'{name} requested {expected} last {im.size}')
    vm.W,vm.H=w,h
    vm.x=min(vm.x,w-1)
    vm.y=min(vm.y,h-1)
    im.save(vm.evidence/(name+'.png'))
    print('PASS',name,w,h,flush=True)


def regs(vm):
    devices=vm.run('query-pci')[0]['devices']
    card=next(d for d in devices if d['id']['vendor']==0x1234 and d['id']['device']==0x1111)
    addr=next(r['address'] for r in card['regions'] if r['bar']==2)
    data=vm.run('human-monitor-command',**{'command-line':f'xp /11hx {addr+0x500:#x}'})
    raw=[int(i,16) for i in re.findall(r'0x[0-9a-fA-F]+',data)]
    expect(len(raw)==11 and raw[1:4]==[vm.W,vm.H,32] and raw[6]==vm.W and raw[4]==0xc1,
           f'DISPI readback {vm.W}x{vm.H} 32 bpp, stride {raw[6]}, {raw[10]//16} MiB VRAM')


def native(vm,disk):
    vm.start(3)
    regs(vm)
    vm.key('f5')
    vm.key('5')
    current(vm,'settings',(1280,720),True)
    # Choose every other preset in the window. All coordinates move with the window.
    for i,w,h in ((4,1600,900),(1,1024,768),(3,1280,800),(2,1280,720),(5,1920,1080)):
        vm.click(vm.W//2+70+210*(i%2),vm.H//2+100+45*(i//2))
        current(vm,'mode'+str(i),(w,h),True)
        regs(vm)
    vm.move(15,46)
    im=vm.shot('hotspot')
    expect(at(im,(15,46),'f3f6fc') and at(im,(17,55),'152c4b'),'pointer hotspot after mode changes')
    vm.click((vm.W-560)//2+90+48*3,vm.H-38)
    time.sleep(.8)
    vm.write('video')
    vm.prompt('Apertum VGA|StdVGA','native',15)
    vm.write('video 9999x9999')
    vm.prompt('Mode unavailable','refused',15)
    regs(vm)
    vm.write('video 1600x900')
    current(vm,'terminal-change',(1600,900))
    regs(vm)
    vm.write('echo displayproof > monitor')
    vm.written(disk,'monitor',b'displayproof\n','disk')


def run(folder):
    print('ISO SHA256',digest(ISO))
    print('RAW SHA256',digest('reference.raw'))
    with tempfile.TemporaryDirectory() as td:
        disk=Path(td)/'disposable.raw'
        shutil.copyfile('reference.raw',disk)
        with boot(disk,folder/'sata') as vm:
            native(vm,disk)
        with boot(disk,folder/'restored') as vm:
            vm.start(1)
            current(vm,'persistent-mode',(1600,900))
            regs(vm)
            vm.key('f4')
            time.sleep(.6)
            vm.write('cat monitor > checked')
            vm.written(disk,'checked',b'displayproof\n','restored-file')
        with boot(disk,folder/'safe') as vm:
            vm.start(4)
            current(vm,'safe',(1024,768))
            vm.key('f4')
            time.sleep(.6)
            vm.write('video')
            vm.prompt('UEFI GOP|firmware framebuffer','fallback',15)
            vm.write('video 1920x1080')
            vm.prompt('Mode unavailable','refused',15)
            current(vm,'unchanged',(1024,768))
    with boot(None,folder/'low','VGA,vgamem_mb=4') as vm:
        vm.start(3)
        regs(vm)
        vm.key('f4')
        time.sleep(.7)
        vm.write('video 1920x1080')
        vm.prompt('Mode unavailable','low-vram',15)
        regs(vm)
    with boot(None,folder/'virtio','virtio-vga') as vm:
        vm.start(1)
        vm.key('f4')
        time.sleep(.7)
        vm.write('video')
        vm.prompt('UEFI GOP|firmware framebuffer','fallback',15)
    print('PASS native, persisted mode, Safe, 4 MiB limit, alternative GOP')

if __name__=='__main__':
    run(Path(sys.argv[1] if len(sys.argv)>1 else 'qa-video'))

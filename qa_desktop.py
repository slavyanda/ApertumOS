"""Desktop smoke tests. Real PS/2 packets via QMP, assertions on the guest display."""
from qa_install import Machine, ISO, CODE, VARS, digest
from pathlib import Path
import tempfile, time, contextlib, subprocess as sp, shutil, sys, os
from PIL import Image, ImageChops
class Desktop(Machine):
    def hmp(self, command):
        result=self.run("human-monitor-command", **{"command-line":command})
        if result: raise RuntimeError(result)
    def shot(self,tag='',delay=.42):
        time.sleep(delay)
        im=Image.open(self.grab()).convert('RGB')
        if tag: im.save(self.evidence/(tag+".png"))
        return im
    def move(self,x,y):
        while (self.x,self.y)!=(x,y):
            dx,dy=(min(92,max(-92,v)) for v in (x-self.x,y-self.y))
            self.hmp(f'mouse_move {dx} {dy}')
            time.sleep(.095)
            self.x+=dx
            self.y+=dy
        time.sleep(.16)
    def btn(self,b):
        self.hmp('mouse_button '+str(b));time.sleep(.16)
    def click(self,x,y,b=1):
        self.move(x,y);self.btn(b);self.btn(0);time.sleep(.2)
    def wheel(self,n):
        name='wheel-down' if n>0 else 'wheel-up'
        for _ in range(abs(n)):
            self.run('input-send-event',events=[{'type':'btn','data':{'button':name,'down':down}} for down in (True,False)])
            time.sleep(.16)
    def write(self,text,execute=True):
        keys={' ':'spc','>':'shift-dot','|':'shift-backslash','-':'minus','/':'slash','<':'shift-comma','.':'dot','~':'shift-grave_accent','"':'shift-apostrophe'}
        for ch in text:
            self.hmp('sendkey '+('shift-'+ch.lower() if ch.isupper() else keys.get(ch,ch))+' 26')
            time.sleep(.09)
        if execute:self.key('ret')
    def start(self,mode):
        self.prompt('Safe graphics|Boot diagnostics', 'boot')
        self.key(str(mode));self.key('ret');self.desktop()
        im=self.shot('desktop');self.W,self.H=im.size
        self.x=self.W*5//6;self.y=self.H*2//3
        print('Desktop',im.size,flush=True)
@contextlib.contextmanager
def runDesktop(folder,mode=2,board='q35',mem=2048,smp=2):
    target=Path(folder)
    target.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as td:
        root=Path(td)
        shutil.copyfile(VARS,root/'vars.fd')
        cmd=['qemu-system-x86_64','-machine',board,'-cpu','max','-m',str(mem),'-smp',str(smp),
             '-display','none','-vga','std','-nic','none','-qmp','stdio','-monitor','none','-serial','none',
             '-drive',f'if=pflash,readonly=on,format=raw,file={CODE}',
             '-drive',f'if=pflash,format=raw,file={root}/vars.fd','-boot','d','-cdrom',ISO]
        print('ISO SHA256', digest(ISO),flush=True)
        with sp.Popen(cmd, stdin=sp.PIPE,stdout=sp.PIPE,text=True) as p:
            try:
                vm=Desktop(p,root,target)
                vm.start(mode)
                yield vm
            finally:
                p.terminate();p.wait(timeout=8)

def expect(ok,label):
    if not ok: raise AssertionError(label)
    print("PASS",label,flush=True)

def at(im,pos,color):
    return im.getpixel(pos)==tuple(bytes.fromhex(color))

def check(vm):
    w,h=vm.W,vm.H
    x=(w-800)//2;y=(h-420)//2-12
    u=x+188;v=y+66
    left=(w-560)//2
    def chosen(im,row):return at(im,(u+2,v+64+row*35),'2659bf')
    def edge(im,x,y):return at(im,(x+12,y+17),'4079df')
    def click(x,y):vm.click(x,y)
    def mark(tag):return vm.shot(tag)
    def settled(tag,predicate,timeout=4):
        # On heavily loaded hosts, window animation may still be in progress.
        stop=time.monotonic()+timeout
        while True:
            frame=vm.shot(delay=.15)
            if predicate(frame) or time.monotonic()>=stop:
                frame.save(vm.evidence/(tag+'.png'))
                return frame
    expect(chosen(vm.shot(),0),'home folder and first row selected')
    vm.move(15,46)
    im=mark('pointer')
    expect(at(im,(15,46),'f3f6fc') and at(im,(17,55),'152c4b'),'pointer hotspot and tracking')
    vm.move(u+132,v+66)
    vm.wheel(1)
    expect(chosen(mark('wheel-down'),1),'wheel down')
    vm.wheel(-1)
    expect(chosen(mark('wheel-up'),0),'wheel up')
    vm.click(u+130,v+64,2)
    im=mark('properties')
    expect(at(im,(u+250,v+65),'f3f6fc'),'right-click properties')
    vm.key('esc')
    vm.move(x+220,y+18)
    vm.btn(1);vm.move(x+160,y-32);vm.btn(0)
    x-=60;y-=50
    expect(edge(mark('drag'),x,y),'title drag and release')
    vm.move(x+790,y+410);vm.btn(1);vm.move(x+850,y+465);vm.btn(0)
    im=mark('resize')
    expect(at(im,(x+840,y+390),'ffffff') and at(im,(x+620,y+460),'ffffff'),'resize by 60x55')
    click(x+860-63,y+22)
    expect(edge(mark('maximize'),0,40),'maximize')
    click(w-63,62)
    expect(edge(mark('restore'),x,y),'restore')
    click(x+860-105,y+22)
    expect(not edge(mark('hide'),x,y),'minimize')
    click(left+138,h-38)
    expect(edge(mark('dock'),x,y),'dock restore')
    click(x+860-21,y+22)
    expect(not edge(mark('close'),x,y),'window close')
    click(left+138,h-38)
    x+=60;y+=50
    expect(edge(mark('reopen'),x,y),'reopen at default size')
    click(x+62,y+66+61)
    im=mark('documents')
    expect(not chosen(im,0) and at(im,(x+35,v+62),'2659bf'),'Documents from sidebar')
    click(u+296,v+18)
    tx=(w-1024)//2+288;ty=(h-768)//2+216
    def terminal(im):return at(im,(tx+500,ty+100),'112039')
    expect(terminal(mark('terminal')),'open terminal from Files')
    vm.write('pwd')
    vm.write('echo mouse > proof.txt')
    vm.write('cat proof.txt')
    vm.move(w-80,h-110)
    mark('bridge')
    click(x+76,v+20)
    expect(chosen(mark('oneclick'),0),'one click in inactive window returns home')
    click(x+66,v+60)
    im=mark('proof-file')
    expect(chosen(im,0),'file from terminal visible in Documents')
    click(u+156,v+62)
    nx=(w-1024)//2+256;ny=(h-768)//2+188
    expect(at(mark('editor'),(nx+12,ny+20),'aab8ff'),'open text in editor')
    click(nx+28,ny+110);vm.write('x',False)
    vm.key('f4');vm.write('cat proof.txt')
    vm.prompt('xmouse','edited',timeout=6)
    expect(True,'insertion at pointer position, editor to shell')
    vm.write('cd ~');vm.write('cat not',False);vm.key('tab');vm.key('ret')
    vm.write('cat notes.txt | sort | uniq -c')
    vm.write('cat /proc/version')
    vm.move(w-80,h-110)
    before=mark('unix')
    vm.move(tx+410,ty+214);vm.wheel(-1)
    after=mark('scroll')
    tm=(tx+30,ty+63,tx+300,ty+300)
    expect(ImageChops.difference(before.crop(tm),after.crop(tm)).getbbox() is not None,'terminal scrollback')
    vm.wheel(1);vm.key('ctrl-l')
    vm.write('echo draft',False);vm.key('up');vm.key('down');vm.key('ret')
    vm.write('echo abcd',False);vm.key('left');vm.key('left');vm.key('delete');vm.write('z')
    vm.prompt('abzd','editing',timeout=6)
    expect(True,'keyboard editing and command execution')
    click(w//2,18)
    expect(at(mark('workspace-2'),(w//2-10,15),'74ecd1'),'workspace 2')
    click(w//2-40,18)
    expect(terminal(mark('workspace-1')),'workspace 1 restored')
    click(left+29,h-41)
    vm.key('f7');vm.write('mouse',False)
    mark('search')
    vm.key('ret')
    sx=(w-1024)//2+320; sy=(h-768)//2+244
    im=settled('mouse',lambda frame: at(frame,(sx+34,sy+66+72+44*3+12),'2659bf'))
    expect(at(im,(sx+34,sy+66+72+44*3+12),'2659bf'),'launcher search goes to mouse settings')
    for num in range(1,5):
        click(sx+74,sy+66+88+44*(num-1))
        im=mark(f'settings-{num}')
        expect(at(im,(sx+34,sy+66+72+44*(num-1)+12),'2659bf'),f'settings page {num}')
    vm.key('f8');mark('tasks');vm.key('esc')
    click(w-27,18);im=mark('power')
    vm.key('esc')
    expect(ImageChops.difference(im,vm.shot()).getbbox() is not None,'power dialog, cancel')
    vm.key('f10');vm.write('short');mark('short')
    for _ in range(5):vm.key('backspace')
    for phase in ('repeat','locked','wrong','unlocked'):
        vm.write('false123' if phase=='wrong' else 'trial239')
        im=vm.shot(phase,1.9)
        expect(at(im,(w//2-250,h//2-25),'e7effb')==(phase!='unlocked'),'session '+phase)
    vm.key('f9');vm.key('4');vm.key('ret')
    expect(vm.p.wait(timeout=12)==0,'guest power off')

if __name__=='__main__':
    with runDesktop(sys.argv[1] if len(sys.argv)>1 else 'qa-desktop',3,smp=8) as vm:
        check(vm)

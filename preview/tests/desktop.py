"""Check the real installed QCOW2 using a temporary copy, standard q35 USB."""
from boot import *
def verify():
 target=Path('ApertumOS-0.7.9-SATA.qcow2')
 before=digest(target)
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);d=t/'copy.qcow2';out=Path('qa');out.mkdir(exist_ok=True)
  d.write_bytes(target.read_bytes())
  with boot(t,out,d,False,'q35') as vm:
   time.sleep(11)
   print(vm.run('query-mice'))
   vm.snapshot('desktop')
   def move(x,y):
    vm.run('input-send-event',events=[{'type':'abs','data':{'axis':a,'value':round(v*32767/n)}} for a,v,n in [('x',x,1279),('y',y,799)]])
    time.sleep(.28)
   def btn(v):
    vm.run('input-send-event',events=[{'type':'btn','data':{'button':'left','down':v}}])
    time.sleep(.12)
   def click(x,y):move(x,y);btn(True);btn(False)
   def check(tag,condition):
    time.sleep(.3);vm.snapshot(tag)
    with Image.open(out/(tag+'.png')) as im:assert condition(im),tag
    print('PASS',tag)
   move(494,340)
   btn(True);btn(False);btn(True);btn(False)
   check('open-folder',lambda im:im.getpixel((478,327))==(255,255,255))
   click(318,277)
   check('home',lambda im:im.getpixel((478,327))==(67,170,243))
   click(320,433)
   vm.snapshot('packages')
   vm.key('ret');vm.key('ret');vm.key('ret');time.sleep(1)
   check('counter',lambda im:im.getpixel((260,123))==(252,99,93))
   vm.key('f8');time.sleep(.6);vm.snapshot('tasks');vm.key('esc')
   vm.key('f5');time.sleep(.7);vm.snapshot('settings')
   vm.key('f9');vm.key('4');vm.key('ret');vm.p.wait(timeout=20)
  assert digest(target)==before
if __name__=='__main__':verify()

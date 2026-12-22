import os,time,subprocess as sp
from PIL import Image
from pathlib import Path
import tempfile
with tempfile.TemporaryDirectory() as d:
 cmd=['qemu-system-x86_64','-machine','q35','-smp','8','-m','2048','-vga','std','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-cdrom','ApertumOS-0.7.1-Live-x86_64.iso','-boot','d']
 for k in ('BIOS','QDIR'):
  if os.getenv(k):cmd.extend(['-L',os.environ[k]])
 vm=sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.DEVNULL,text=True)
 def send(s):
  print(s,file=vm.stdin,flush=True)
  time.sleep(.65)
 try:
  time.sleep(8)
  px,py=1066,533
  for tag,x,y in [('documents',534,310),('root',534,265),('start',110,765),('settings',240,365),('again',110,765),('power',370,675)]:
   while (x,y)!=(px,py):
    dx,dy=[min(95,max(-95,z)) for z in (x-px,y-py)]
    print(f'mouse_move {dx} {dy}',file=vm.stdin,flush=True)
    time.sleep(.16)
    px+=dx
    py+=dy
   time.sleep(.5)
   send('mouse_button 1')
   send('mouse_button 0')
   send('screendump '+d+'/screen.ppm')
   im=Image.open(d+'/screen.ppm')
   im.save(tag+'.png')
   im.thumbnail((480,360))
   im.save(d+'/small.png')
   print(tag,flush=True)
 finally:
  vm.terminate()
  vm.wait()

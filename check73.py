import os,time,subprocess as sp
from PIL import Image
from pathlib import Path
import tempfile
with tempfile.TemporaryDirectory() as d:
 cmd=['qemu-system-x86_64','-machine','q35','-cpu','max','-smp','2','-m','2048','-vga','std','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-cdrom','ApertumOS-0.7.4-Live-x86_64.iso','-boot','d']
 for k in ('BIOS','QDIR'):
  if os.getenv(k):cmd.extend(['-L',os.environ[k]])
 vm=sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.DEVNULL,text=True)
 def send(s):
  print(s,file=vm.stdin,flush=True)
  time.sleep(.36)
 try:
  time.sleep(8)
  for tag,keys in [('searchfile',['home','f7','w','e','l']),('opened',['ret']),('snap',['meta_l-left','f5','meta_l-right','d']),('desk',['ctrl-alt-right','f6']),('returned',['ctrl-alt-left']),('first',['f10']+list('testpass')+['ret']),('locked',list('testpass')+['ret']),('wrong',list('badpassx')+['ret']),('unlocked',list('testpass')+['ret'])]:
   for k in keys:send('sendkey '+k)
   time.sleep(2 if tag in ('first','locked','wrong','unlocked') else .5)
   send('screendump '+d+'/screen.ppm')
   im=Image.open(d+'/screen.ppm')
   im.save(tag+'.png')
   im.thumbnail((480,360))
   im.save(d+'/small.png')
   print(tag,flush=True)
 finally:
  vm.terminate()
  vm.wait()

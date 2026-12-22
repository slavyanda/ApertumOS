import os,time,subprocess as sp
from PIL import Image
from pathlib import Path
import tempfile
with tempfile.TemporaryDirectory() as d:
 cmd=['qemu-system-x86_64','-machine','q35','-smp','8','-m','2048','-vga','std','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-cdrom','ApertumOS-0.7.7.1-Setup-x86_64.iso','-boot','d']
 for k in ('BIOS','QDIR'):
  if os.getenv(k):cmd.extend(['-L',os.environ[k]])
 vm=sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.DEVNULL,text=True)
 def send(s):
  print(s,file=vm.stdin,flush=True)
  time.sleep(.65)
 try:
  time.sleep(8)
  send('sendkey 2')
  send('sendkey ret')
  time.sleep(5)
  send('sendkey f5')
  time.sleep(3)
  for n in range(1,5):
   send('sendkey '+str(n))
   time.sleep(2)
   send('screendump '+d+'/screen.ppm')
   im=Image.open(d+'/screen.ppm')
   im.save('settings-'+str(n)+'.png')
   print('page',n,flush=True)

 finally:
  vm.terminate()
  vm.wait()

import os,time,subprocess as sp
from PIL import Image
from pathlib import Path
import tempfile
with tempfile.TemporaryDirectory() as d:
 cmd=['qemu-system-x86_64','-machine','q35','-smp','8','-m','2048','-vga','std','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-cdrom','ApertumOS-0.7.4-Live-x86_64.iso','-boot','d']
 for k in ('BIOS','QDIR'):
  if os.getenv(k):cmd.extend(['-L',os.environ[k]])
 cmd+=['-audiodev','wav,id=snd,path=test.wav','-device','AC97,audiodev=snd']
 vm=sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.DEVNULL,text=True)
 def send(s):
  print(s,file=vm.stdin,flush=True)
  time.sleep(.65)
 try:
  time.sleep(8)
  for tag,keys in [('audio',['f5','s']),('quieter',['minus'])]:
   for k in keys:send('sendkey '+k)
   send('screendump '+d+'/screen.ppm')
   im=Image.open(d+'/screen.ppm')
   im.save(tag+'.png')
   im.thumbnail((480,360))
   im.save(d+'/small.png')
   print(tag,flush=True)
 finally:
  vm.terminate()
  vm.wait()

import wave,array
with wave.open('test.wav') as f:
 data=array.array('h',f.readframes(f.getnframes()))
 print(f.getparams(),max(data),min(data))
 assert max(data)>500

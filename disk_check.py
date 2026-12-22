import os,subprocess,time,tempfile,shutil
from pathlib import Path
with tempfile.TemporaryDirectory() as td:
 d=Path(td)/'sample.raw'
 shutil.copyfile('Horizon.raw',d)
 for phase in ('write','read'):
  cmd=['qemu-system-x86_64','-machine','pc','-cpu','max','-m','1536','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-drive',f'file={d},format=raw,if=ide,index=0']
  for k in ('BIOS','QDIR'):
   if os.getenv(k):cmd.extend(['-L',os.environ[k]])
  vm=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.DEVNULL,text=True)
  def send(s):
   print(s,file=vm.stdin,flush=True)
   time.sleep(.19)
  try:
   time.sleep(10)
   send('sendkey f4');time.sleep(1)
   for ch in ('write proof aperture' if phase=='write' else 'open proof'):
    send('sendkey '+('spc' if ch==' ' else ch))
   send('sendkey ret');time.sleep(2)
   send('screendump disk-'+phase+'.ppm');time.sleep(.8)
  finally:
   vm.terminate();vm.wait()
  assert b'aperture' in d.read_bytes()

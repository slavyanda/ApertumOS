import filecmp, os, subprocess, time, tempfile
from hashlib import file_digest
from PIL import Image
from pathlib import Path
with tempfile.TemporaryDirectory() as td:
 d=Path(td)/'sample.raw'
 with d.open('xb') as f:f.truncate(256*1024**2)
 def digest():
  with d.open('rb') as f:return file_digest(f,'sha256').digest()
 for phase in ('install','write','read','reject'):
  if phase=='reject':before=digest()
  cmd=['qemu-system-x86_64','-machine','pc','-cpu','max','-m','1536','-display','none','-net','none','-monitor','stdio','-drive','if=pflash,readonly=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_CODE_4M.fd','-drive','if=pflash,snapshot=on,format=raw,file='+os.getenv('OVMF','/usr/share/OVMF')+'/OVMF_VARS_4M.fd','-drive',f'file={d},format=raw,if=ide,index=0']
  for k in ('BIOS','QDIR'):
   if os.getenv(k):cmd.extend(['-L',os.environ[k]])
  if phase in ('install','reject'):cmd+=['-boot','d','-cdrom','ApertumOS-0.7.7.1-Setup-x86_64.iso']
  vm=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.DEVNULL,text=True)
  def send(s):
   print(s,file=vm.stdin,flush=True)
   time.sleep(.19)
  try:
   time.sleep(10)
   if phase in ('install','reject'):
    send('screendump menu74.ppm')
    send('sendkey i')
    # Wait for the third console row (prompt or refusal). Full IDE scans
    # can take more than a minute under emulation on a busy host.
    frame=Path(td)/'console.ppm'
    deadline=time.monotonic()+180
    while True:
     time.sleep(1)
     send('screendump '+str(frame))
     try:
      with Image.open(frame) as im:
       if (im.size==(1280,800) and im.getpixel((40,40))==(0,0,0)
           and im.crop((240,144,790,160)).getbbox()):
        im.save(phase+'.ppm')
        break
     except OSError:pass
     if time.monotonic()>deadline:raise TimeoutError(phase)
    if phase=='reject':
     assert before==digest()
     print('PASS occupied IDE disk unchanged')
     break
    for ch in 'install':send('sendkey shift-'+ch)
    send('sendkey ret')
    deadline=time.monotonic()+60
    while not filecmp.cmp(d,'reference.raw',shallow=False):
     if time.monotonic()>deadline:raise TimeoutError('IDE image mismatch')
     time.sleep(1)
    time.sleep(1)
    send('screendump verified.ppm')
    print('RAW MATCH',flush=True)
    send('sendkey ret');vm.wait(timeout=8)
    continue
   send('sendkey f4');time.sleep(1)
   for ch in ('write proof aperture' if phase=='write' else 'open proof'):
    send('sendkey '+('spc' if ch==' ' else ch))
   send('sendkey ret');time.sleep(5)
   send('screendump disk-'+phase+'.ppm');time.sleep(.8)
  finally:
   vm.terminate();vm.wait()
  assert b'aperture' in d.read_bytes()

from pathlib import Path
import build_tls
build_tls.prepare()
import struct, subprocess, sys, ziglang
from PIL import Image,ImageFont,ImageDraw
z=str(build_tls.zig)
live='--live' in sys.argv
if live: sys.argv.remove('--live')
with open('font.h','w') as f:
 for scale in (1,2,3):
  font=ImageFont.truetype(sys.argv[1] if len(sys.argv)>1 else 'DejaVuSansMono.ttf',15*scale,layout_engine=ImageFont.Layout.BASIC)
  print(f'static const unsigned char glyph{scale}[322][{180*scale*scale}]={{',file=f)
  for i in range(322):
   im=Image.new('L',(10*scale,18*scale))
   ImageDraw.Draw(im).text((0,0),chr(1025 if i==320 else i if i<256 else i+784),fill=255,font=font)
   print('{'+','.join(map(str,im.tobytes()))+'},',file=f)
  print('};',file=f)
def run(*a): subprocess.run([z,*a],check=True)
run('cc',*(['-DAPERTUM_LIVE'] if live else []),'-target','x86_64-windows-gnu','-I.tls/bearssl-0.6/inc','-ffreestanding','-fno-stack-protector','-mno-red-zone','-fno-builtin','-O2','-c','kernel.c','-o','k.obj')
run('lld-link','/entry:boot','/subsystem:efi_application','/nodefaultlib','/out:BOOTX64.EFI','k.obj','.tls/bearssl.lib')
app=Path('BOOTX64.EFI').read_bytes()
# FAT16, 2 FATs, 32 root sectors
b=bytearray(8192*512)
def put(o,fmt,*args): struct.pack_into('<'+fmt,b,o,*args)
put(0,'3s8sHBHBHHBHHHII3BI11s8s',b'\xeb\x3c\x90',b'APERTUM ',512,1,1,2,512,8192,248,32,32,64,0,0,128,0,41,1234,b'APERTUM    ',b'FAT16   ')
put(510,'H',0xaa55)
n=(len(app)+511)//512
assert n<8000
for off in (512,33*512): put(off,'H'*(4+n),65528,65535,65535,65535,*range(5,4+n),65535)
def entry(sec,i,name,c,size=0):put(sec*512+i*32,'11sB14xHI',name,32 if size else 16,c,size)
entry(65,0,b'EFI        ',2)
for sec in [97,98]:
 entry(sec,0,b'.          ',sec-95)
 entry(sec,1,b'..         ',0 if sec==97 else 2)
entry(97,2,b'BOOT       ',3)
entry(98,2,b'BOOTX64 EFI',4,len(app))
b[99*512:99*512+len(app)]=app
Path('esp.img').write_bytes(b)
print("Installed EFI bytes",len(app))

if live:
 import tempfile,shutil
 with tempfile.TemporaryDirectory() as root:
  shutil.copyfile('esp.img',Path(root)/'efi.img')
  subprocess.run(['xorriso','-as','mkisofs','-V','APERTUM_LIVE','-e','efi.img','-no-emul-boot','-o','ApertumOS-0.7.1-Live-x86_64.iso',root],check=True)

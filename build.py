from pathlib import Path
from hashlib import sha256
import build_tls
build_tls.prepare()
import struct, subprocess, sys, ziglang
from PIL import Image,ImageFont,ImageDraw
z=str(build_tls.zig)
setup='--setup' in sys.argv
if setup:
 sys.argv.remove('--setup')
 subprocess.run([sys.executable,'build.py',*sys.argv[1:]],check=True)
 import disk
 raw=disk.upgrade(disk.format_disk(),Path('esp.img').read_bytes())
 target=Path('reference.raw.tmp')
 target.write_bytes(raw)
 target.replace('reference.raw')
 chunks=[]
 for i in range(0,len(raw),65536):
  block=raw[i:i+65536]
  if any(block):chunks.append(struct.pack('<I',i//512)+block)
 payload=b''.join(chunks)
live=setup or '--live' in sys.argv
if live and not setup:
 sys.argv.remove('--live')
 subprocess.run([sys.executable,'build.py',*sys.argv[1:]],check=True)
 payload=Path('BOOTX64.EFI').read_bytes()
if live:
 Path('payload.bin').write_bytes(payload)
 # Zig caches the assembly source; include the digest of the .incbin input.
 Path('payload.s').write_text(f'# payload {sha256(payload).hexdigest()}\n.section .rdata,"dr"\n.globl payload\npayload:\n.incbin "payload.bin"\n')
with open('font.h','w') as f:
 for scale in (1,2,3):
  font=ImageFont.truetype(sys.argv[1] if len(sys.argv)>1 else 'DejaVuSansMono.ttf',15*scale,layout_engine=ImageFont.Layout.BASIC)
  print(f'static const unsigned char glyph{scale}[322][{180*scale*scale}]={{',file=f)
  for i in range(322):
   im=Image.new('L',(10*scale,18*scale))
   ImageDraw.Draw(im).text((0,0),chr(1025 if i==320 else i if i<256 else i+784),fill=255,font=font)
   print('{'+','.join(map(str,im.tobytes()))+'},',file=f)
  print('};',file=f)
 from pc.build.ui_font import add_ui_font
 add_ui_font(f, sys.argv[1] if len(sys.argv)>1 else 'DejaVuSansMono.ttf')
def run(*a): subprocess.run([z,*a],check=True)
subprocess.run([sys.executable,'build_user.py'],check=True)
flags=[f'-DA1_USER_HASH={sha256(Path("a1_user.bin").read_bytes()).hexdigest()}']
# The kernel is a single translation unit. Include all the private headers
# in the compiler key, including generated glyphs. This also covers a Zig
# cache entry populated while a previously unseen header was being edited.
inputs=sha256()
for path in [Path('kernel.c'),*sorted(Path().glob('*.h'))]:
 inputs.update(path.name.encode()+b'\0')
 inputs.update(sha256(path.read_bytes()).digest())
flags.append('-DAPERTUM_INPUTS='+inputs.hexdigest())
programs=['web','journal','monitor','calc','finder','search','graph','talk','flow','editor']
subprocess.run([sys.executable,'build_native.py',*programs],check=True)
flags.append('-DNATIVE_HASH='+sha256(b''.join(Path(p+'.apn').read_bytes() for p in programs)).hexdigest())
if live:
 run('cc','-target','x86_64-windows-gnu','-c','payload.s','-o','payload.obj')
 flags.append('-DAPERTUM_LIVE')
 if setup: flags.extend(['-DAPERTUM_SETUP','-DCHUNKS='+str(len(chunks))])
 else: flags.extend(['-DAPERTUM_INSTALLER','-DSSD_BYTES='+str(len(payload))])
run('cc',*flags,'-target','x86_64-windows-gnu','-Icompat','-I.tls/bearssl-0.6/inc','-ffreestanding','-fno-stack-protector','-mno-red-zone','-fno-builtin','-O2','-c','kernel.c','-o','k.obj')
run('lld-link','/timestamp:0','/entry:boot','/subsystem:efi_application','/nodefaultlib','/out:BOOTX64.EFI','k.obj','.tls/bearssl.lib',*(['payload.obj'] if live else []))
app=Path('BOOTX64.EFI').read_bytes()
from gate_check import check_gate
check_gate(app)
from boot_media import efi_image
# esp.img always belongs to the installed loader. The optical installer
# has its own boot image and cannot overwrite the offline update source.
image=efi_image(app,optical=live)
if not live:
 Path('esp.img').write_bytes(image)
print("Optical EFI bytes" if live else "Installed EFI bytes",len(app))

if live:
 import pycdlib
 iso=pycdlib.PyCdlib()
 iso.new(vol_ident='APERTUM_LIVE',interchange_level=3,rock_ridge='1.09')
 import io
 iso.add_fp(io.BytesIO(image),len(image),iso_path='/EFI.IMG;1',rr_name='efi.img')
 iso.add_file('THIRD-PARTY-NOTICES.txt',iso_path='/NOTICES.TXT;1',rr_name='THIRD-PARTY-NOTICES.txt')
 iso.add_eltorito('/EFI.IMG;1', platform_id=0xef, efi=True, boot_load_size=len(image)//512)
 iso.write('ApertumOS-0.7.7.1-'+('Setup' if setup else 'Live')+'-x86_64.iso')
 iso.close()
 if not setup:
  from pc.build.fat32 import make_image
  entries = {'EFI/BOOT/BOOTX64.EFI': app,
             'README.TXT': b'ApertumOS Native 14 Live. RAM only. Press I at boot or F4 and type install for SSD setup.\r\n',
             'LICENSE.TXT': Path('LICENSE').read_bytes(),
             'NOTICES.TXT': Path('THIRD-PARTY-NOTICES.txt').read_bytes(),
             'BEARSSL.TXT': Path('BearSSL-LICENSE.txt').read_bytes(),
             'FONT.TXT': Path('FONT-LICENSE.txt').read_bytes()}
  Path('ApertumOS-Native14-USB.img').write_bytes(make_image(entries))

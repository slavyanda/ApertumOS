import os,subprocess as sp, concurrent.futures as cf, tarfile,hashlib
from pathlib import Path
lld=os.environ.get('LLD_LINK','lld-link')
tls=Path('.tls/bearssl-0.6')
archive=Path('.tls/bearssl.tar.gz')
if hashlib.sha256(archive.read_bytes()).hexdigest()!='6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14':
 raise RuntimeError('Bundled BearSSL archive failed verification')
if not tls.exists():
 with tarfile.open(archive) as t:t.extractall('.tls',filter='data')
Path('.tls/obj').mkdir(exist_ok=True)
def run(*a):sp.run(a,check=True)
flags="-ffreestanding -fno-stack-protector -mno-red-zone -fno-builtin -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_UNIX_TIME=0 -DBR_RDRAND=0 -DBR_AES_X86NI=0 -DBR_SSE2=0 -DBR_POWER8=0 -DBR_CLMUL=0".split()
def obj(p):
 dst=Path('.tls/obj')/('_'.join(p.relative_to(tls/'src').parts)+'.obj')
 if not dst.exists():
  run('clang','-target','x86_64-windows-gnu','-Oz','-mno-stack-arg-probe','-Iinc','-I'+str(tls/'src'),'-I'+str(tls/'inc'),*flags,'-c',p,'-o',dst)
 return dst
if not Path('.tls/bearssl.lib').exists():
 with cf.ThreadPoolExecutor(6) as pool:
  objs=list(pool.map(obj,sorted((tls/'src').rglob('*.c'))))
 run(lld,'/lib','/out:.tls/bearssl.lib',*objs)
 print(len(objs),'objects')
if not Path('font.h').exists():
 from PIL import Image, ImageFont, ImageDraw
 with open('font.h','w',encoding='ascii',newline='\n') as f:
  for scale in (1,2,3):
   font=ImageFont.truetype(os.environ.get('FONT','DejaVuSansMono.ttf'),15*scale,layout_engine=ImageFont.Layout.BASIC)
   print(f'static const unsigned char glyph{scale}[322][{180*scale*scale}]={{',file=f)
   for i in range(322):
    im=Image.new('L',(10*scale,18*scale))
    ImageDraw.Draw(im).text((0,0),chr(1025 if i==320 else i if i<256 else i+784),fill=255,font=font)
    print('{'+','.join(map(str,im.tobytes()))+'},',file=f)
   print('};',file=f)
  from ui_font import add_ui_font
  add_ui_font(f,os.environ.get('FONT','DejaVuSansMono.ttf'))
def compile_efi(name,defs,extra=[]):
 run('clang','-target','x86_64-windows-gnu','-Icompat','-I'+str(tls/'inc'),'-ffreestanding','-fno-stack-protector','-mno-red-zone','-fno-builtin','-mno-stack-arg-probe','-O2',*defs,'-c','kernel.c','-o',name+'.obj')
 run(lld,'/timestamp:0','/entry:boot','/subsystem:efi_application','/nodefaultlib','/out:'+name+'.EFI',name+'.obj','.tls/bearssl.lib',*extra)

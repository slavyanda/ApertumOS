"""Package PCSetup as a file-only MBR/FAT32 image for USB media."""
from pathlib import Path
from hashlib import sha256
from fat32 import make_image
from io import BytesIO
from zipfile import ZipFile,ZipInfo,ZIP_DEFLATED
out=Path('../outputs')
out.mkdir(exist_ok=True)
stem='ApertumOS-0.7.8-PC-'
def archive(entries):
    b=BytesIO()
    with ZipFile(b,'w') as z:
        for name,data in sorted(entries.items()):
            info=ZipInfo(name,(2026,12,22,12,0,0))
            info.external_attr=0o100644<<16
            z.writestr(info,data,compress_type=ZIP_DEFLATED,compresslevel=9)
    return b.getvalue()
content={}
for pat in ['*.h','kernel.c','*.txt','LICENSE','compile.py','pcbuild.py','pack.py','fat32.py','BUILD-PC.md','UPSTREAM.md','SDK.md','compat/**/*.h','inc/*.h','upstream/freebsd/*.c','.tls/bearssl.tar.gz']:
    for p in Path('.').glob(pat):
        if p.name not in {'bootui.h','setup.h','ac97.h','timer.h'}:
            content['build/'+p.as_posix()]=p.read_bytes()
for rel in ['testharness/test.c','testharness/pctest.c','testharness/expected.h','testharness/usbtest.py','input-test/test.c','usb-test/hid.c']:
    content[rel]=(Path('..')/rel).read_bytes()
readme=Path('PC-README.txt').read_text('utf8').replace('\n','\r\n').encode('utf-8-sig')
entries={'EFI/BOOT/BOOTX64.EFI':Path('PCSetup.EFI').read_bytes(),'README.TXT':readme,'SOURCE.ZIP':archive(content),
         'NOTICES.TXT':Path('THIRD-PARTY-NOTICES.txt').read_bytes(),'FONT.TXT':Path('FONT-LICENSE.txt').read_bytes(),
         'LICENSE.TXT':Path('LICENSE').read_bytes(),'BEARSSL.TXT':Path('BearSSL-LICENSE.txt').read_bytes()}
entries['SHA256.TXT']=''.join(sha256(d).hexdigest()+'  '+name+'\n' for name,d in entries.items()).encode('ascii')
(out/(stem+'FAT32.zip')).write_bytes(archive(entries))
image=make_image(entries)
(out/(stem+'USB-x64.img')).write_bytes(image)

image_name=stem+"USB-x64.img"
(out/(image_name+".zip")).write_bytes(archive({image_name:bytes(image), "README.TXT":readme,"SHA256.TXT":(sha256(image).hexdigest()+"  "+image_name+"\n").encode()}))
for f in sorted(out.glob(stem+'*')):
    print(sha256(f.read_bytes()).hexdigest(),f)

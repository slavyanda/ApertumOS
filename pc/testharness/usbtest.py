"""Read a local raw MBR-FAT32 or MBR-FAT16 USB image, pull EFI installer and test its code."""
import pathlib as pl,sys,struct,subprocess,hashlib
home=pl.Path(__file__).resolve().parent
img=pl.Path(sys.argv[1]);assert img.is_file()
buf=img.read_bytes()
def num(b,off,size=4):
    return int.from_bytes(b[off:off+size],'little')
assert buf[510:512]==b'\x55\xaa'
parts=[buf[i:i+16] for i in range(446,510,16) if buf[i+4] in (4,6,11,12,14,239)]
assert len(parts)==1
p=parts[0]
b=memoryview(buf)[512*num(p,8):512*(num(p,8)+num(p,12))]
assert len(b)==num(p,12)*512 and b[510:512]==b'\x55\xaa'
assert num(b,11,2)==512 and b[13]>0
sz=b[13]*512;reserved=num(b,14,2)*512;fatlen=(num(b,22,2) or num(b,36))*512
fat=b[reserved:reserved+fatlen]
for i in range(1,b[16]):
    assert b[reserved+i*fatlen:reserved+(i+1)*fatlen]==fat
root=reserved+fatlen*b[16]
data=root+((num(b,17,2)*32+511)//512)*512
clusters=(len(b)-data)//sz
assert clusters>=4085
bits=32 if clusters>=65525 else 16
def chain(c):
    seen=set()
    while c<(0xffffff8 if bits==32 else 0xfff8):
        assert 2<=c<clusters+2 and c not in seen
        seen.add(c)
        off=data+(c-2)*sz
        yield b[off:off+sz]
        c=num(fat,c*(bits//8),bits//8)&(0xfffffff if bits==32 else 0xffff)
def find(directory,name):
    for i in range(0,len(directory),32):
        e=directory[i:i+32]
        if e[:11]==name and (e[11]&15)!=15:
            c=num(e,26,2)+(num(e,20,2)<<16)
            blob=b''.join(chain(c))
            if e[11]&16:return blob
            size=num(e,28)
            assert len(blob)-sz<size<=len(blob)
            return blob[:size]
    raise AssertionError('Missing file '+str(name))
rootdir=b''.join(chain(num(b,44))) if bits==32 else b[root:data]
app=find(find(find(rootdir,b'EFI        '),b'BOOT       '),b'BOOTX64 EFI')
print('FAT%d, USB installer %d bytes, SHA256 %s'%(bits,len(app),hashlib.sha256(app).hexdigest()),flush=True)
target=home/'usb.efi'
if app==(home.parent/'build/PCSetup.EFI').read_bytes():
    cmd=[home/'pctest',target,home.parent/'build/PCSystem.EFI']
else:
    assert app==(home.parent/'build/BOOTX64.EFI').read_bytes()
    cmd=[home/'test',target,home.parent/'build/reference.raw']
target.write_bytes(app)
if sys.platform == 'darwin':
    cmd = ['arch','-x86_64',*cmd]
subprocess.run(cmd,check=True,cwd=home)

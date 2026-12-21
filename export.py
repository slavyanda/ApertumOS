"""Read the latest consistent AFS2 generation from an offline disk copy."""
from install import run,inspect
from disk import DATA
from pathlib import Path
import struct,zlib,sys,tempfile,zipfile,re
def snapshot(raw,which):
    start=(DATA+4096+64*which)*512
    index=bytearray(raw[start:start+33*512])
    magic,generation,_,_,_,_,_,crc=struct.unpack_from('<8I',index)
    struct.pack_into('<I',index,28,0)
    if magic!=0x32534641 or zlib.crc32(index)!=crc:return None
    entries={}
    for i in range(256):
        name,parent,kind,n,bank,check,_=struct.unpack_from('<40s6I',index,512+64*i)
        if not kind:continue
        if bank>1 or n>=65536:return None
        name=name.split(b'\0')[0].decode('ascii')
        if not re.fullmatch(r'[A-Za-z0-9._+-]{1,39}',name) or name in ('.','..'):name='item-'+str(i)
        offset=(DATA+4352+(2*i+bank)*128)*512
        data=raw[offset:offset+n]
        if kind!=2 and zlib.crc32(data)!=check:return None
        entries[i]=(name,parent,kind,data)
    result={}
    for i,(name,parent,kind,data) in entries.items():
        seen=set()
        while parent!=256:
            if parent in seen or parent not in entries:return None
            seen.add(parent)
            folder,parent,typ,_=entries[parent]
            if typ!=2:return None
            name=folder+'/'+name
        if kind==2:name+='/'
        if kind==4:name+='.ospkg'
        if name in result:raise ValueError("Name collision: "+name)
        result[name]=data
    return generation,result
def export(vm,path):
    cfg=inspect(vm)
    if cfg['VMState']!='poweroff':raise RuntimeError('Shut down VM first')
    with tempfile.TemporaryDirectory(dir='.') as tmp:
        img=Path(tmp).resolve()/'volume.raw'
        run('clonemedium','disk',cfg['IDE-0-0'],img,'--format','RAW')
        raw=img.read_bytes()
    generation,items=max(filter(None,[snapshot(raw,i) for i in range(2)]),key=lambda x:x[0])
    with zipfile.ZipFile(path,'x',zipfile.ZIP_DEFLATED) as z:
        for name,data in items.items():z.writestr(name,data)
    print('Exported generation',generation,'to',path)
if __name__=='__main__':export(*sys.argv[1:])

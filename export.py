"""Read the latest consistent AFS2 or AFS3 generation from an offline disk copy."""
from install import run,inspect
from disk import DATA
from pathlib import Path
import struct,zlib,sys,tempfile,zipfile,re
def snapshot(raw,which):
    modern=len(raw)==256*1024**2
    count,stride,sectors,width,store,span,magic_id=(
        (768,512,421,256,5120,256,0x33534641) if modern else
        (256,64,33,40,4352,128,0x32534641))
    start=(DATA+4096+stride*which)*512
    index=bytearray(raw[start:start+sectors*512])
    magic,generation,_,_,_,_,_,crc=struct.unpack_from('<8I',index)
    struct.pack_into('<I',index,28,0)
    if magic!=magic_id or zlib.crc32(index)!=crc:return None
    entries={}
    for i in range(count):
        name,parent,kind,n,bank,check,flags=struct.unpack_from(f'<{width}s6I',index,512+(width+24)*i)
        if not kind:continue
        if bank>1 or n>=span*512:return None
        name=name.split(b'\0')[0].decode('utf-8')
        if not name or any(c in name for c in '/\\:') or name in ('.','..'):name='item-'+str(i)
        offset=(DATA+store+(2*i+bank)*span)*512
        data=raw[offset:offset+n]
        if kind!=2 and zlib.crc32(data)!=check:return None
        entries[i]=(name,parent,kind,data,flags)
    result={}
    for i,(name,parent,kind,data,flags) in entries.items():
        seen=set()
        while parent!=count:
            if parent in seen or parent not in entries:return None
            seen.add(parent)
            folder,parent,typ,_,hidden=entries[parent]
            flags |= hidden
            if typ!=2:return None
            name=folder+'/'+name
        if flags:continue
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

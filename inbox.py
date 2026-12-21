from pathlib import Path
import zlib,struct,secrets,re
from disk import DATA
def stage(raw,paths):
    if not paths:return
    if len(paths)>16:raise ValueError("Maximum 16 files")
    base=(DATA+2304)*512
    table=bytearray(512)
    struct.pack_into('<III',table,0,0x31504f44,secrets.randbelow(0xfffffffe)+1,len(paths))
    seen=set()
    for i,path in enumerate(paths):
        path=Path(path)
        data=bytearray(path.read_bytes())
        if path.suffix.lower()=='.ospkg':
            if not 264<=len(data)<=32768:raise ValueError(path)
            magic,n,crc=struct.unpack_from('<III',data)
            struct.pack_into('<I',data,8,0)
            if magic!=0x314b5041 or len(data)!=n or zlib.crc32(data)!=crc:raise ValueError("Bad package CRC or format: "+str(path))
            key=bytes(data[32:56]).split(b'\0')[0].decode('ascii')+'.ospkg'
            struct.pack_into('<I',data,8,crc)
        else:
            key=path.name
            if len(data)>32704 or not re.fullmatch('[a-zA-Z0-9._-]{1,39}',key):raise ValueError("Expected ASCII filename and <=32704 bytes")
            kind=5
            if path.suffix.lower()=='.txt':
                s=data.decode('utf-8-sig').replace('\r\n','\n')
                if any(c!='\n' and not(' '<=c<='~' or 'А'<=c<='я') for c in s):raise ValueError('Unsupported text characters')
                data=s.encode('utf-8')
                kind=1
            data=struct.pack('<4I40s8x',0x314c4946,len(data),zlib.crc32(data),kind,key.encode('ascii'))+data
        if key in seen:raise ValueError("Duplicate name")
        seen.add(key)
        offset=base+512+i*32768
        raw[offset:offset+32768]=data.ljust(32768,b'\0')
        struct.pack_into('<I',table,12+4*i,len(data))
    struct.pack_into('<I',table,508,zlib.crc32(table[:508]))
    raw[base:base+512]=table

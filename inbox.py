from pathlib import Path
import zlib,struct,secrets,re
from disk import AFS3, DATA, SECTORS, A4_BASE, check_afs4, is_afs4
def image_copy(path):
    # Conversion takes place on the host. Never modify the source.
    from io import BytesIO
    from PIL import Image,ImageOps
    with Image.open(path) as src:
        src=ImageOps.exif_transpose(src)
        src.thumbnail((464,276),Image.Resampling.LANCZOS)
        rgba=src.convert("RGBA")
        bg=Image.new("RGB",src.size,"white")
        bg.paste(rgba,mask=rgba.getchannel("A"))
        out=BytesIO()
        bg.quantize(256).save(out,"BMP")
        return out.getvalue()

def stage(raw,paths):
    if not paths:return
    if len(paths)>16:raise ValueError("Maximum 16 files")
    native = is_afs4(raw)
    if native:
        check_afs4(raw)
    base=((A4_BASE if native else DATA)+2304)*512
    large=False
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
            if path.suffix.lower() in (".png",".jpg",".jpeg",".webp") or (path.suffix.lower()==".bmp" and len(data)>131071):
                data=image_copy(path)
                key=path.stem+".bmp"
                print("Imported as",key)
            if len(key.encode())>255 or not re.fullmatch(r'[ -~А-Яа-яЁё]+',key) or key.strip()!=key:
                raise ValueError("Invalid UTF-8 name or name too long")
            header=64 if len(key.encode())<=39 else 272
            if len(data)>131071:raise ValueError("File too large for the inbox")
            kind=5
            if path.suffix.lower()=='.txt':
                s=data.decode('utf-8-sig').replace('\r\n','\n')
                if any(c!='\n' and not(' '<=c<='~' or 'А'<=c<='я' or c in 'Ёё') for c in s):raise ValueError('Unsupported text characters')
                data=s.encode('utf-8')
                kind=1
            data=struct.pack('<4I',0x314c4946 if header==64 else 0x324c4946,len(data),zlib.crc32(data),kind)+key.encode().ljust(header-16,b'\0')+data
        if key in seen:raise ValueError("Duplicate name")
        seen.add(key)
        # AFS4 reserves the wide inbox between its metadata and file pool.
        if len(data)>32768:
            if not native and len(raw) != SECTORS * 512:raise ValueError("Requires AFS3 or AFS4")
            wide = (A4_BASE+5120)*512 if native else AFS3.data_offset(AFS3.count, 0)
            offset = wide + i * 257 * 512
            large=True
        else:
            offset=base+512+i*32768
        raw[offset:offset+len(data)]=data
        struct.pack_into('<I',table,12+4*i,len(data))
    if large:struct.pack_into('<I',table,0,0x32504f44)
    struct.pack_into('<I',table,508,zlib.crc32(table[:508]))
    raw[base:base+512]=table

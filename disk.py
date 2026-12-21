"""Build a new GPT disk or stage an upgrade on a copy. No host device access."""
from pathlib import Path
from uuid import UUID,uuid4
import zlib,struct,sys
SECTORS=524288
ESP=2048
DATA=12288
MARK=b'APERTUM-VOLUME43'
kind=UUID('55a821db-006b-4e16-a4cc-140943e41234').bytes_le
def format_disk():
    raw=bytearray(SECTORS*512)
    struct.pack_into('<B3sB3sII',raw,446,0,b'\0\x02\0',238,b'\xff'*3,1,SECTORS-1)
    raw[510:512]=b'\x55\xaa'
    parts=bytearray(16384)
    def part(i,guid,start,end,name):
        struct.pack_into('<16s16sQQQ72s',parts,i*128,guid,uuid4().bytes_le,start,end,0,name.encode('utf-16le'))
    part(0,UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le,ESP,ESP+8191,'Apertum EFI')
    part(1,kind,DATA,SECTORS-34,'Apertum Data')
    diskid=uuid4().bytes_le
    for this,other,base in [(1,SECTORS-1,2),(SECTORS-1,1,SECTORS-33)]:
        header=bytearray(struct.pack('<8sIIIIQQQQ16sQIII',b'EFI PART',65536,92,0,0,this,other,34,SECTORS-34,diskid,base,128,128,zlib.crc32(parts)))
        struct.pack_into('<I',header,16,zlib.crc32(header))
        raw[512*this:512*this+92]=header
        raw[512*base:512*base+len(parts)]=parts
    raw[512*DATA:512*DATA+16]=MARK
    return raw
def expand(raw):
    """Build AFS3 on a separate disk, preserving both valid AFS2 generations."""
    if len(raw)==512*SECTORS:return raw
    if (len(raw)!=512*131072 or raw[512:520]!=b'EFI PART' or raw[1152:1168]!=kind
        or struct.unpack_from('<QQ',raw,1184)!=(DATA,131072-34)
        or raw[DATA*512:DATA*512+16]!=MARK):
        raise ValueError('Not a 64 MiB Apertum volume')
    new=format_disk()
    new[DATA*512:(DATA+4096)*512]=raw[DATA*512:(DATA+4096)*512]
    def remap(i):
        return {254:766,255:767,256:768}.get(i,i)
    valid=used=0
    for slot in range(2):
        start=(DATA+4096+64*slot)*512
        old=raw[start:start+33*512]
        if not any(old):continue
        used+=1
        magic,gen,current,theme,speed,ru,batch,crc=struct.unpack_from('<8I',old)
        struct.pack_into('<I',old,28,0)
        if magic!=0x32534641 or zlib.crc32(old)!=crc:continue
        idx=bytearray(421*512)
        idx[:512]=old[:512]
        struct.pack_into('<III',idx,0,0x33534641,gen,remap(current))
        for i in range(256):
            name,parent,typ,n,bank,check,_=struct.unpack_from('<40s6I',old,512+i*64)
            if not typ:continue
            if bank>1 or n>=65536 or parent>256 or typ>5 or name[-1]:break
            j=remap(i)
            off=(DATA+4352+(2*i+bank)*128)*512
            data=raw[off:off+n]
            if zlib.crc32(data)!=check:break
            dst=(DATA+5120+(2*j+bank)*256)*512
            new[dst:dst+n]=data
            struct.pack_into('<256s6I',idx,512+280*j,name.split(b'\0')[0],remap(parent),typ,n,bank,check,0)
        else:
            struct.pack_into('<I',idx,28,zlib.crc32(idx))
            dst=(DATA+4096+512*slot)*512
            new[dst:dst+len(idx)]=idx
            valid+=1
    if used and not valid:raise ValueError('No valid AFS2 generation')
    return new

def upgrade(raw,esp):
    if (len(raw)!=512*SECTORS or raw[512:520]!=b'EFI PART' or
        raw[1152:1168]!=kind or raw[512*DATA:512*DATA+16]!=MARK or
        struct.unpack_from('<QQ',raw,1056)!=(ESP,ESP+8191) or
        struct.unpack_from('<Q',raw,1184)[0]!=DATA or len(esp)!=8192*512):
        raise ValueError('Unexpected disk layout')
    esp=bytearray(esp)
    struct.pack_into('<I',esp,28,ESP)
    raw[ESP*512:(ESP+8192)*512]=esp
    return raw
if __name__=='__main__':
    raw=bytearray(Path(sys.argv[1]).read_bytes()) if len(sys.argv)>1 else format_disk()
    Path('Horizon.raw').write_bytes(upgrade(expand(raw),Path('esp.img').read_bytes()))

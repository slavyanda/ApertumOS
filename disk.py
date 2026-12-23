"""Build a new GPT disk or stage an upgrade on a copy. No host device access."""
from pathlib import Path
from typing import NamedTuple
from uuid import UUID,uuid4
import zlib,struct,sys
SECTORS=524288
ESP=2048
DATA=12288
MARK=b'APERTUM-VOLUME43'
kind=UUID('55a821db-006b-4e16-a4cc-140943e41234').bytes_le


class AfsLayout(NamedTuple):
    magic: int
    count: int
    node: struct.Struct
    index_stride: int  # sectors between index copies
    index_size: int    # bytes covered by the index CRC
    store: int         # sectors from DATA
    bank_sectors: int

    def index_offset(self, slot):
        return (DATA + 4096 + self.index_stride * slot) * 512

    def data_offset(self, i, bank):
        return (DATA + self.store + (2 * i + bank) * self.bank_sectors) * 512


AFS2 = AfsLayout(0x32534641, 256, struct.Struct('<40s6I'), 64, 33 * 512, 4352, 128)
AFS3 = AfsLayout(0x33534641, 768, struct.Struct('<256s6I'), 512, 421 * 512, 5120, 256)


A4_BASE = 133120
A4_START = A4_BASE + 10240
A4_MARK = b'APERTUM-VOLUME44'
A4_SIZE = AFS3.index_size + AFS3.count * 16


def is_afs4(raw):
    """Distinguish the SSD layout even on a 256 MiB device."""
    return raw[1184:1192] == struct.pack('<Q', A4_BASE)


def check_afs4(raw):
    sectors, tail = divmod(len(raw), 512)
    if tail or not 262144 <= sectors <= 1 << 48:
        raise ValueError('Unexpected device size')
    entries = raw[1024:1024+16384]
    guid = raw[568:584]
    for this, other, start in ((1, sectors-1, 2), (sectors-1, 1, sectors-33)):
        off = this*512
        h = bytearray(raw[off:off+92])
        crc, = struct.unpack_from('<I', h, 16)
        struct.pack_into('<I', h, 16, 0)
        if (struct.unpack('<8sIIIIQQQQ16sQIII', h) !=
                (b'EFI PART', 65536, 92, 0, 0, this, other, 34, sectors-34, guid, start,
                 128, 128, zlib.crc32(entries)) or zlib.crc32(h) != crc or
                raw[start*512:start*512+16384] != entries):
            raise ValueError('Invalid GPT or mismatched mirror')
    if (entries[:16] != UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le or
            entries[128:144] != kind or any(entries[256:]) or
            struct.unpack_from('<QQQ', entries, 32) != (ESP, A4_BASE-1, 0) or
            struct.unpack_from('<QQQ', entries, 160) != (A4_BASE, sectors-34, 0)):
        raise ValueError('Unexpected partitions')
    data = raw[A4_BASE*512:(A4_BASE+1)*512]
    if (struct.unpack_from('<16sQQ6I16s', data) !=
            (A4_MARK, A4_BASE, sectors-33, 4, 512, 4096, 512, 10240, 768, guid) or
            zlib.crc32(data[:508]) != struct.unpack_from('<I', data, 508)[0]):
        raise ValueError('Invalid AFS4 superblock')
    return (sectors-33) & ~7


def a4_index(slot):
    return (A4_BASE + 4096 + slot*512)*512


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
        # Move the reserved inbox, apps, and root IDs to the end of AFS3.
        if AFS2.count - 2 <= i <= AFS2.count:
            return i + AFS3.count - AFS2.count
        return i
    valid=used=0
    for slot in range(2):
        start = AFS2.index_offset(slot)
        old = raw[start:start + AFS2.index_size]
        if not any(old):continue
        used+=1
        magic,gen,current,_,_,_,_,crc=struct.unpack_from('<8I',old)
        struct.pack_into('<I',old,28,0)
        if magic != AFS2.magic or zlib.crc32(old) != crc:
            continue
        idx = bytearray(AFS3.index_size)
        idx[:512]=old[:512]
        struct.pack_into('<III',idx,0,AFS3.magic,gen,remap(current))
        for i in range(AFS2.count):
            name,parent,typ,n,bank,check,_ = AFS2.node.unpack_from(old, 512 + i * AFS2.node.size)
            if not typ:continue
            if bank > 1 or n >= AFS2.bank_sectors * 512 or parent > AFS2.count or typ > 5 or name[-1]:
                break
            j=remap(i)
            off = AFS2.data_offset(i, bank)
            data=raw[off:off+n]
            if zlib.crc32(data)!=check:break
            dst = AFS3.data_offset(j, bank)
            new[dst:dst+n]=data
            AFS3.node.pack_into(idx, 512 + j * AFS3.node.size,
                                name.split(b'\0')[0], remap(parent), typ, n, bank, check, 0)
        else:
            struct.pack_into('<I',idx,28,zlib.crc32(idx))
            dst = AFS3.index_offset(slot)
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

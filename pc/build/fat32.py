"""Build the file-only EFI partition shared by Native Live and PC Setup."""
from struct import pack_into


def make_image(entries):
    # 64 MiB, 512-byte logical blocks, 1 MiB alignment, no BIOS code.
    total,start,rs,fatsz=131072,2048,32,993
    n=total-start
    first=rs+2*fatsz
    clusters=n-first
    assert clusters>65525 and clusters+2<=fatsz*128
    image=bytearray(total*512)
    fs=memoryview(image)[start*512:]
    def chs(lba):
        c,rem=divmod(lba,255*63)
        h,s=divmod(rem,63)
        return bytes([h,(s+1)|((c>>2)&0xc0),c&255])
    pack_into('<I',image,440,0x78a72126)
    pack_into('<B3sB3sII',image,446,0,chs(start),0xef,chs(total-1),start,n)
    image[510:512]=b'\x55\xaa'
    label=b'APERTUMUSB '
    pack_into('<3s8sHBHBHHBHHHII',fs,0,b'\xeb\x58\x90',b'MSWIN4.1',512,1,rs,2,0,0,248,0,63,255,start,n)
    pack_into('<IHHIHH',fs,36,fatsz,0,0,2,1,6)
    pack_into('<BBBI11s8s',fs,64,128,0,41,0xa7811222,label,b'FAT32   ')
    fs[90:94]=b'\xfa\xf4\xeb\xfd'
    fs[510:512]=b'\x55\xaa'
    fs[6*512:7*512]=fs[:512]
    fat=bytearray(fatsz*512)
    pack_into('<II',fat,0,0x0ffffff8,0x0fffffff)
    date=((2026-1980)<<9)|(12<<5)|22
    time=12<<11
    def ent(name,attr,c,size):
        if isinstance(name,str):
            if name in ('.','..'):name=name.ljust(11).encode()
            else:
                stem,_,ext=name.partition('.')
                assert len(stem)<=8 and len(ext)<=3
                name=(stem.ljust(8)+ext.ljust(3)).encode()
        assert len(name)==11
        b=bytearray(32)
        pack_into('<11sBBB7HI',b,0,name,attr,0,0,time,date,date,c>>16,time,date,c&65535,size)
        return b
    def at(c):return (first+c-2)*512
    nextc=2
    def alloc(data):
        nonlocal nextc
        count=(len(data)+511)//512
        c=nextc;nextc+=count
        assert count and nextc<=clusters+2
        for j in range(c,nextc):
            pack_into('<I',fat,j*4,0x0fffffff if j+1==nextc else j+1)
        fs[at(c):at(c)+len(data)]=data
        return c
    root,efi,boot=(alloc(bytes(512)) for i in range(3))
    assert root==2
    dr=ent(label,8,0,0)+ent('EFI',16,efi,0)
    de=ent('.',16,efi,0)+ent('..',16,0,0)+ent('BOOT',16,boot,0)
    db=ent('.',16,boot,0)+ent('..',16,efi,0)
    for path,data in entries.items():
        record=ent(path.split('/')[-1],32,alloc(data),len(data))
        if path.startswith('EFI/'):db+=record
        else:dr+=record
    for loc,content in [(root,dr),(efi,de),(boot,db)]:
        assert len(content)<512
        fs[at(loc):at(loc)+len(content)]=content
    for sec in (rs,rs+fatsz):fs[sec*512:(sec+fatsz)*512]=fat
    for sec in (1,7):
        pack_into('<I',fs,sec*512,0x41615252)
        pack_into('<III',fs,sec*512+484,0x61417272,clusters-(nextc-2),nextc)
        pack_into('<I',fs,sec*512+508,0xaa550000)
    return image

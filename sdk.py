"""Apertum A1 assembler. Only the standard Python library is needed."""
import json,re,struct,sys,zlib
from pathlib import Path
OPS="exit set add sub mul div mod mov inc jump jz jnz jeq key sleep text number bar random store load clear clock yield pid send recv".split()
def pack(p):
    def field(key,n):
        b=p[key].encode("ascii")
        if not (0<len(b)<n and all(32<=i<127 for i in b)):raise ValueError(key)
        return b
    if not re.fullmatch('[a-z][a-z0-9_-]{0,22}',p['id']):raise ValueError('id')
    code=[];labels={};strings=bytearray()
    for ins in p['code']:
        if isinstance(ins,str):labels[ins]=len(code)
        else:code.append(ins)
    if not 0<len(code)<=2048:raise ValueError('code length')
    ipc=any(ins[0] in ('pid','self','send','recv') for ins in code)
    min_os,rights=(51,3) if ipc else (50,1)
    out=bytearray(struct.pack('<8I24s24s24s16s72s64x',0x314b5041,0,0,1,min_os,rights,0,len(code),field('id',24),field('name',24),field('author',24),field('version',16),field('description',72)))
    for ins in code:
        op,d,r,x,arg=(ins+[0]*4)[:5]
        if op=='self':op='pid'
        if op in ('pid','send','recv'):
            if len(ins)>5 or arg or not 0<=x<16:raise ValueError(ins)
            if op=='pid' and (r or x):raise ValueError(ins)
            if op=='recv' and (d==r or x):raise ValueError(ins)
        if op=='text':
            pos=256+8*len(code)+len(strings)
            strings.extend(arg.encode('ascii')+b'\0');arg=pos
        if isinstance(arg,str):arg=labels[arg]
        if not(0<=d<16 and 0<=r<16):raise ValueError(ins)
        out.extend(struct.pack('<BBBBI',OPS.index(op),d,r,x,arg&0xffffffff))
    out.extend(strings)
    if len(out)>32768:raise ValueError('size')
    struct.pack_into('<I',out,4,len(out))
    struct.pack_into('<I',out,8,zlib.crc32(out))
    return out
if __name__=='__main__':
    for name in sys.argv[1:]:
        p=json.loads(Path(name).read_text(encoding='utf-8-sig'))
        Path(p['id']+'.ospkg').write_bytes(pack(p))
        print('Built',p['id'])

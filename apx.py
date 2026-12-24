"""Build or verify signed APX1 applications for ApertumOS Native 14+."""
import argparse
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib

import aps
from build_native import compile_program

# 256-byte manifest, followed by one APN1 image. The size excludes APS1.
MANIFEST=struct.Struct('<4s7I24s24s24s16s72s64s')
IMAGE=struct.Struct('<4sIII')
BASIC=1|2|32
IPC=64
STATE=256
GRAPHICS=512
CHANNEL=1024
DOCUMENT=2048
SERVICE=4096
CLIENT=8192
GRANTS={"ipc":IPC,"state":STATE,"graphics":GRAPHICS,"channel":CHANNEL,"document":DOCUMENT,
        "service":SERVICE,"client":CLIENT}
FIELDS={'id':24,'name':24,'author':24,'version':16,'description':72}


def field(key,value):
    if not isinstance(value,str):
        raise ValueError('Expected text for '+key)
    if not 0<len(value)<FIELDS[key] or not re.fullmatch(r'[ -~]+',value):
        raise ValueError('Invalid printable ASCII field '+key)
    if key=='id' and not re.fullmatch(r'[a-z][a-z0-9_-]*',value):
        raise ValueError('Invalid APX1 identifier')
    return value.encode('ascii')


def package_id(data):
    if not MANIFEST.size+IMAGE.size<len(data)<=32768:
        raise ValueError('Invalid APX1 size')
    magic,size,crc,arch,version,rights,deps,count,*fields=MANIFEST.unpack_from(data)
    if ((magic,size,arch,version,deps,count)!=(b'APX1',len(data),0x8664,14,0,len(data)-256)
            or rights not in (BASIC,BASIC|IPC,BASIC|STATE,BASIC|GRAPHICS,BASIC|CHANNEL,BASIC|DOCUMENT,SERVICE,BASIC|CLIENT) or any(fields.pop())
            or zlib.crc32(data[:8]+bytes(4)+data[12:])!=crc):
        raise ValueError('Invalid APX1 metadata or CRC')
    for key,raw in zip(FIELDS,fields,strict=True):
        value,sep,padding=raw.partition(b'\0')
        if not sep or any(padding):
            raise ValueError('Invalid APX1 field padding')
        field(key,value.decode('ascii'))
    marker,code,constants,reserved=IMAGE.unpack_from(data,MANIFEST.size)
    if (marker!=b'APN1' or not 1<=code<=16*4096 or constants>11*4096 or reserved or
            count!=IMAGE.size+code+constants):
        raise ValueError('Invalid APN1 layout')
    return fields[0].partition(b'\0')[0].decode('ascii')


def manifest(spec,image):
    if (not isinstance(spec,dict) or not FIELDS.keys()<=spec.keys()<=FIELDS.keys()|GRANTS.keys()
            or any(not isinstance(spec.get(k,False),bool) for k in GRANTS)):
        raise ValueError('Expected metadata and optional boolean ipc, state, graphics, channel, document, service or client')
    requested=[value for k,value in GRANTS.items() if spec.get(k)]
    if len(requested)>1:
        raise ValueError('Choose a single additional grant')
    if len(image)>32768-MANIFEST.size:
        raise ValueError('APX1 image exceeds 32512 bytes')
    rights=SERVICE if requested==[SERVICE] else BASIC|sum(requested)
    data=bytearray(MANIFEST.pack(b'APX1',MANIFEST.size+len(image),0,0x8664,14,rights,0,
                                 len(image),*(field(k,spec[k]) for k in FIELDS),bytes(64))+image)
    struct.pack_into('<I',data,8,zlib.crc32(data))
    package_id(data)
    return bytes(data)


def build(source,spec,key,revision):
    with tempfile.TemporaryDirectory(prefix='apx-') as tmp:
        image=Path(tmp)/'program.apn'
        compile_program(source,image)
        package=manifest(spec,image.read_bytes())
        return aps.sign_envelope(package,key,revision,package_id)


def verify(data,pin):
    return aps.verify_envelope(data,pin,package_id)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    commands=parser.add_subparsers(dest='action',required=True)
    pack=commands.add_parser('build')
    pack.add_argument('source',type=Path)
    pack.add_argument('manifest',type=Path)
    pack.add_argument('output',type=Path)
    pack.add_argument('--key',type=Path,required=True)
    pack.add_argument('--revision',type=int,required=True)
    check=commands.add_parser('verify')
    check.add_argument('package',type=Path)
    check.add_argument('--publisher',required=True)
    args=parser.parse_args()
    try:
        if args.action=='build':
            if args.output.suffix.lower()!='.apx':
                raise ValueError('Use .apx for native packages')
            spec=json.loads(args.manifest.read_text(encoding='utf-8-sig'))
            data=build(args.source,spec,args.key,args.revision)
            pin=aps.fingerprint(data[-512:-256])
            with args.output.open('xb') as f:
                f.write(data)
            print('Native publisher SHA-256',pin)
        else:
            with args.package.open('rb') as f:
                data=f.read(aps.MAX_SIZE+1)
            name,revision=verify(data,args.publisher)
            print('Verified APX1',name,'revision',revision)
    except (OSError,ValueError,subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__=='__main__':
    main()

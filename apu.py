"""Sign and check a trial EFI image for an ApertumOS APU1 update."""
import argparse
from hashlib import sha256
import io
import re
from zipfile import ZipFile, BadZipFile
from pathlib import Path
import struct
import subprocess

from aps import FOOTER, HEADER, fingerprint, public_key, verify_signature

MAX_BYTES=4*1024*1024
MARKER=b'APERTUM-APU1-INSTALLED'


def check_image(image):
    if not 4096<=len(image)<=MAX_BYTES-FOOTER or image[:2]!=b'MZ':
        raise ValueError('Expected an installed EFI payload')
    offset,=struct.unpack_from('<I',image,60)
    if not 64<=offset<=len(image)-264:
        raise ValueError('Missing PE header')
    sig,machine,sections,optional=struct.unpack_from('<4sHH12xH',image,offset)
    magic,subsystem=struct.unpack_from('<H66xH',image,offset+24)
    if (sig!=b'PE\x00\x00' or machine!=0x8664 or magic!=0x20b or subsystem!=10 or
            not 1<=sections<=32 or optional<112 or offset+24+optional+sections*40>len(image)):
        raise ValueError('Expected an x64 EFI application')
    found=False
    for i in range(sections):
        name,size,at=struct.unpack_from('<8s8xII',image,offset+24+optional+40*i)
        if at+size>len(image):
            raise ValueError('Invalid PE section size')
        if name==b'.apu1\0\0\0' and size>=len(MARKER) and image[at:at+len(MARKER)]==MARKER:
            found=True
    if not found:
        raise ValueError('Use the installed payload.bin with APU1 support, not Live EFI')


def archive_payload(path,digest):
    """Read only the boot image and its locator from the authenticated ZIP."""
    limit=16*1024*1024
    with path.open('rb') as f:
        data=f.read(limit+1)
    if len(data)>limit or sha256(data).hexdigest()!=digest.lower():
        raise ValueError('FAT32 ZIP size or SHA-256 mismatch')
    try:
        with ZipFile(io.BytesIO(data)) as archive:
            locations=[i for i in archive.infolist() if re.fullmatch(r'AP[0-9]+INFO/APU1[.]TXT',i.filename)]
            images=[i for i in archive.infolist() if i.filename=='EFI/BOOT/BOOTX64.EFI']
            if (len(locations)!=1 or len(images)!=1 or locations[0].file_size>128 or
                    not 4096<images[0].file_size<=limit):
                raise ValueError('Expected a FAT32 bundle with a single APU1 locator')
            tag,offset,size,checksum=archive.read(locations[0]).decode('ascii').split()
            first,n=int(offset),int(size)
            if tag!='APU1' or first<=0 or n<4096 or n>MAX_BYTES-FOOTER or first+n>images[0].file_size:
                raise ValueError('Invalid APU1 image bounds')
            raw=archive.read(images[0])
    except (BadZipFile,RuntimeError) as error:
        raise ValueError('Unreadable FAT32 ZIP') from error
    image=raw[first:first+n]
    if sha256(image).hexdigest()!=checksum or raw.count(image)!=1:
        raise ValueError('Invalid embedded EFI checksum or location')
    check_image(image)
    return image


def verify(data,pin):
    if not 4096+FOOTER<=len(data)<=MAX_BYTES:
        raise ValueError('Invalid APU1 size')
    magic,version,revision,n=HEADER.unpack_from(data,len(data)-FOOTER)
    if magic!=b'APU1' or version!=1 or not 1<=revision<=2147483647 or n!=len(data)-FOOTER:
        raise ValueError('Invalid APU1 metadata')
    verify_signature(data,pin)
    check_image(data[:n])
    return revision


def sign(image,key,revision):
    check_image(image)
    if not 1<=revision<=2147483647:
        raise ValueError('Revision must be in 1..2147483647')
    modulus=public_key(key)
    data=image+HEADER.pack(b'APU1',1,revision,len(image))+modulus
    data+=subprocess.check_output(['openssl','dgst','-sha256','-sign',str(key)],input=data)
    verify(data,fingerprint(modulus))
    return data


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    actions=parser.add_subparsers(dest='action',required=True)
    pack=actions.add_parser('sign')
    pack.add_argument('image',type=Path)
    pack.add_argument('output',type=Path)
    pack.add_argument('--key',type=Path,required=True)
    pack.add_argument('--archive-sha256',help='Use a FAT32 ZIP with this independently checked digest')
    pack.add_argument('--revision',type=int,required=True)
    check=actions.add_parser('verify')
    check.add_argument('image',type=Path)
    check.add_argument('--publisher',required=True)
    args=parser.parse_args()
    try:
        if args.action=='sign' and args.archive_sha256:
            data=archive_payload(args.image,args.archive_sha256)
        else:
            with args.image.open('rb') as f:
                data=f.read(MAX_BYTES+1)
        if args.action=='sign':
            packet=sign(data,args.key,args.revision)
            with args.output.open('xb') as f:
                f.write(packet)
            print('System publisher SHA-256',fingerprint(packet[-512:-256]))
        else:
            print('Verified system revision',verify(data,args.publisher))
    except (OSError,ValueError,subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__=='__main__':
    main()

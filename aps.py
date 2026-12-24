"""Apertum APS1 offline package signer and verifier. Requires OpenSSL."""
import argparse
import hashlib
import hmac
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib

# Exact DER SubjectPublicKeyInfo for RSA-2048, public exponent 65537.
SPKI_PREFIX = bytes.fromhex('30820122300d06092a864886f70d01010105000382010f003082010a0282010100')
SPKI_SUFFIX = bytes.fromhex('0203010001')
HEADER = struct.Struct('<4sIII')
FOOTER = HEADER.size+256+256
MAX_SIZE = 32768+FOOTER


def package_id(data):
    if not 264<=len(data)<=32768:
        raise ValueError('Invalid A1 length')
    magic,size,crc,arch=struct.unpack_from('<4I',data)
    if (magic!=0x314b5041 or len(data)!=size or arch!=1 or
            zlib.crc32(data[:8]+bytes(4)+data[12:])!=crc):
        raise ValueError('Invalid A1 package or CRC')
    name,sep,_=data[32:56].partition(b'\0')
    if not sep or not re.fullmatch(rb'[a-z][a-z0-9_-]{0,22}',name):
        raise ValueError('Invalid A1 name')
    return name.decode('ascii')


def spki(modulus):
    if len(modulus)!=256 or not (modulus[0]&128 and modulus[-1]&1):
        raise ValueError('Expected RSA-2048')
    return SPKI_PREFIX+modulus+SPKI_SUFFIX


def public_key(key):
    der=subprocess.check_output(['openssl','pkey','-in',str(key),'-pubout','-outform','DER'])
    n=der[len(SPKI_PREFIX):-len(SPKI_SUFFIX)]
    if der!=spki(n):
        raise ValueError('Expected RSA-2048 with exponent 65537')
    return n


def fingerprint(modulus):
    return hashlib.sha256(spki(modulus)).hexdigest()


def signed_size(data):
    if len(data)<264+FOOTER:
        raise ValueError('Missing APS1 trailer')
    n=struct.unpack_from('<I',data,4)[0]
    offset=(n+3)&~3
    if n<264 or n>32768 or offset+FOOTER>len(data) or any(data[n:offset]):
        raise ValueError('Invalid APS1 length')
    mark,version,revision,length=HEADER.unpack_from(data,offset)
    if mark!=b'APS1' or version!=1 or not 1<=revision<=2147483647 or length!=n:
        raise ValueError('Invalid APS1 metadata')
    return offset+FOOTER


def verify_signature(data,pin):
    modulus=data[-512:-256]
    if not (re.fullmatch('[a-f0-9]{64}',pin) and hmac.compare_digest(fingerprint(modulus),pin)):
        raise ValueError('Wrong publisher fingerprint')
    with tempfile.TemporaryDirectory() as work:
        pem,sig=Path(work)/'public.der',Path(work)/'signature'
        pem.write_bytes(spki(modulus))
        sig.write_bytes(data[-256:])
        result=subprocess.run(['openssl','dgst','-sha256','-keyform','DER','-verify',str(pem),
                               '-signature',str(sig)],input=data[:-256],capture_output=True)
        if result.returncode:
            raise ValueError('Invalid signature')


def verify_envelope(data,pin,validator):
    if signed_size(data)!=len(data):
        raise ValueError('Unexpected trailing data')
    name=validator(data[:struct.unpack_from('<I',data,4)[0]])
    verify_signature(data,pin)
    return name,HEADER.unpack_from(data,len(data)-FOOTER)[2]


def verify(data,pin):
    return verify_envelope(data,pin,package_id)


def sign_envelope(package,key,revision,validator):
    validator(package)
    if not 1<=revision<=2147483647:
        raise ValueError('Revision must be in 1..2147483647')
    n=public_key(key)
    data=(package+bytes((-len(package))%4)+HEADER.pack(b'APS1',1,revision,len(package))+n)
    signature=subprocess.check_output(['openssl','dgst','-sha256','-sign',str(key)],input=data)
    result=data+signature
    verify_envelope(result,fingerprint(n),validator)
    return result


def sign(package,key,revision):
    return sign_envelope(package,key,revision,package_id)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    commands=parser.add_subparsers(dest='action',required=True)
    identity=commands.add_parser('fingerprint')
    identity.add_argument('key',type=Path)
    pack=commands.add_parser('sign')
    pack.add_argument('package',type=Path)
    pack.add_argument('output',type=Path)
    pack.add_argument('--key',type=Path,required=True)
    pack.add_argument('--revision',type=int,required=True)
    check=commands.add_parser('verify')
    check.add_argument('package',type=Path)
    check.add_argument('--publisher',required=True)
    args=parser.parse_args()
    try:
        if args.action=='fingerprint':
            print(fingerprint(public_key(args.key)))
            return
        with args.package.open('rb') as f:
            data=f.read(MAX_SIZE+1)
        if args.action=='sign':
            if args.output.suffix.lower()!='.aps':
                raise ValueError('Use the .aps suffix')
            signed=sign(data,args.key,args.revision)
            with args.output.open('xb') as f:
                f.write(signed)
            print('Publisher SHA-256',fingerprint(signed[-512:-256]))
        else:
            name,revision=verify(data,args.publisher)
            print('Verified',name,'revision',revision)
    except (OSError,ValueError,subprocess.CalledProcessError) as error:
        parser.error(str(error))


if __name__=='__main__':
    main()

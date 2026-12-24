"""Offline APS1 interoperability. All signing keys live only in a temporary directory."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

import aps
from sdk import pack


def ephemeral(key):
    subprocess.run(['openssl','genpkey','-quiet','-algorithm','RSA','-pkeyopt',
                    'rsa_keygen_bits:2048','-out',str(key)],check=True)


def fixtures(folder):
    key,second=folder/'first.pem',folder/'second.pem'
    ephemeral(key)
    ephemeral(second)
    pin=aps.fingerprint(aps.public_key(key))
    (folder/'pin').write_text(pin)
    spec=json.loads(Path('counter.json').read_text(encoding='utf-8-sig'))
    (folder/'plain.ospkg').write_bytes(pack(spec))
    for name,revision in [('one',11),('two',12),('three',13),('other',14)]:
        spec['version']=str(revision)
        spec['name']='Counter '+str(revision)
        raw=aps.sign(pack(spec),second if name=='other' else key,revision)
        (folder/(name+'.aps')).write_bytes(raw)
    bad=bytearray((folder/'two.aps').read_bytes())
    bad[-1]^=1
    (folder/'bad.aps').write_bytes(bad)
    return pin


def reject(data,pin):
    try:
        aps.verify(data,pin)
    except ValueError:
        return
    raise AssertionError('Accepted malformed package')


def check(folder,host):
    pin=fixtures(folder)
    original=(folder/'two.aps').read_bytes()
    assert aps.verify(original,pin)==('counter',12)
    reject((folder/'other.aps').read_bytes(),pin)
    reject((folder/'bad.aps').read_bytes(),pin)
    reject((folder/'plain.ospkg').read_bytes(),pin)
    reject(original+original,pin)
    reject(original[:-1],pin)
    reject(original,'0'*64)
    for offset in range(aps.HEADER.size):
        changed=bytearray(original)
        changed[len(changed)-aps.FOOTER+offset]^=1
        reject(bytes(changed),pin)
    # Alter the displayed name and recompute the unsigned A1 CRC. The signed
    # bytes still need to authenticate against the enrolled publisher.
    changed=bytearray(original)
    size=struct.unpack_from('<I',changed,4)[0]
    changed[56]^=1
    struct.pack_into('<I',changed,8,0)
    struct.pack_into('<I',changed,8,zlib.crc32(changed[:size]))
    assert aps.package_id(bytes(changed[:size]))=='counter'
    reject(bytes(changed),pin)
    print('PASS OpenSSL signature, key identity, metadata, truncation and A1 CRC',flush=True)
    if host:
        subprocess.run([host.resolve()],cwd=folder,check=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',type=Path,help='test_afs4.c built with APERTUM_APS_TEST')
    options=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),options.host)

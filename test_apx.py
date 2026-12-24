"""Cross-check the APX1 SDK, signing and privileged AFS4 policy with disposable keys."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

import aps
import apx
from test_aps import fixtures as a1_fixtures
from build_native import compile_program


def fixtures(folder):
    pin=a1_fixtures(folder)
    key=folder/'first.pem'
    image=folder/'units.apn'
    compile_program(Path('examples/units.c'),image)
    spec=json.loads(Path('examples/units.json').read_text())
    for name,id_,revision,ipc in [('units','units',1,False),('next','units',2,False),
                                  ('extra','units',3,True),('clash','counter',20,False),
                                  ('share','share',1,True),('other','units',4,False)]:
        manifest=apx.manifest(dict(spec,id=id_,ipc=ipc,version=str(revision)),image.read_bytes())
        signed=aps.sign_envelope(manifest,folder/'second.pem' if name=='other' else key,
                                 revision,apx.package_id)
        (folder/(name+'.apx')).write_bytes(signed)
    manifest=apx.manifest(dict(spec,id='persist',state=True),image.read_bytes())
    (folder/'data.apx').write_bytes(aps.sign_envelope(manifest,key,1,apx.package_id))
    service=apx.manifest(dict(spec,id='headless',service=True),image.read_bytes())
    client=apx.manifest(dict(spec,id='client',client=True),image.read_bytes())
    assert struct.unpack_from('<I',service,20)[0]==apx.SERVICE
    assert struct.unpack_from('<I',client,20)[0]==apx.BASIC|apx.CLIENT
    for name,payload,revision in [('host',service,3),('host2',service,4),('client',client,1)]:
        (folder/(name+'.apx')).write_bytes(aps.sign_envelope(payload,key,revision,apx.package_id))
    bad=bytearray((folder/'units.apx').read_bytes())
    bad[-1]^=1
    (folder/'bad.apx').write_bytes(bad)
    return pin


def reject(fn,*args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError('Accepted malformed package')


def check(folder,host):
    pin=fixtures(folder)
    data=(folder/'units.apx').read_bytes()
    assert apx.verify(data,pin)==('units',1)
    reject(aps.verify,data,pin)
    reject(apx.verify,(folder/'one.aps').read_bytes(),pin)
    reject(apx.verify,(folder/'other.apx').read_bytes(),pin)
    reject(apx.verify,(folder/'bad.apx').read_bytes(),pin)
    reject(apx.verify,data,'0'*64)
    reject(apx.verify,data+data,pin)
    payload=data[:struct.unpack_from('<I',data,4)[0]]
    reject(apx.verify,payload,pin)
    for n in range(len(data)):
        reject(apx.verify,data[:n],pin)
    for at in (0,4,8,12,16,20,24,28,32,55,79,103,119,191,192,255,256,260,264,268):
        changed=bytearray(payload)
        changed[at]^=0x80
        if at!=8:
            changed[8:12]=bytes(4)
            struct.pack_into('<I',changed,8,zlib.crc32(changed))
        reject(apx.package_id,changed)
    spec=json.loads(Path('examples/units.json').read_text())
    image=(folder/'units.apn').read_bytes()
    for mutation in ({'id':'../name'},{'name':'x'*24},{'author':'A\0B'},
                     {'client':1},{'service':1},{'service':True,'client':True},
                     {'service':True,'document':True},{'service':True,'ipc':True},
                     {'ipc':1},{'state':1},{'ipc':True,'state':True},{'read':True},{'id':'@native'}):
        reject(apx.manifest,spec|mutation,image)
    exact=apx.IMAGE.pack(b'APN1',32496,0,0)+bytes(32496)
    assert len(apx.manifest(spec,exact))==32768
    reject(apx.manifest,spec,exact+b'x')
    print('PASS APX1 SDK, size boundaries, every truncation, layout, independent ABI and key',flush=True)
    if host:
        subprocess.run([host.resolve()],cwd=folder,check=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',type=Path,help='test_afs4.c built with APERTUM_APX_TEST')
    options=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),options.host)

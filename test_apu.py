"""Sign an installed EFI for the isolated updater tests. Uses only transient keys."""
import argparse
from hashlib import sha256
from zipfile import ZipFile,ZIP_DEFLATED
from pathlib import Path
import subprocess
import tempfile

import aps
import apu
from test_aps import ephemeral


def fixtures(folder,source):
    key,second=folder/'updates.pem',folder/'other.pem'
    ephemeral(key)
    ephemeral(second)
    image=source.read_bytes()
    pin=aps.fingerprint(aps.public_key(key))
    for label,revision in [('one',41),('two',42),('other',43)]:
        data=apu.sign(image,second if label=='other' else key,revision)
        (folder/(label+'.upd')).write_bytes(data)
        if label!='other':
            assert apu.verify(data,pin)==revision
    return pin


def archives(folder,source):
    image=source.read_bytes()
    path=folder/'test.zip'
    locator='AP14INFO/APU1.TXT'
    live='EFI/BOOT/BOOTX64.EFI'
    n=len(image)
    def bundle(header,efi=b'MZ-test'+image):
        with ZipFile(path,'w',compression=ZIP_DEFLATED) as z:
            z.writestr(locator,header)
            z.writestr(live,efi)
        return sha256(path.read_bytes()).hexdigest()
    digest=sha256(image).hexdigest()
    header=f'APU1 7 {n} {digest}'
    assert apu.archive_payload(path,bundle(header))==image
    for parts in (None,(header,b'MZ-test'+image+image),(header.replace(' 7 ',' -1 '),),
                  (header.replace(digest,'0'*64),),(header,b'MZ-test'+image[:-1])):
        hashed=bundle(*parts) if parts else '0'*64
        try:
            apu.archive_payload(path,hashed)
        except ValueError:
            continue
        raise AssertionError('Unexpected valid FAT32 archive')


def check(folder,source,host):
    archives(folder,source)
    pin=fixtures(folder,source)
    one=(folder/'one.upd').read_bytes()
    other=(folder/'other.upd').read_bytes()
    for data in (one[:-1],one+b'!',other,one[-512:],bytes(512),one[:-1]+bytes([one[-1]^1])):
        try:
            apu.verify(data,pin)
        except ValueError:
            continue
        raise AssertionError('Unexpected valid image')
    for data in (bytes(4096),b'MZ'+bytes(4096),source.read_bytes()[:4096],
                 Path('dist/counter.ospkg').read_bytes()):
        try:
            apu.check_image(data)
        except ValueError:
            continue
        raise AssertionError('Unexpected valid PE')
    print('PASS APU1 offline verification, PE identity, revision and publisher',flush=True)
    if host:
        subprocess.run([host.resolve()],cwd=folder,check=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host',type=Path,help='test_afs4.c built with APERTUM_APU_TEST')
    parser.add_argument('--image',type=Path,default=Path('payload.bin'))
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        check(Path(work),args.image,args.host)

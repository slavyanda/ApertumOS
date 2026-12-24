"""Cross-check all Native 14 archives, including their installed EFI.

Run on a trusted checkout. No compiler, QEMU, keys or generated files are
needed. Manifest consistency alone does not establish a publisher's identity.
All decompressed images are private temporary files, never system devices.
"""
from argparse import ArgumentParser
from contextlib import chdir
from hashlib import file_digest, sha256
import mmap
from pathlib import Path
import re
import shutil
import tempfile
from zipfile import ZipFile

from apu import archive_payload
from pack_native import EFI, PREFIX, VERSION
from ssd_test import MIB, validate

BASE = Path(__file__).resolve().parent
LICENSES = ['LICENSE', 'THIRD-PARTY-NOTICES.txt', 'BearSSL-LICENSE.txt', 'FONT-LICENSE.txt']
IMAGES = {'FAT32': EFI, 'Live': PREFIX+'Live.iso', 'USB': PREFIX+'USB.img', 'Disk': PREFIX+'Disk.img'}


def digest(path):
    with path.open('rb') as f:
        return file_digest(f, 'sha256').hexdigest()


def manifest(folder):
    expected = {}
    for line in (folder/'SHA256SUMS').read_text(encoding='ascii').splitlines():
        checksum, name = line.split()
        assert re.fullmatch('[0-9a-f]{64}', checksum) and name not in expected
        expected[name] = checksum
    assert set(expected) == set(IMAGES.values()) | {PREFIX+k+'.zip' for k in IMAGES}
    return expected


def require_published_copy(folder, tmp, source=None, flash_sha=None):
    checks = manifest(folder)
    flash = PREFIX+'FAT32.zip'
    if flash_sha and flash_sha.lower() != checks[flash]:
        raise ValueError('FAT32 archive does not match the supplied digest')
    payload = archive_payload(folder/flash, checks[flash])
    (tmp/'payload.bin').write_bytes(payload)
    boot = None
    for kind, name in IMAGES.items():
        archive = PREFIX+kind+'.zip'
        path = folder/archive
        assert path.is_file() and not path.is_symlink() and digest(path) == checks[archive], archive
        info = 'AP'+VERSION+'INFO/' if kind == 'FAT32' else ''
        allowed = {name, info+'README.txt', *(info+n for n in LICENSES)}
        if kind == 'FAT32':
            allowed.add(info+'APU1.TXT')
        with ZipFile(path) as z:
            assert len(z.infolist()) == len(allowed) and set(z.namelist()) == allowed
            assert all(i.file_size <= (512*MIB if i.filename == name else MIB) for i in z.infolist())
            for license_name in LICENSES:
                assert z.read(info+license_name) == (BASE/license_name).read_bytes()
            guide = z.read(info+'README.txt').decode('utf-8-sig')
            commit, = re.findall(r'github[.]com/slavyanda/ApertumOS/tree/([0-9a-f]{40})\b', guide)
            source = source or commit
            assert commit == source
            assert all(word in guide for word in ('UEFI', 'Secure Boot', 'Live',
                                                   'Native '+VERSION, 'native-'+VERSION+'.md'))
            media = tmp/Path(name).name
            # Reading every member through ZipFile also checks the CRC.
            with z.open(name) as src, media.open('xb') as out:
                shutil.copyfileobj(src, out)
            assert digest(media) == checks[name], name
            if kind == 'FAT32':
                boot = media.read_bytes()
                assert boot.startswith(b'MZ') and boot.count(payload) == 1
                assert checks[name] in guide
            elif kind == 'Disk':
                assert media.stat().st_size == 512*MIB
                with chdir(tmp):
                    validate(media, initial=True)
            else:
                with media.open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
                    start = data.find(boot)
                    assert start >= 0 and data.find(boot, start+1) == -1
        print('PASS', archive, 'and', name, checks[name])
    print('PASS source', source, 'installed EFI', sha256(payload).hexdigest())
    return source


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path, nargs='?', default=BASE/'dist'/('native-'+VERSION))
    parser.add_argument('--source', help='expected 40-digit firmware source commit')
    parser.add_argument('--fat32-sha256', help='expected hash from an independent channel')
    args = parser.parse_args()
    if not __debug__:
        parser.error('test assertions must be enabled')
    with tempfile.TemporaryDirectory() as work:
        require_published_copy(args.folder.resolve(), Path(work).resolve(), args.source, args.fat32_sha256)


if __name__ == '__main__':
    main()

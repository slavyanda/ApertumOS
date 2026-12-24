"""Check both FATs and read back the boot EFI by walking its directory and chain."""
import argparse
from pathlib import Path
from struct import unpack_from
from boot_media import BLOCK, DISK_SECTORS, efi_image


def check(data, optical, expected):
    image = efi_image(data, optical=optical)
    assert len(image) == BLOCK * expected
    assert image[510:512] == b'\x55\xaa'
    width, spc, reserved, fats, entries, sectors, tag, length = unpack_from('<HBHBHHBH', image, 11)
    assert (width, spc, reserved, fats, entries, sectors, tag) == (512, 1, 1, 2, 512, expected, 248)
    root = reserved + fats * length
    first = root + entries * 32 // width
    table = image[reserved * width:(reserved + length) * width]
    assert table == image[(reserved + length) * width:root * width]
    assert 4085 <= sectors - first < 65525
    if not optical:
        assert (root, first, sectors) == (65, 97, DISK_SECTORS)

    def locate(sector, i, name, is_dir=True):
        fname, attr, cluster, size = unpack_from('<11sB14xHI', image, width * sector + 32 * i)
        assert fname == name and attr == (16 if is_dir else 32)
        assert size == (0 if is_dir else len(data))
        return cluster

    efi = locate(root, 0, b'EFI        ')
    boot = locate(first + efi - 2, 2, b'BOOT       ')
    cluster = locate(first + boot - 2, 2, b'BOOTX64 EFI', False)
    assert (efi, boot, cluster) == (2, 3, 4)
    for d, parent in ((efi, 0), (boot, efi)):
        assert locate(first + d - 2, 0, b'.          ') == d
        assert locate(first + d - 2, 1, b'..         ') == parent
        assert unpack_from('<H', table, 2*d)[0] == 65535
    result = bytearray()
    while cluster < 65528:
        assert 4 <= cluster < sectors - first + 2
        assert len(result) < len(data)
        offset = width * (first + cluster - 2)
        result += image[offset:offset + width]
        cluster = unpack_from('<H', table, cluster*2)[0]
    assert result[:len(data)] == data and not any(result[len(data):])


def main():
    pattern = bytes(range(256)) * 65536
    for n in (1, 512, 513, 3199999, (8192-99)*512):
        check(pattern[:n], False, 8192)
        check(pattern[:n], True, 8192)
    for n in ((8192-99)*512+1, (16384-163)*512):
        check(pattern[:n], True, 16384)
    check(pattern[:(16384-163)*512+1], True, 32768)
    for arg, optical in ((b'', False), (pattern, True), (pattern[:(8192-99)*512+1], False)):
        try:
            efi_image(arg, optical=optical)
        except ValueError:
            continue
        raise AssertionError('Invalid EFI size accepted')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--live', action='store_true', help='also validate the current Live build')
    if parser.parse_args().live:
        import pycdlib
        from io import BytesIO
        app = Path('BOOTX64.EFI').read_bytes()
        installed = Path('payload.bin').read_bytes()
        assert installed[:2] == b'MZ' and installed != app
        assert app.count(installed) == 1
        assert Path('esp.img').read_bytes() == efi_image(installed)
        iso = pycdlib.PyCdlib()
        iso.open('ApertumOS-0.7.7.1-Live-x86_64.iso')
        boot = BytesIO()
        iso.get_file_from_iso_fp(boot, iso_path='/EFI.IMG;1')
        iso.close()
        assert boot.getvalue() == efi_image(app, optical=True)
        print('PASS optical EFI contains the exact installed payload and leaves esp.img intact')
    print('PASS fixed disk ESP, optical 4/8/16 MiB, boundaries, FAT mirrors, chain and byte-for-byte recovery')


if __name__ == '__main__':
    main()

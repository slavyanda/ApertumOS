"""Small FAT16 image for the installed loader or an El Torito EFI entry."""
import struct

BLOCK = 512
DISK_SECTORS = 8192
ROOT_SECTORS = 32


def efi_image(app, *, optical=False):
    """Keep installed ESP offsets fixed. A setup ISO may embed a larger EFI."""
    if not app:
        raise ValueError('Missing EFI application')
    count = (len(app) + BLOCK - 1) // BLOCK
    sizes = [DISK_SECTORS, 16384, 32768] if optical else [DISK_SECTORS]
    for sectors in sizes:
        # One sector per cluster, two bytes per FAT16 entry, two tables.
        fat = sectors // (BLOCK // 2)
        root = 1 + 2 * fat
        first = root + ROOT_SECTORS
        data = first + 2
        if data + count <= sectors:
            break
    else:
        raise ValueError('EFI application too large for the selected boot medium')

    image = bytearray(sectors * BLOCK)
    struct.pack_into('<3s8sHBHBHHBHHHII3BI11s8s', image, 0,
                     b'\xeb\x3c\x90', b'APERTUM ', BLOCK, 1, 1, 2, 512, sectors,
                     248, fat, 32, 64, 0, 0, 128, 0, 41, 1234,
                     b'APERTUM    ', b'FAT16   ')
    image[510:512] = b'\x55\xaa'
    chain = struct.pack(f'<{4 + count}H', 0xfff8, 0xffff, 0xffff, 0xffff,
                        *range(5, 4 + count), 0xffff)
    for offset in (BLOCK, (1 + fat) * BLOCK):
        image[offset:offset+len(chain)] = chain

    def entry(sector, index, name, cluster, size=0):
        struct.pack_into('<11sB14xHI', image, sector * BLOCK + index * 32,
                         name, 32 if size else 16, cluster, size)

    entry(root, 0, b'EFI        ', 2)
    for cluster in (2, 3):
        sector = first + cluster - 2
        entry(sector, 0, b'.          ', cluster)
        entry(sector, 1, b'..         ', 0 if cluster == 2 else 2)
    entry(first, 2, b'BOOT       ', 3)
    entry(first + 1, 2, b'BOOTX64 EFI', 4, len(app))
    image[data * BLOCK:data * BLOCK + len(app)] = app
    return image

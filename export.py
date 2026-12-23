"""Read a consistent AFS2, AFS3 or AFS4 generation from an offline disk copy."""
from install import run, inspect
from disk import (AFS2, AFS3, SECTORS, A4_SIZE, A4_START, a4_index,
                  check_afs4, is_afs4)
from pathlib import Path
import mmap
import struct
import sys
import tempfile
import zipfile
import zlib

CHUNK = 1 << 20


def snapshot(raw, which, *, locations=False):
    native = is_afs4(raw)
    if native:
        end = check_afs4(raw)
        layout = AFS3  # same inode structure, followed by 64-bit ranges
        start, size, signature = a4_index(which), A4_SIZE, 0x34534641
    else:
        layout = AFS3 if len(raw) == SECTORS * 512 else AFS2
        if len(raw) not in (SECTORS * 512, 131072 * 512):
            raise ValueError('Unknown disk geometry')
        start, size, signature = layout.index_offset(which), layout.index_size, layout.magic
    index = bytearray(raw[start:start+size])
    magic, generation, current, theme, speed, ru, _, crc = struct.unpack_from('<8I', index)
    struct.pack_into('<I', index, 28, 0)
    if magic != signature or zlib.crc32(index) != crc:
        return None
    entries = {}
    ranges = []
    for i in range(layout.count):
        name, parent, kind, n, bank, check, flags = layout.node.unpack_from(
            index, 512 + i * layout.node.size)
        if native:
            first, count = struct.unpack_from('<QQ', index, layout.index_size + 16*i)
            if (bank or n != min(count, 0xffffffff) or (kind == 6) != (count >= 131072)
                    or kind > 6 or flags > 1 or (not count and first)):
                return None
            if count:
                last = first + ((count+4095)//4096)*8
                if kind in (0, 2) or first % 8 or first < A4_START or last > end:
                    return None
                ranges.append((first, last))
            offset, n = first*512, count
        else:
            if not kind:
                continue
            if bank > 1 or n >= layout.bank_sectors * 512:
                return None
            offset = layout.data_offset(i, bank)
        if not kind:
            continue
        try:
            name = name.split(b'\0')[0].decode('utf-8')
        except UnicodeDecodeError:
            return None
        if not name or any(c in name for c in '/\\:') or name in ('.', '..'):
            name = 'item-'+str(i)
        entries[i] = (name, parent, kind, offset, n, flags, check)
    if native:
        ranges.sort()
        if any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
            return None
        if (theme > 2 or speed not in (1, 2) or ru > 1 or current not in entries
                or entries[current][2] != 1 or any(
                    i not in entries or entries[i][1:3] != (768, k)
                    for i, k in ((0, 1), (766, 2), (767, 2)))):
            return None
    result = {}
    for i, (name, parent, kind, offset, n, flags, check) in entries.items():
        seen = set()
        while parent != layout.count:
            if parent in seen or parent not in entries:
                return None
            seen.add(parent)
            folder, parent, typ, _, _, hidden, _ = entries[parent]
            flags |= hidden
            if typ != 2:
                return None
            name = folder+'/'+name
        if kind != 2:
            crc = 0
            for pos in range(offset, offset+n, CHUNK):
                crc = zlib.crc32(raw[pos:min(pos+CHUNK, offset+n)], crc)
            if crc != check:
                return None
        if flags:
            continue
        if kind == 2:
            name += '/'
        if kind == 4:
            name += '.ospkg'
        if name in result:
            raise ValueError('Name collision for '+name)
        result[name] = (offset, n) if locations else raw[offset:offset+n]
    return generation, result


def latest(raw):
    a, b = [snapshot(raw, i, locations=True) for i in range(2)]
    if not a and not b:
        raise ValueError('No valid generation')
    if not a or (b and 0 < (b[0]-a[0]) % (1 << 32) < (1 << 31)):
        return b
    return a


def export_raw(image, path):
    with open(image, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        generation, items = latest(raw)
        with zipfile.ZipFile(path, 'x', zipfile.ZIP_DEFLATED) as z:
            for name, (offset, n) in items.items():
                with z.open(name, 'w', force_zip64=n >= 1 << 31) as dst:
                    for pos in range(offset, offset+n, CHUNK):
                        dst.write(raw[pos:min(pos+CHUNK, offset+n)])
    print('Exported generation', generation, 'to', path)


def export(vm, path):
    cfg = inspect(vm)
    if cfg['VMState'] != 'poweroff':
        raise RuntimeError('Shut down VM first')
    with tempfile.TemporaryDirectory(dir='.') as tmp:
        img = Path(tmp).resolve()/'volume.raw'
        run('clonemedium', 'disk', cfg['IDE-0-0'], img, '--format', 'RAW')
        export_raw(img, path)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--raw']:
        export_raw(*sys.argv[2:])
    else:
        export(*sys.argv[1:])

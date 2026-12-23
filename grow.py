"""Grow an offline AFS4 RAW image into a new file. Never edit the original."""
import argparse
import mmap
from pathlib import Path
import struct
import zlib

from disk import A4_BASE, check_afs4
from export import latest, CHUNK


def grow(source, target, mib):
    sectors = mib * 2048
    if not Path(source).is_file() or not 128 <= mib <= 1 << 37:
        raise ValueError('Expected a regular RAW image and a supported MiB size')
    with open(source, 'rb') as src, mmap.mmap(src.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        check_afs4(raw)
        old = len(raw)//512
        if sectors <= old:
            raise ValueError('New disk must be larger')
        original = latest(raw)
        mbr = bytearray(raw[:512])
        if mbr[450] != 238 or mbr[510:] != b'\x55\xaa':
            raise ValueError('Missing protective MBR')
        struct.pack_into('<I', mbr, 458, min(sectors-1, 0xffffffff))
        parts = bytearray(raw[1024:1024+16384])
        struct.pack_into('<Q', parts, 168, sectors-34)
        block = bytearray(raw[A4_BASE*512:(A4_BASE+1)*512])
        struct.pack_into('<Q', block, 24, sectors-33)
        struct.pack_into('<I', block, 508, zlib.crc32(block[:508]))
        # Retain both generations, the ESP, inbox and allocated sectors at
        # their absolute LBAs. Skip all-zero chunks and the old backup GPT.
        with open(target, 'x+b') as out:
            out.truncate(sectors*512)
            end = (old-33)*512
            zeros = bytes(CHUNK)
            for pos in range(0, end, CHUNK):
                data = raw[pos:min(pos+CHUNK, end)]
                if data != zeros[:len(data)]:
                    out.seek(pos)
                    out.write(data)
            out.seek(A4_BASE*512)
            out.write(block)
            for this, other, start in ((sectors-1, 1, sectors-33), (1, sectors-1, 2)):
                h = bytearray(raw[512:1024])
                struct.pack_into('<QQQQ', h, 24, this, other, 34, sectors-34)
                struct.pack_into('<Q', h, 72, start)
                struct.pack_into('<I', h, 88, zlib.crc32(parts))
                struct.pack_into('<I', h, 16, 0)
                struct.pack_into('<I', h, 16, zlib.crc32(h[:92]))
                out.seek(start*512)
                out.write(parts)
                out.seek(this*512)
                out.write(h)
            out.seek(0)
            out.write(mbr)
            out.flush()
            with mmap.mmap(out.fileno(), 0, access=mmap.ACCESS_READ) as expanded:
                check_afs4(expanded)
                if latest(expanded) != original:
                    raise ValueError('Copy verification failed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source')
    parser.add_argument('target')
    parser.add_argument('mib', type=int)
    args = parser.parse_args()
    grow(args.source, args.target, args.mib)
    print('Verified', args.target, args.mib, 'MiB')

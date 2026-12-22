#!/usr/bin/env python3
"""Read-only, offline verifier for regular ApertumOS RAW image files.

Usage:
    python3 check_disk.py guest.raw
    python3 check_disk.py guest.raw --esp disk-esp.img --require-afs3

The ESP argument is a byte-for-byte reference for the *installed* partition
(BPB_HiddSec = 2048), not the standalone ISO/El Torito image. Check a stopped
VM's RAW copy. This utility never mounts, repairs, or writes an image. It reads
the fixed structures and referenced files only, not the unallocated space.
Exit 0 = intact structures, 1 = invalid image or I/O error, 2 = usage error.
"""
import argparse
from contextlib import contextmanager
import os
import stat
import struct
import sys
import uuid
import zlib

SECTOR = 512
MIN_SECTORS = 524288
MAX_SECTORS = 128 * 1024**3 // SECTOR
ESP_LBA, ESP_SECTORS = 2048, 8192
BASE = 12288
INODES = 768
ENTRY = struct.Struct("<256s6I")
GPT = struct.Struct("<8sIIIIQQQQ16sQIII")
PART = struct.Struct("<16s16sQQQ72s")
PARTITIONS = (
    ("c12a7328-f81f-11d2-ba4b-00a0c93ec93b", ESP_LBA, 10239, "Apertum EFI"),
    ("55a821db-006b-4e16-a4cc-140943e41234", BASE, MIN_SECTORS - 34, "Apertum Data"),
)


class Invalid(ValueError):
    """The input does not match the ApertumOS disk format."""


def require(ok, message):
    if not ok:
        raise Invalid(message)


@contextmanager
def regular(path):
    # Reject device files and pipes before opening, then check the open handle.
    before = os.lstat(path)
    require(stat.S_ISREG(before.st_mode), f"{path}: expected a regular file")
    flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    flags |= getattr(os, "O_BINARY", 0)
    with os.fdopen(os.open(path, flags), "rb") as f:
        info = os.fstat(f.fileno())
        require(stat.S_ISREG(info.st_mode) and os.path.samestat(info, before),
                f"{path}: unexpected or replaced file")
        yield f, info.st_size
        last = os.fstat(f.fileno())
        require((last.st_size, last.st_mtime_ns) == (info.st_size, info.st_mtime_ns),
                "image changed during verification; shut down the VM first")


def read(f, sector, size=SECTOR):
    f.seek(sector * SECTOR)
    data = f.read(size)
    require(len(data) == size, f"short read at LBA {sector}")
    return data


def check_mbr(f, total):
    mbr = read(f, 0)
    require(mbr[510:] == b"\x55\xaa", "missing MBR signature")
    expected = struct.pack("<B3sB3sII", 0, b"\0\2\0", 0xEE, b"\xff"*3, 1, total-1)
    require(mbr[446:462] == expected, "protective 0xEE partition or length mismatch")
    require(not any(mbr[462:510]), "unexpected hybrid MBR entries")


def check_gpt(f, total, backup):
    here, other, table = (total-1, 1, total-33) if backup else (1, total-1, 2)
    raw = read(f, here)
    sig, rev, hlen, crc, reserved, current, alt, first, last, guid, entries, n, size, array_crc = GPT.unpack_from(raw)
    require((sig, rev, hlen) == (b"EFI PART", 0x10000, GPT.size), "signature, revision or header size")
    header = bytearray(raw[:GPT.size])
    struct.pack_into("<I", header, 16, 0)
    require(zlib.crc32(header) == crc, "header CRC32 mismatch")
    require(not reserved and not any(raw[GPT.size:]), "non-zero header padding")
    require((current, alt, first, last) == (here, other, 34, total-34), "wrong header locations or usable LBAs")
    require(any(guid), "empty disk GUID")
    require((entries, n, size) == (table, 128, PART.size), "wrong entry array location or size")
    array = read(f, table, 128 * PART.size)
    require(zlib.crc32(array) == array_crc, "partition array CRC32 mismatch")
    ids = {guid}
    for i, (kind, lo, hi, name) in enumerate(PARTITIONS):
        g, uid, start, end, attrs, label = PART.unpack_from(array, i * PART.size)
        require(g == uuid.UUID(kind).bytes_le, f"{name}: wrong type GUID")
        require(any(uid) and uid not in ids, f"{name}: empty or duplicate GUID")
        ids.add(uid)
        require((start, end, attrs) == (lo, hi, 0), f"{name}: unexpected LBAs or flags")
        require(label == name.encode("utf-16le").ljust(72, b"\0"), f"{name}: invalid label")
    require(not any(array[2*PART.size:]), "unexpected extra GPT entries")
    return guid, array


def check_esp(f):
    esp = read(f, ESP_LBA, ESP_SECTORS * SECTOR)
    require(esp[510:512] == b"\x55\xaa" and esp[54:62] == b"FAT16   ", "invalid FAT16 signature")
    geometry = struct.unpack_from("<HBHBHHBHHHII", esp, 11)
    require(geometry == (512, 1, 1, 2, 512, 8192, 248, 32, 32, 64, ESP_LBA, 0),
            "unexpected FAT16 geometry or hidden-sector count")
    fat = esp[SECTOR:33*SECTOR]
    require(fat == esp[33*SECTOR:65*SECTOR], "FAT copies differ")
    require(struct.unpack_from("<4H", fat) == (0xfff8, 0xffff, 0xffff, 0xffff),
            "reserved or directory FAT entries invalid")
    # build.py allocates directory clusters 2 and 3, then a contiguous EFI file.
    for sec, index, name, attr, cluster in (
        (65, 0, b"EFI        ", 16, 2), (97, 2, b"BOOT       ", 16, 3),
        (98, 2, b"BOOTX64 EFI", 32, 4)
    ):
        entry = sec * SECTOR + 32 * index
        tag, flags, high, low, size = struct.unpack_from("<11sB8xH4xHI", esp, entry)
        require((tag, flags, high, low) == (name, attr, 0, cluster), f"invalid FAT entry at sector {sec}")
        if attr == 16:
            require(size == 0, "invalid directory size")
    require(64 <= size <= (ESP_SECTORS-99)*SECTOR, "invalid BOOTX64.EFI size")
    clusters = (size + SECTOR - 1) // SECTOR
    chain = struct.unpack_from(f"<{clusters}H", fat, 8)
    require(chain[:-1] == tuple(range(5, 4+clusters)) and chain[-1] >= 0xfff8,
            "broken EFI cluster chain")
    exe = memoryview(esp)[99*SECTOR:99*SECTOR+size]
    require(exe[:2] == b"MZ", "missing BOOTX64.EFI MZ signature")
    pe = struct.unpack_from("<I", exe, 60)[0]
    require(64 <= pe <= size-94 and exe[pe:pe+6] == b"PE\0\0\x64\x86", "missing x86-64 PE header")
    require(struct.unpack_from("<H", exe, pe+24)[0] == 0x20b and
            struct.unpack_from("<H", exe, pe+92)[0] == 10, "expected PE32+ EFI application")
    return esp


def check_afs(f, slot):
    raw = bytearray(read(f, BASE+4096+512*slot, 421*SECTOR))
    if not any(raw):
        return None  # The installer seeds the marker; first disk boot creates AFS3.
    magic, gen, current, theme, speed, ru, _, crc = struct.unpack_from("<8I", raw)
    require(magic == 0x33534641, "bad AFS3 magic")
    struct.pack_into("<I", raw, 28, 0)
    require(zlib.crc32(raw) == crc, "index CRC32 mismatch")
    require(current < INODES and theme <= 2 and speed in (1, 2) and ru <= 1, "invalid index fields")
    nodes = list(ENTRY.iter_unpack(memoryview(raw)[SECTOR:]))
    for i, kind in ((0, 1), (INODES-2, 2), (INODES-1, 2)):
        require(nodes[i][1:3] == (INODES, kind), f"wrong system inode {i}")
    require(nodes[current][2] == 1, "invalid editor inode")
    files = 0
    names = set()
    for i, (rawname, parent, kind, size, bank, checksum, flags) in enumerate(nodes):
        if not kind:
            continue
        require(kind <= 5 and size < 131072 and bank < 2 and flags < 2, f"inode {i}: invalid fields")
        require(not flags or (0 < i < INODES-2 and kind != 4), f"inode {i}: invalid recycle flag")
        name = rawname.split(b"\0", 1)[0].decode("utf-8", errors="replace")
        require(not rawname[-1] and name and name == name.strip(" ") and name not in (".", "..")
                and "/" not in name and all(" " <= c <= "~" or "А" <= c <= "я" or c in "Ёё" for c in name),
                f"inode {i}: invalid filename")
        if not flags:
            require((parent, name) not in names, f"inode {i}: duplicate live filename")
            names.add((parent, name))
        p, seen = parent, {i}
        while p != INODES:
            require(p < INODES and p not in seen and nodes[p][2] == 2, f"inode {i}: invalid parent chain")
            seen.add(p)
            p = nodes[p][1]
        if kind == 2:
            require(size == 0, f"inode {i}: nonempty directory payload")
            continue
        lba = BASE + 5120 + (2*i+bank)*256
        payload = read(f, lba, size)
        require(zlib.crc32(payload) == checksum, f"inode {i}: data CRC32 mismatch")
        if kind == 1:
            text = payload.decode("utf-8", errors="replace")
            require("\0" not in text and all(ord(c) < 128 or 1024 <= ord(c) <= 1151 for c in text),
                    f"inode {i}: invalid AFS3 text")
        files += 1
    return f"generation {gen}, index CRC32 and {files} file CRCs"


def verify(path, esp_path=None, require_afs3=False):
    errors = []

    def step(label, check, *args):
        try:
            result = check(*args)
        except Invalid as exc:
            errors.append(label)
            print(f"FAIL {label}: {exc}")
            return False
        if label.startswith("AFS3"):
            print(f"OK   {label}: {result or 'unused (zero index)'}")
        else:
            print(f"OK   {label}")
        return result

    with regular(path) as (f, size):
        total, partial = divmod(size, SECTOR)
        require(not partial and MIN_SECTORS <= total <= MAX_SECTORS,
                "expected a sector-aligned 256 MiB to 128 GiB RAW image")
        print(f"RAW  {total} sectors of 512 bytes, {total-MIN_SECTORS} extra unallocated sectors")
        step("protective MBR", check_mbr, f, total)
        primary = step("primary GPT + entries", check_gpt, f, total, False)
        backup = step("backup GPT + entries", check_gpt, f, total, True)
        if primary and backup:
            step("matching GPT copies", require, primary == backup, "disk GUID or partition arrays differ")
        esp = step("FAT16 + EFI/BOOT/BOOTX64.EFI (MZ, PE32+)", check_esp, f)
        if esp_path is not None and esp:
            with regular(esp_path) as (ref, n):
                require(n == len(esp), "expected an exact 4 MiB ESP reference")
                step("ESP 4194304-byte comparison", require, esp == read(ref, 0, n), "reference differs")
        step("AFS volume marker", require, read(f, BASE, 16) == b"APERTUM-VOLUME43", "marker mismatch")
        copies = [step(f"AFS3 slot {i}", check_afs, f, i) for i in range(2)]
        if require_afs3:
            require(any(copies), "no valid AFS3 generation (did the installed kernel boot?)")
        if not any(copies) and not errors:
            print("NOTE No committed AFS3 index yet. Disk layout only.")
    require(not errors, f"{len(errors)} check(s) failed")
    print("PASS ApertumOS RAW checks")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("image", help="offline RAW image file")
    parser.add_argument("--esp", metavar="FILE", help="exact reference for the installed 4 MiB ESP")
    parser.add_argument("--require-afs3", action="store_true", help="require at least one committed AFS3 generation")
    args = parser.parse_args()
    try:
        verify(args.image, args.esp, args.require_afs3)
    except (OSError, Invalid) as exc:
        print(f"ERROR {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
